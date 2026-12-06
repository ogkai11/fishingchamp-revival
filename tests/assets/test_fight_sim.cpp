// unit.fight_sim (PLAN G4b, extended by FIX4): headless fights with the ported tension code for
// every enabled species, using the REAL FISH.FOB / CORK.FOB / FIGHTINGDATA.TXT (so the label is
// "assets"). Each run walks the whole FSM: seated -> cast -> bite -> strike on the cork window ->
// hook set -> StrikeFishReply (W4's rules: world::fight_params over data/world_rules.json,
// A-W4-08 / A-FIX4-01; bite length = factor * max_cm, A-W4-05) -> fight.
// Players, at the levels 1, 10, 11 and 30 (the client's fight distance is x0.15 below 11):
//   keyboard: the default scheme; holds the key that hits the fish's side and follows a side
//             change after 0.25 s (test::HumanKeyboardReeler; ~13.5 reel turns per second
//             counts two per revolution of Reply_Kebord 43.96 rad/s);
//   careless: FIX5; the keyboard player's key, but a side change is noticed after 0.8 s and the
//             key is up for 1 s of every 3 s (test::CarelessKeyboardReeler);
//   mouse:    L9's option; one cursor circle per 0.25 s in the direction that hits the fish;
//   none:     no input (must lose through the line-HP drain).
// FIX5 (A-FIX5-01..04): the line HP p4 is the character's HP (a new character's full 300, no
// floor); the client drains it 10 per second while the arrow is in the danger zone and the fight
// is lost when it reaches 0. A good keyboard player must win most fights, the careless one must
// lose some, no input must always lose, and the HP must drop.
// Results per level and species: <test_out>/fishing/fight_sim.csv (summary in
// docs/server_rules.md §8). unit.fight_fps runs the same fights and the strike window at 60, 155
// and 240 frames per second.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "fl_data/fighting_data.h"
#include "fl_data/item_manager.h"
#include "fl_data/game_data.h"
#include "fl_objects/fishing/fishing_tables.h"
#include "world/fishing_rules.h"
#include "world/rules.h"
#include "../unit/fishing_harness.h"

using namespace fc::fishing;
using fc::test::FishingRun;

namespace {

struct Data {
  fc::assets::Vfs vfs;
  fc::data::GameData game;
  fc::data::ItemManager& items = game.items;
  fc::data::FightingData& fighting = game.fighting;
  fc::world::SpeciesTable species;
};

const Data& data() {
  static Data d;
  static bool loaded = false;
  if (!loaded) {
    std::string error;
    const auto dir = fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir()).path;
    REQUIRE(d.vfs.mount(dir, error));
    fc::data::LoadLog log;
    REQUIRE(fc::data::load_game_data(d.vfs, d.game, log));
    d.species = fc::world::SpeciesTable::from_game_data(d.game);
    loaded = true;
  }
  return d;
}

// W4's StrikeFishReply values (world/fishing_rules.h fight_params, A-W4-08).
class W4Params : public FightParamSource {
 public:
  explicit W4Params(int hp, const fc::world::FishingRules* rules = nullptr)
      : hp_(hp), rules_(rules ? rules : &fc::world::default_rules().fishing) {}
  StrikeReplyData make(const fc::data::FishRecord& fish, float size, float, int level) const override {
    const fc::world::SpeciesInfo* sp = data().species.find(fish.id);
    REQUIRE(sp != nullptr);
    const fc::world::FightParams f = fc::world::fight_params(*rules_, *sp, size, level, hp_);
    StrikeReplyData r;
    r.fish_id = fish.id;
    r.size = size;
    r.gauge_a = static_cast<std::int16_t>(f.gauge_a);
    r.gauge_b = f.gauge_b;
    r.p0 = f.p0;
    r.p1 = f.p1;
    r.p2 = f.p2;
    r.p3 = f.p3;
    r.p4 = f.p4;
    r.flag = f.flag;
    return r;
  }

 private:
  int hp_;
  const fc::world::FishingRules* rules_;
};


enum class Outcome { kWin, kLoss, kTimeout, kNoFight };
enum class Player { kKeyboard, kMouse, kNone, kSkilled, kCareless };

struct FightResult {
  Outcome outcome = Outcome::kNoFight;
  float seconds = 0.0f;   // from S6 begin to the finish request
  int line_hp_left = 0;   // fight table slot 4 (p4 minus the danger ticks)
  int line_hp = 0;        // p4
  float danger_s = 0.0f;  // seconds with the arrow in the danger zone
  int hits = 0;           // reel turns that hit the fish's side (gain events)
  int casts = 0;
  std::uint32_t gains = 0;  // FightingFinishReq ftol(score)
};

// Plays one fishing attempt (re-casting after a missed strike) and the fight at `level`, with a
// frame time of `dt` (0: 60 fps or FC_SIM_FPS).
FightResult play(int fish_id, float size, std::uint32_t seed, Player player, int level, float fight_limit_s,
                 const FightParamSource& params, float dt = 0.0f) {
  if (dt <= 0.0f) {
    // 60 fps; FC_SIM_FPS=<n> runs unit.fight_sim at n frames per second (docs/server_rules.md §8).
    dt = 1.0f / 60.0f;
    if (const char* e = std::getenv("FC_SIM_FPS"); e != nullptr && std::atof(e) > 0.0) dt = 1.0f / static_cast<float>(std::atof(e));
  }
  const Data& d = data();
  FishingConfig cfg;
  cfg.fish = &d.items.fish;
  cfg.cork = &d.items.cork;
  cfg.fighting = d.fighting;
  cfg.object_id = 1;
  cfg.cork_index = 1;
  cfg.control_scheme = player == Player::kMouse ? 1 : 0;
  FishingRun run(cfg, seed);
  run.dt = dt;
  run.core.player().level = level;
  run.core.player().hp = 100;
  run.core.player().max_hp = 100;
  FightResult res;
  Events e;
  run.core.enter_seated(e);
  bool replied = false;
  float fight_start = -1.0f;
  fc::test::Reeler mouse;
  mouse.scheme = 1;
  fc::test::HumanKeyboardReeler keys;
  fc::test::SkilledKeyboardReeler skilled;
  fc::test::CarelessKeyboardReeler careless;
  const int max_frames = static_cast<int>((fight_limit_s + 600.0f) / dt);
  for (int frame = 0; frame < max_frames; ++frame) {
    const int st = run.core.state();
    const int an = run.core.anim();
    if (st == kSeated && an == tables::anim::kReady && run.core.pending_state() < 0) {
      if (res.casts >= 6) return res;  // gave up: no fight
      ++res.casts;
      run.step([](FrameInput& in) { in.lbutton_up = true; });
      e.clear();
      run.core.on_throw_cork_reply(1, 12.0f, false, e);
      continue;
    }
    if (st == kCast && an == tables::anim::kCorkFloat) {
      e.clear();
      run.core.on_bite(1, 0, static_cast<std::uint32_t>(fish_id), size, e);
    }
    if (st == kBite) {
      const bool go = run.cork_in_window();
      run.step([&](FrameInput& in) {
        if (go) in.key_pressed.set(dik::kSpace);
      });
      continue;
    }
    if (st == kHookSet && !replied) {
      const fc::data::FishRecord* fr = d.items.fish.find(static_cast<std::uint16_t>(fish_id));
      const StrikeReplyData r = params.make(*fr, size, run.core.fish().distance0, level);
      res.line_hp = r.p4;
      e.clear();
      run.core.on_strike_reply(r, e);
      replied = true;
    }
    if (st == kFight && run.core.fight_over()) break;
    if (st == kFight) {
      if (fight_start < 0) fight_start = run.t;
      if (run.t - fight_start > fight_limit_s) {
        res.outcome = Outcome::kTimeout;
        res.seconds = run.t - fight_start;
        return res;
      }
      const float gain_before = run.core.tension().arrow.total_gain_;
      switch (player) {
        case Player::kKeyboard: run.step([&](FrameInput& in) { keys.apply(run, in); }); break;
        case Player::kMouse: run.step([&](FrameInput& in) { mouse.apply(run, in); }); break;
        case Player::kNone: run.step(); break;
        case Player::kSkilled: run.step([&](FrameInput& in) { skilled.apply(run, in); }); break;
        case Player::kCareless: run.step([&](FrameInput& in) { careless.apply(run, in); }); break;
      }
      if (run.core.tension().arrow.danger_ != 0) res.danger_s += dt;
      if (run.core.tension().arrow.total_gain_ != gain_before) ++res.hits;
      continue;
    }
    run.step();
  }
  const auto* fin = run.last<MsgFightingFinishReq>();
  if (fin == nullptr) return res;
  res.outcome = fin->result == 1 ? Outcome::kWin : Outcome::kLoss;
  res.seconds = run.t - fight_start;
  res.gains = fin->ftol_u32;
  res.line_hp_left = run.core.tension().table.real(run.core.tension().arrow.round_, 4);
  return res;
}

std::vector<int> sim_species() {
  std::vector<int> species;
  for (const auto& r : data().items.fish.records) {
    if (r.enabled != 0 && r.f5103 == 0) species.push_back(r.id);  // catalogued, not the boss
  }
  return species;
}

// The stratified bite sizes W4 sends (A-W4-05): length = factor * max_cm, factor in [0.3, 1].
float sim_size(int fish_id, int i, int n) {
  const float lo = static_cast<float>(fc::world::default_rules().fishing.size_min_factor), hi = 1.0f;
  const float max_cm = data().species.find(static_cast<std::uint32_t>(fish_id))->max_cm;
  return (lo + (hi - lo) * (static_cast<float>(i) + 0.5f) / static_cast<float>(n)) * max_cm;
}

struct Stats {
  int wins = 0, runs = 0, losses = 0;
  double sum_s = 0, max_s = 0, loss_s = 0;
  int min_line = 1 << 30;
  double hp_used = 0, danger = 0, fight_s = 0;  // sums over all runs (won and lost)
  void add(const FightResult& r) {
    if (r.outcome == Outcome::kNoFight) return;
    ++runs;
    hp_used += r.line_hp - r.line_hp_left;
    danger += r.danger_s;
    fight_s += r.seconds;
    if (r.outcome == Outcome::kWin) {
      ++wins;
      sum_s += r.seconds;
      if (r.seconds > max_s) max_s = r.seconds;
      if (r.line_hp_left < min_line) min_line = r.line_hp_left;
    } else if (r.outcome == Outcome::kLoss) {
      ++losses;
      loss_s += r.seconds;
    }
  }
  double mean() const { return wins ? sum_s / wins : 0.0; }
  int pct() const { return runs ? wins * 100 / runs : 0; }
};

double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  return v.size() % 2 ? v[v.size() / 2] : 0.5 * (v[v.size() / 2 - 1] + v[v.size() / 2]);
}

}  // namespace

TEST_CASE("unit.fight_sim", "[assets][fishing]") {
  const Data& d = data();
  // A-FIX5-01: p4 = the character's HP; a new character's (data/world_rules.json start.hp 300).
  int start_hp = fc::world::default_rules().start.hp;
  REQUIRE(start_hp == fc::world::default_rules().start.hp_max);
  // FC_SIM_HP=<n> measures another line HP (FC_SIM_HP=1000 = FIX4's floor, the "before" row of
  // docs/server_rules.md §8; the balance checks then fail by design).
  if (const char* e = std::getenv("FC_SIM_HP"); e != nullptr && std::atoi(e) > 0) start_hp = std::atoi(e);
  const W4Params w4(start_hp);
  const std::vector<int> species = sim_species();
  REQUIRE(species.size() >= 70);

  std::filesystem::create_directories(std::filesystem::path(FC_TEST_OUT_DIR) / "fishing");
  std::ofstream csv(std::filesystem::path(FC_TEST_OUT_DIR) / "fishing" / "fight_sim.csv");
  csv << "level,fish_id,name,max_cm,f5106,f5108,p0,p4,kbd_wins,kbd_runs,kbd_mean_s,kbd_max_s,kbd_min_line_hp,"
         "kbd_mean_hp_used,careless_wins,careless_runs,careless_mean_s,mouse_wins,mouse_runs,mouse_mean_s,"
         "mouse_max_s,noinput_losses,noinput_runs,noinput_mean_s\n";

  constexpr int kSeeds = 24;  // per species, level and reeler (stratified sizes)
  constexpr int kIdleSeeds = 6;
  constexpr float kLimit = 300.0f;
  const int levels[] = {1, 10, 11, 30};
  std::map<int, std::map<int, double>> kbd_mean;  // level -> species -> keyboard mean
  std::map<int, int> exempt;  // level -> species below one distance unit per hit
  int failures = 0;
  for (int level : levels) {
    std::vector<double> km, mm;
    double kmax = 0, mmax = 0, idle_min = 1e9, idle_max = 0;
    Stats kall, call, mall, iall;
    for (int id : species) {
      const fc::world::SpeciesInfo& sp = *d.species.find(static_cast<std::uint32_t>(id));
      Stats kbd, careless, mouse, idle;
      for (int s = 0; s < kSeeds; ++s) {
        const float size = sim_size(id, s, kSeeds);
        kbd.add(play(id, size, static_cast<std::uint32_t>(s * 104729 + id), Player::kKeyboard, level, kLimit, w4));
        careless.add(play(id, size, static_cast<std::uint32_t>(s * 15485863 + id), Player::kCareless, level, kLimit, w4));
        mouse.add(play(id, size, static_cast<std::uint32_t>(s * 7919 + id), Player::kMouse, level, kLimit, w4));
      }
      for (int s = 0; s < kIdleSeeds; ++s) {
        const FightResult r = play(id, sim_size(id, s, kIdleSeeds), static_cast<std::uint32_t>(s * 31 + id),
                                   Player::kNone, level, 1200.0f, w4);
        idle.add(r);
        if (r.outcome != Outcome::kNoFight) CHECK(r.line_hp_left == 0);  // the line snapped: HP 0
      }
      const fc::world::FightParams fp =
          fc::world::fight_params(fc::world::default_rules().fishing, sp, sp.max_cm, level, start_hp);
      char line[640];
      std::snprintf(line, sizeof(line),
                    "%d,%d,%s,%g,%g,%g,%u,%d,%d,%d,%.1f,%.1f,%d,%.1f,%d,%d,%.1f,%d,%d,%.1f,%.1f,%d,%d,%.1f\n", level,
                    id, sp.name.c_str(), static_cast<double>(sp.max_cm), static_cast<double>(sp.f5106),
                    static_cast<double>(sp.f5108), static_cast<unsigned>(fp.p0), static_cast<int>(fp.p4), kbd.wins,
                    kbd.runs, kbd.mean(), kbd.max_s, kbd.wins ? kbd.min_line : 0,
                    kbd.runs ? kbd.hp_used / kbd.runs : 0.0, careless.wins, careless.runs, careless.mean(),
                    mouse.wins, mouse.runs, mouse.mean(), mouse.max_s, idle.losses, idle.runs,
                    idle.losses ? idle.loss_s / idle.losses : 0.0);
      csv << line;
      kbd_mean[level][id] = kbd.mean();
      // The user's target (A-FIX4-01): keyboard fights of 13-33 s mean per species, max about
      // 50 s, at every level. Exempt: fish whose whole fight distance at this level is shorter than
      // the target hit count (expected gain per hit < 1, the integer p0 cannot go below 1).
      const auto& ff = fc::world::default_rules().fishing.fight;
      const double gain = fc::world::client_distance(sp, sp.max_cm, level) * ff.difficulty_ref /
                          (ff.turns_per_factor * (sp.f5108 > 0.0f ? sp.f5108 : ff.difficulty_ref));
      if (gain >= 1.0) {
        CHECK(kbd.mean() >= 13.0);
        CHECK(kbd.mean() <= 33.0);
      } else {
        ++exempt[level];
      }
      CHECK(kbd.max_s <= 55.0);
      km.push_back(kbd.mean());
      mm.push_back(mouse.mean());
      kmax = std::max(kmax, kbd.max_s);
      mmax = std::max(mmax, mouse.max_s);
      kall.wins += kbd.wins;
      kall.runs += kbd.runs;
      kall.hp_used += kbd.hp_used;
      kall.danger += kbd.danger;
      kall.fight_s += kbd.fight_s;
      call.wins += careless.wins;
      call.runs += careless.runs;
      call.losses += careless.losses;
      call.hp_used += careless.hp_used;
      call.fight_s += careless.fight_s;
      mall.wins += mouse.wins;
      mall.runs += mouse.runs;
      iall.losses += idle.losses;
      iall.runs += idle.runs;
      iall.danger += idle.danger;
      iall.fight_s += idle.fight_s;
      if (idle.losses) {
        idle_min = std::min(idle_min, idle.loss_s / idle.losses);
        idle_max = std::max(idle_max, idle.loss_s / idle.losses);
      }
      INFO("level " << level << " species " << id << " " << sp.name << ": keyboard " << kbd.wins << "/" << kbd.runs
                    << " mean " << kbd.mean() << " s max " << kbd.max_s << " s, careless " << careless.wins << "/"
                    << careless.runs << ", mouse " << mouse.wins << "/" << mouse.runs << " mean " << mouse.mean()
                    << " s, no input lost " << idle.losses << "/" << idle.runs);
      const bool ok = kbd.runs >= kSeeds * 9 / 10 && mouse.runs >= kSeeds * 9 / 10 && kbd.pct() >= 85 &&
                      idle.losses == idle.runs && idle.runs >= kIdleSeeds / 2;
      if (!ok) ++failures;
      CHECK(kbd.runs >= kSeeds * 9 / 10);  // the strike/hook path works with the real CORK rows
      CHECK(mouse.runs >= kSeeds * 9 / 10);
      CHECK(kbd.pct() >= 85);            // A-FIX5-04: a good keyboard player wins most fights
      CHECK(kbd.hp_used > 0.0);          // the HP drops (the old p4 1000 > max 100 kept the bar full)
      CHECK(idle.losses == idle.runs);   // no input loses (the line snaps)
      CHECK(idle.runs >= kIdleSeeds / 2);
    }
    // A-FIX5-04 over all species of the level.
    INFO("level " << level << ": keyboard " << kall.wins << "/" << kall.runs << ", careless " << call.wins << "/"
                  << call.runs << ", mouse " << mall.wins << "/" << mall.runs);
    CHECK(kall.wins * 100 >= kall.runs * 97);   // a good player loses at most 3 % of full-HP fights
    CHECK(call.wins < kall.wins);               // carelessness costs fights
    CHECK(call.losses * 100 >= call.runs * 2);  // a careless one sometimes loses (>= 2 %) ...
    CHECK(call.wins * 100 >= call.runs * 50);   // ... but not most of the time
    std::sort(km.begin(), km.end());
    std::sort(mm.begin(), mm.end());
    std::printf(
        "fight_sim level %2d (p4 = HP %d): keyboard %d/%d wins, species means %.1f-%.1f s (median %.1f, 10-90 %% "
        "%.1f-%.1f), max %.1f s, HP used %.0f (danger %.0f %% of the time) | careless %d/%d wins, mean fight %.1f s, "
        "HP used %.0f | mouse %d/%d wins, means %.1f-%.1f s (median %.1f), max %.1f s | no input %d/%d lost after "
        "%.0f-%.0f s (danger %.0f %%)\n",
        level, start_hp, kall.wins, kall.runs, km.front(), km.back(), median(km), km[km.size() / 10],
        km[km.size() * 9 / 10], kmax, kall.hp_used / kall.runs, 100.0 * kall.danger / kall.fight_s, call.wins,
        call.runs, call.fight_s / call.runs, call.hp_used / call.runs, mall.wins, mall.runs, mm.front(), mm.back(),
        median(mm), mmax, iall.losses, iall.runs, idle_min, idle_max, 100.0 * iall.danger / iall.fight_s);
  }
  // p0 compensates the client's x0.15 below level 11: the same number of reel turns at every level.
  int same = 0;
  for (int id : species) {
    const fc::world::SpeciesInfo& sp = *d.species.find(static_cast<std::uint32_t>(id));
    const auto& ff = fc::world::default_rules().fishing.fight;
    if (fc::world::client_distance(sp, sp.max_cm, 1) * ff.difficulty_ref /
            (ff.turns_per_factor * (sp.f5108 > 0.0f ? sp.f5108 : ff.difficulty_ref)) < 1.0) {
      continue;  // exempt (see above)
    }
    const double r1 = kbd_mean[1][id] / kbd_mean[30][id], r10 = kbd_mean[10][id] / kbd_mean[11][id];
    INFO("species " << id << " " << sp.name << ": keyboard mean level 1 / 30 = " << r1 << ", 10 / 11 = " << r10);
    CHECK(r1 >= 0.8);
    CHECK(r1 <= 1.2);
    CHECK(r10 >= 0.8);
    CHECK(r10 <= 1.2);
    ++same;
  }
  std::printf("fight_sim: keyboard means agree within 20 %% between levels 1/30 and 10/11 for %d species; exempt "
              "(fight distance < 1 per hit): level 1: %d, 10: %d, 11: %d, 30: %d\n",
              same, exempt[1], exempt[10], exempt[11], exempt[30]);
  std::cout << "fight_sim: " << species.size() << " species x 4 levels x (keyboard, careless, mouse, no input), "
            << "species failing a criterion: " << failures << "\n";
}

// FIX5 (A-FIX5-01, A-FIX5-04): HP carries over between fights. Eight fights in a row per species at
// level 30, starting full, with the HP each fight left plus 20 s of the client's regeneration
// (1 per 0.4 s = 50 HP: the catch display, the cast and the bite wait) at the next strike.
TEST_CASE("unit.fight_sim_session", "[assets][fishing]") {
  const int hmax = fc::world::default_rules().start.hp_max;
  constexpr int kRegen = 50;
  const std::vector<int> fish = sim_species();
  std::map<Player, std::pair<int, int>> res;
  for (Player pl : {Player::kKeyboard, Player::kCareless, Player::kNone}) {
    int wins = 0, runs = 0;
    double hp_sum = 0;
    for (int id : fish) {
      int hp = hmax;
      for (int s = 0; s < (pl == Player::kNone ? 2 : 8); ++s) {
        const W4Params w(hp);
        const FightResult r =
            play(id, sim_size(id, s, 8), static_cast<std::uint32_t>(s * 7919 + id), pl, 30, 1200.0f, w);
        if (r.outcome == Outcome::kNoFight) continue;
        ++runs;
        hp_sum += hp;
        CHECK(r.line_hp == hp);  // p4 = the HP at the strike
        int left = 0;
        if (r.outcome == Outcome::kWin) {
          ++wins;
          left = r.line_hp_left;
          CHECK(left <= hp);
        }
        hp = std::min(hmax, left + kRegen);
      }
    }
    res[pl] = {wins, runs};
    std::printf("fight_sim_session (HP %d, +%d between fights) player %s: wins %d/%d, mean HP at the strike %.0f\n",
                hmax, kRegen, pl == Player::kKeyboard ? "keyboard" : pl == Player::kCareless ? "careless" : "none",
                wins, runs, hp_sum / runs);
  }
  CHECK(res[Player::kKeyboard].first * 100 >= res[Player::kKeyboard].second * 75);  // a good player keeps fishing
  CHECK(res[Player::kCareless].first < res[Player::kKeyboard].first);
  CHECK(res[Player::kNone].first == 0);
}

// FIX5 (A-FIX5-04, deliverable 1): how much the reel moves the tension arrow. The swing-back per hit
// is clamp((17 - (size + FISH f5109 + tier) * 0.04545) * Opposition, Min, Max) rad per frame of the
// 0.03 s hit pause; with f5109 160..440 that is <= 0.037 and mostly the minimum 0.003,
// while a pull pattern turns the arrow by (f5109 + tier) / 120 = 1.3..4.3 rad. So holding the key
// leaves the danger share close to no input, and a player who watches the arrow (reels only while
// it leans toward the pull) lowers it but reels less, so the fight takes longer.
TEST_CASE("unit.fight_arrow_control", "[assets][fishing]") {
  const W4Params w(10000);  // never lost: the whole fight is measured
  const int fish[] = {4, 15, 25, 33, 72, 87, 89, 92};
  double share[3] = {0, 0, 0}, len[3] = {0, 0, 0};
  int n[3] = {0, 0, 0};
  const Player players[3] = {Player::kKeyboard, Player::kSkilled, Player::kNone};
  for (int k = 0; k < 3; ++k) {
    for (int id : fish) {
      for (int s = 0; s < 8; ++s) {
        const FightResult r = play(id, sim_size(id, s, 8), static_cast<std::uint32_t>(s * 7919 + id), players[k], 30,
                                   k == 2 ? 120.0f : 300.0f, w);
        if (r.outcome == Outcome::kNoFight || r.seconds <= 0.0f) continue;
        share[k] += r.danger_s / r.seconds;
        len[k] += r.seconds;
        ++n[k];
      }
    }
    REQUIRE(n[k] > 0);
    share[k] /= n[k];
    len[k] /= n[k];
  }
  std::printf("fight_arrow_control: danger share held key %.0f %% (fight %.1f s), arrow watcher %.0f %% (%.1f s), "
              "no input %.0f %% (%.1f s, capped at 120 s)\n",
              share[0] * 100, len[0], share[1] * 100, len[1], share[2] * 100, len[2]);
  CHECK(share[0] >= share[2] - 0.15);  // holding the key barely keeps the arrow out of danger
  CHECK(share[1] < share[0]);          // watching the arrow helps a little ...
  CHECK(len[1] > len[0]);              // ... at the price of a longer fight
}

namespace {

constexpr float kFps[] = {60.0f, 155.0f, 240.0f};

struct StrikeTry {
  bool bite_clip = false;  // a bite clip (not a nibble) started
  std::string clip;
  float window_min = -1, window_max = -1;  // clip frames (30 per second)
  int hooked = -1;         // MsgStrikeFishTrade flag after the one Space press (-1: none sent)
};

// Casts, waits for the BITE clip (Cork_abc, a != 0; nibbles are Cork_0xx) and presses Space once,
// `tau` seconds after that clip started (on the first frame that begins at or after it).
StrikeTry strike_try(int fish_id, float size, std::uint32_t seed, int level, float fps, float tau) {
  const Data& d = data();
  FishingConfig cfg;
  cfg.fish = &d.items.fish;
  cfg.cork = &d.items.cork;
  cfg.fighting = d.fighting;
  cfg.object_id = 1;
  cfg.cork_index = 1;
  FishingRun run(cfg, seed);
  run.dt = 1.0f / fps;
  run.core.player().level = level;
  StrikeTry out;
  Events e;
  run.core.enter_seated(e);
  bool cast = false, bitten = false, pressed = false;
  float clip_start = -1.0f;
  const int max_frames = static_cast<int>(60.0f * fps);
  for (int frame = 0; frame < max_frames; ++frame) {
    const int st = run.core.state();
    const int an = run.core.anim();
    if (!cast && st == kSeated && an == tables::anim::kReady && run.core.pending_state() < 0) {
      cast = true;
      run.step([](FrameInput& in) { in.lbutton_up = true; });
      e.clear();
      run.core.on_throw_cork_reply(1, 12.0f, false, e);
      continue;
    }
    if (!bitten && st == kCast && an == tables::anim::kCorkFloat) {
      bitten = true;
      e.clear();
      run.core.on_bite(1, 0, static_cast<std::uint32_t>(fish_id), size, e);
    }
    const bool press = clip_start >= 0.0f && !pressed && run.t >= clip_start + tau - 1e-6f;
    run.step([&](FrameInput& in) {
      if (press) in.key_pressed.set(dik::kSpace);
    });
    if (press) pressed = true;
    for (const auto& ev : run.ev.events) {
      if (ev.kind == Ev::kCorkClip && clip_start < 0.0f && ev.s.size() == 8 && ev.s[5] != '0') {
        // The clip started in this frame's update; the animator then advanced it by dt.
        clip_start = run.t - run.anim.cork_frame() / 30.0f;
        out.bite_clip = true;
        out.clip = ev.s;
        const auto w = strike_window(run.core.cork().a, run.core.cork().b, run.core.cork().c);
        out.window_min = static_cast<float>(w.min);
        out.window_max = static_cast<float>(w.max);
      }
    }
    if (const auto* m = run.last<MsgStrikeFishTrade>(); m != nullptr && pressed) {
      out.hooked = m->strike_flag;
      return out;
    }
    if (pressed && run.t > clip_start + tau + 0.5f) return out;  // the press decided nothing
  }
  return out;
}

}  // namespace

// FIX4: the fight and the strike window do not depend on the frame rate (the user played at
// ~155 fps). The reel (dt * Reply_Kebord), the pull patterns, the hit pause, the line
// drain and the cork clips are all dt-based; two things are per frame in the ORIGINAL too and are
// kept (A-FIX4-03): the hit swing-back of the arrow (rotate by (1 - t * 33.3) * opp
// every frame of the 0.03 s hit pause) and the 0.1 s drain timer reset (residual dropped). They
// change how much line HP a fight costs, not how long it lasts.
TEST_CASE("unit.fight_fps", "[assets][fishing]") {
  // The same seeds, sizes and players at 60, 155 and 240 fps. A seeded fight cannot replay draw
  // for draw at another frame rate (a hit and a pattern change that share a 60 fps frame fall in
  // two 240 fps frames, so the MSVC rand() calls swap), so the comparison is over 8 species x 16
  // fights per level and player: the mean fight length must agree within 5 %.
  // FIX5: frame-rate independence of the fight length, not the balance: a line HP no fight can
  // drain, so every fight runs to its end and the means compare the same fights.
  const W4Params w4(10000);
  const int fish[] = {4, 15, 25, 33, 72, 87, 89, 92};
  constexpr int kSeeds = 16;
  std::filesystem::create_directories(std::filesystem::path(FC_TEST_OUT_DIR) / "fishing");
  std::ofstream csv(std::filesystem::path(FC_TEST_OUT_DIR) / "fishing" / "fight_fps.csv");
  csv << "level,player,fish_id,fps,wins,runs,mean_s,max_s,mean_danger_s,mean_line_hp_used\n";
  for (int level : {1, 30}) {
    for (Player player : {Player::kKeyboard, Player::kMouse}) {
      const char* pname = player == Player::kKeyboard ? "keyboard" : "mouse";
      Stats all[3];
      double used_all[3] = {0, 0, 0};
      for (int id : fish) {
        for (int f = 0; f < 3; ++f) {
          Stats st;
          double danger = 0, used = 0;
          for (int s = 0; s < kSeeds; ++s) {
            const FightResult r = play(id, sim_size(id, s, kSeeds), static_cast<std::uint32_t>(s * 7919 + id),
                                       player, level, 300.0f, w4, 1.0f / kFps[f]);
            st.add(r);
            all[f].add(r);
            danger += r.danger_s;
            used += r.line_hp - r.line_hp_left;
          }
          used_all[f] += used;
          char line[256];
          std::snprintf(line, sizeof(line), "%d,%s,%d,%g,%d,%d,%.2f,%.2f,%.2f,%.1f\n", level, pname, id,
                        static_cast<double>(kFps[f]), st.wins, st.runs, st.mean(), st.max_s, danger / kSeeds,
                        used / kSeeds);
          csv << line;
          CHECK(st.runs == kSeeds);
        }
      }
      const int n = static_cast<int>(std::size(fish)) * kSeeds;
      std::printf("fight_fps level %2d %-8s: wins %d / %d / %d of %d, mean fight %.2f / %.2f / %.2f s (%+.1f %% / "
                  "%+.1f %%), max %.1f / %.1f / %.1f s, line HP used %.0f / %.0f / %.0f at 60 / 155 / 240 fps\n",
                  level, pname, all[0].wins, all[1].wins, all[2].wins, n, all[0].mean(), all[1].mean(), all[2].mean(),
                  (all[1].mean() / all[0].mean() - 1) * 100, (all[2].mean() / all[0].mean() - 1) * 100,
                  all[0].max_s, all[1].max_s, all[2].max_s, used_all[0] / n, used_all[1] / n, used_all[2] / n);
      INFO("level " << level << " " << pname);
      for (int f = 1; f < 3; ++f) {
        CHECK(all[f].mean() >= all[0].mean() * 0.95);
        CHECK(all[f].mean() <= all[0].mean() * 1.05);
      }
      for (int f = 0; f < 3; ++f) CHECK(all[f].pct() >= 95);
    }
  }
}

TEST_CASE("unit.strike_window_fps", "[assets][fishing]") {
  // Perch 28.63 cm (O1 run 5's first catch) and an Alligator Gar: one Space press swept over the
  // bite clip in 10 ms steps at each frame rate; the hooked interval must be the clip's strike
  // window in seconds (frames / 30), within one frame of each rate.
  struct Case {
    int fish;
    float size;
    std::uint32_t seed;
  };
  for (const Case c : {Case{4, 28.63f, 11u}, Case{89, 183.0f, 5u}}) {
    for (int level : {1, 30}) {
      std::string clip;
      float wmin = -1, wmax = -1;
      float first[3], last[3];
      for (int f = 0; f < 3; ++f) {
        first[f] = -1;
        last[f] = -1;
        for (int k = 0; k <= 450; ++k) {
          const float tau = static_cast<float>(k) * 0.01f;
          const StrikeTry t = strike_try(c.fish, c.size, c.seed, level, kFps[f], tau);
          REQUIRE(t.bite_clip);
          if (clip.empty()) {
            clip = t.clip;
            wmin = t.window_min;
            wmax = t.window_max;
          }
          REQUIRE(t.clip == clip);  // the same bite at every frame rate
          if (t.hooked == 1) {
            if (first[f] < 0) first[f] = tau;
            last[f] = tau;
          }
        }
      }
      REQUIRE(wmin >= 0);
      const float w0 = wmin / 30.0f, w1 = wmax / 30.0f;
      std::printf("strike_window fish %d level %2d clip %s: window frames %.0f..%.0f = %.3f..%.3f s; hooked presses "
                  "%.2f..%.2f / %.2f..%.2f / %.2f..%.2f s at 60 / 155 / 240 fps\n",
                  c.fish, level, clip.c_str(), static_cast<double>(wmin), static_cast<double>(wmax),
                  static_cast<double>(w0), static_cast<double>(w1), first[0], last[0], first[1], last[1], first[2],
                  last[2]);
      for (int f = 0; f < 3; ++f) {
        INFO("fish " << c.fish << " level " << level << " at " << kFps[f] << " fps: hooked " << first[f] << ".."
                     << last[f] << " s, window " << w0 << ".." << w1 << " s");
        const float frame = 1.0f / kFps[f] + 0.011f;  // one frame + the 10 ms sweep step
        CHECK(first[f] >= w0 - frame);
        CHECK(first[f] <= w0 + frame);
        CHECK(last[f] >= w1 - frame);
        CHECK(last[f] <= w1 + frame);
      }
    }
  }
}
