// W4 acceptance (ctest -L world; these also carry the label assets because they read the REAL
// FISH.FOB, FISHMENU.TXT, STRINGDATA, GAMEINMESSAGE and the maps' chairs from the install).
//
//   world.fishing_sim        10,000 seeded casts per map through the real FishingService
//   world.fishing_golden     the same seed gives the same sequence (golden hash)
//   world.fishing_sequence   one catch between the real client handlers and the world service
//   world.fishing_levelup    a catch that crosses levels adds LevelUpNotify after UpdateExp
//   world.fishing_lost       a lost fight: FightingFinishReply 0 (stay seated), rod wear, no reward
//   world.fishing_rod_breaks a lost fight that breaks the rod: FightingFinishReply 2 (G4b, A-G4B-01)
//   world.fishing_refusals   seats, ready, cast checks, strike without a bite, keep-net full
//   world.fishing_catalog_persist  catalog registration and keep-net/catalog after a restart
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "fishing_test_support.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/fishing_handlers.h"
#include "headless_client.h"
#include "world/fishing.h"
#include "world/fishing_rules.h"
#include "world/progression.h"
#include "world/rules.h"
#include "world/world_service.h"

namespace fs = std::filesystem;
namespace msg = fc::net::msg;
using fc::test::HeadlessClient;
using fc::test::real_data;
using fc::test::real_vfs;
using fc::test::RecordingHost;
using fc::world::FishingService;
using fc::world::SpeciesTable;
using fc::world::WorldConfig;
using fc::world::WorldRules;
using fc::world::WorldService;

namespace {

constexpr int kCasts = 10000;

// The golden hash of world.fishing_sim with the embedded rules and seeds 1000 + map. Update it
// (and say why in the commit) only when a rule in data/world_rules.json or the draw order of
// roll_bite changes on purpose.
// GCORE (A-GC-13): fishing.fight.hp_floor 10 -> 400 changes every StrikeFishReply p4.
// O1 (2026-11-16): stored fish value = shop sell price (A-O1-06), was the exp product.
// FIX4 (A-FIX4-01): p0 per level (x0.15 below 11), the bonus p2 carries the fraction,
// turns_per_factor 400 and hp_floor 1000 change every StrikeFishReply p0, p2 and p4.
// L11 (merged over FIX4): FightingFinishReply map of the catch (A-L11-01), the price
// is computed at sale time.
// FIX7 (A-FIX7-01): bite_delay_s 3-10 -> 5-15 (now the wait after the landing) changes every delay.
// FIX5 (A-FIX5-01/02): p4 = the character's HP (no hp_floor), start HP 300, changes every p4.
constexpr std::uint64_t kGoldenHash = 0x48451B21D46BA17Cull;  // FIX5 + FIX7 combined (coordinator merge)

const SpeciesTable& species() {
  static const SpeciesTable t = SpeciesTable::from_game_data(real_data());
  return t;
}

struct SimResult {
  std::uint64_t hash = 0;
  std::map<std::uint32_t, int> caught;  // fish id -> count
  int float_double_differences = 0;     // the exp formula in float (x87 PC_24) vs double
  int levels = 1;
  // FIX7: the wait after the landing (A-FIX7-01), by bait match.
  double wait_min = 1e9, wait_max = 0;
  double wait_sum[2] = {0, 0};  // [no match, match]
  int wait_n[2] = {0, 0};
};

// FIX7: does the cast's bait attract the bitten species (bait_rules, multiplier > 1)?
bool bait_matches(const fc::world::FishingRules& r, std::int32_t bait, std::uint32_t fish) {
  for (const auto& b : r.bait_rules) {
    if (bait == 0 || !(b.multiplier > 1.0)) continue;
    if (std::find(b.bait_codes.begin(), b.bait_codes.end(), bait) == b.bait_codes.end()) continue;
    if (std::find(b.fish.begin(), b.fish.end(), fish) != b.fish.end()) return true;
  }
  return false;
}

// One map: kCasts casts through the real FishingService, each landed, every message decoded.
SimResult simulate(int map, std::uint64_t seed, const WorldRules& rules) {
  const SpeciesTable& sp = species();
  RecordingHost h;
  h.ch.char_id = 1;
  h.ch.slot = 1;
  h.ch.level = 1;
  h.ch.hp = h.ch.hp_max = 100;
  FishingService f(rules, sp, {}, seed, h.host());
  f.enter_zone(map, 1001);
  f.on_take_chair(msg::TakeChairReq{});
  REQUIRE(h.last<msg::TakeChairReply>()->status == 1);
  f.on_fishing_ready();
  REQUIRE(h.last<msg::FishingReadyNotify>()->object_id == 1001);

  std::set<std::uint32_t> pool;
  for (const auto& e : *rules.fishing.pool(map)) pool.insert(e.fish_id);
  REQUIRE_FALSE(pool.empty());

  SimResult res;
  fc::test::Fnv64 hash;
  const std::int32_t baits[4] = {0, 0x0A0003, 0x0A0005, 0x0A0001};
  for (int i = 0; i < kCasts; ++i) {
    f.set_hour_override(static_cast<float>((i * 7) % 24) + 0.25f);  // day and night
    for (auto& kn : h.ch.inventory.keep_net()) kn.reset();
    // bait through the gear interface (W3 will do this from the inventory)
    fc::world::StarterGear gear(baits[i % 4]);
    f.set_gear(&gear);
    const std::size_t mark = h.sent.size();
    msg::ThrowCorkReq cast;
    cast.cast_x = 10.0f;
    cast.cast_z = 10.0f;
    cast.power = 2.4f;
    f.on_throw_cork(cast);
    REQUIRE(h.last<msg::ThrowCorkReply>()->status == 1);
    const auto bite = *f.pending_bite();
    const fc::world::SpeciesInfo& s = *sp.find(bite.fish_id);
    // pool, enabled, never the boss, size in (0, 1]
    INFO("map " << map << " cast " << i << " fish " << bite.fish_id);
    REQUIRE(pool.count(bite.fish_id) == 1);
    REQUIRE(s.enabled());
    REQUIRE(bite.fish_id != fc::world::kBossFishId);
    REQUIRE(bite.factor > 0.0f);
    REQUIRE(bite.factor <= 1.0f);
    REQUIRE(bite.length_cm > 0.0f);
    REQUIRE(bite.length_cm <= s.max_cm);
    REQUIRE(bite.length_cm == static_cast<float>(std::round(static_cast<double>(bite.factor) * s.max_cm * 100.0) / 100.0));
    REQUIRE(bite.delay_s >= rules.fishing.bite_delay_min_s);
    REQUIRE(bite.delay_s <= rules.fishing.bite_delay_max_s);
    // FIX7: the bite waits for the cork's flight (no cast motion here: the body's longest cast,
    // C01 6 s) and then the wait after the landing, inside bite_delay_s (A-FIX7-01).
    const double flight = f.pending_flight_s(), wait = f.pending_wait_s();
    REQUIRE(flight == fc::world::cast_flight_s(1, 0));
    REQUIRE(wait >= rules.fishing.bite_delay_min_s);
    REQUIRE(wait <= rules.fishing.bite_delay_max_s);
    const int matched = bait_matches(rules.fishing, baits[i % 4], bite.fish_id) ? 1 : 0;
    res.wait_min = std::min(res.wait_min, wait);
    res.wait_max = std::max(res.wait_max, wait);
    res.wait_sum[matched] += wait;
    ++res.wait_n[matched];

    f.tick(static_cast<float>(flight));
    REQUIRE(h.sent.size() == mark + 1);  // the cork has just landed: no bite
    f.tick(static_cast<float>(rules.fishing.bite_delay_min_s) - 0.01f);
    REQUIRE(h.sent.size() == mark + 1);  // no bite before the minimum wait after the landing
    f.tick(static_cast<float>(wait - rules.fishing.bite_delay_min_s) + 0.02f);
    const auto* b = h.last<msg::BiteFishNotify>();
    REQUIRE(h.sent.size() == mark + 2);
    REQUIRE(b->object_id == 1001);
    REQUIRE(b->fish_id == bite.fish_id);
    REQUIRE(b->size_factor_f32 == bite.length_cm);

    msg::StrikeFishTrade st;
    st.object_id = 1001;
    st.strike_flag = 1;
    f.on_strike(st);
    const auto* sr = h.last<msg::StrikeFishReply>();
    REQUIRE(sr->fish_id == bite.fish_id);
    const auto fp = fc::world::fight_params(rules.fishing, s, bite.length_cm, h.ch.level, h.ch.hp);
    REQUIRE(static_cast<std::uint16_t>(sr->p0) == fp.p0);
    REQUIRE(fp.p0 >= 1);
    REQUIRE(static_cast<std::int16_t>(sr->p4) == fp.p4);
    const auto row = fc::world::fight_table_row(fp);
    REQUIRE(fc::world::fight_table_value(row[0]) == fp.p0);  // the read-back the fight code does
    REQUIRE(fc::world::fight_table_value(row[1]) == fp.p1);
    REQUIRE(fc::world::fight_table_value(row[2]) == fp.p2);
    REQUIRE(fc::world::fight_table_value(row[3]) == fp.p3);
    REQUIRE(fc::world::fight_table_value(row[4]) == fp.p4);

    const std::uint32_t exp_before = h.ch.exp;
    msg::FightingFinishReq fin;
    fin.result = 1;
    fin.fish_or_monster_id = bite.fish_id;
    f.on_fighting_finish(fin);
    const auto* fr = h.last<msg::FightingFinishReply>();
    REQUIRE(fr->status == 1);
    REQUIRE(fr->at_0c == bite.fish_id);
    REQUIRE(fr->at_10 == bite.length_cm);
    REQUIRE(fr->at_1c == 3);
    // The client display formula (independent port in fl_network) == what the server
    // credits as exp. is the map of the catch (L11, A-L11-01; it was the sell price
    // before, A-O1-06), and the keep-net record keeps it.
    const int shown = fc::net::catch_line_exp(fr->at_10, s.f5105, s.f5107, false);
    REQUIRE(shown >= 0);
    REQUIRE(fr->at_18 == static_cast<std::uint32_t>(map));
    REQUIRE(h.ch.inventory.keep_net()[fr->at_1d]->caught_map == map);
    const auto* ue = h.last<msg::UpdateExpNotify>();
    REQUIRE(ue->value - exp_before == static_cast<std::uint32_t>(shown));
    REQUIRE(h.ch.inventory.keep_net_count() == 1);
    const double dbl = std::trunc(static_cast<double>(fr->at_10) * static_cast<double>(0.1f) * s.f5107 * s.f5105);
    if (static_cast<int>(dbl) != shown) ++res.float_double_differences;

    ++res.caught[bite.fish_id];
    hash.add(map);
    hash.add(bite.fish_id);
    hash.add(std::bit_cast<std::uint32_t>(bite.length_cm));
    hash.add(std::bit_cast<std::uint32_t>(bite.delay_s));
    hash.add(fr->at_18);
    hash.add(sr->p0);
    hash.add(sr->p1);
    hash.add(sr->p2);
    hash.add(sr->p3);
    hash.add(sr->p4);
    hash.add(ue->value);
  }
  res.hash = hash.h;
  res.levels = h.ch.level;
  return res;
}

fs::path temp_profile(const std::string& name) {
  const fs::path dir = fs::temp_directory_path() / "fc_world_tests" / name;
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  return dir;
}

WorldConfig real_config(const fs::path& dir) {
  WorldConfig cfg;
  cfg.save_file = dir / "profile.json";
  cfg.now = [] { return static_cast<std::time_t>(1180699200); };
  cfg.data = &real_data();
  cfg.seats = fc::world::flm_seat_source(real_vfs());
  cfg.rules.fixed_time = true;  // 12:00, day
  cfg.rules.fixed_hour = 12;
  cfg.rules.fixed_minute = 0;
  cfg.seed = 7;
  return cfg;
}

// Login -> slot 0 (The Sanctuary) -> create -> select -> zone (state 7).
void enter_world(HeadlessClient& c, const std::string& name, bool create = true) {
  REQUIRE(c.connect_login());
  c.frame(3);
  REQUIRE(c.click_slot(0));
  c.frame(3);
  if (create) {
    msg::CharCreateReq req;
    req.avatar_slot_1to4 = 1;
    req.name = name;
    REQUIRE(fc::net::send_char_create_req(c.net_, req) == fc::net::SendResult::kSent);
    c.frame(2);
  }
  for (std::uint32_t i = 0; i < 4; ++i) {
    if (c.g_.chars[i].name == name) c.g_.selected_char = i;
  }
  msg::CharSelectReq sel;
  sel.name = name;
  REQUIRE(fc::net::send_char_select_req(c.net_, sel) == fc::net::SendResult::kSent);
  c.frame(4);
  REQUIRE(c.state_ == 7);
}

std::vector<std::string> since(const std::vector<std::string>& v, std::size_t from) {
  return std::vector<std::string>(v.begin() + static_cast<std::ptrdiff_t>(std::min(from, v.size())), v.end());
}

// Sit on `seat`, ready, cast next to it; returns the frames until the bite.
int sit_cast_wait_bite(HeadlessClient& c, WorldService& w, int seat) {
  REQUIRE(fc::net::send_take_chair(c.net_, seat) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(fc::net::send_fishing_ready(c.net_) == fc::net::SendResult::kSent);  // S2 begin
  c.frame(1);
  const auto& seats = w.fishing().seats_of(w.state_json()["session"]["map_index"].get<int>());
  REQUIRE(seats.has_value());
  const auto& si = (*seats)[static_cast<std::size_t>(seat)];
  REQUIRE(fc::net::send_throw_cork(c.net_, si.x + 4.0f, si.z + 4.0f, 2.4f) == fc::net::SendResult::kSent);
  c.frame(1);
  int frames = 0;
  while (c.g_.fishing.bite_count == 0 && frames < 60 * 30) {
    c.frame(1);
    ++frames;
  }
  REQUIRE(c.g_.fishing.bite_count == 1);
  return frames;
}

}  // namespace

TEST_CASE("world.fishing_pools_valid", "[world][assets]") {
  const WorldRules& r = fc::world::default_rules();
  const auto problems = fc::world::validate_pools(r.fishing, species());
  for (const auto& p : problems) UNSCOPED_INFO(p);
  CHECK(problems.empty());
  REQUIRE(species().rows.size() == 95);
  CHECK(species().find(0)->max_cm == 102.0f);  // FISHMENU "102cm"
  CHECK(species().find(0)->max_from_menu);
  CHECK(species().find(68)->max_cm == 260.0f);  // Shamuri: FISHMENU "-" -> f510d (A-W4-05)
  CHECK_FALSE(species().find(94)->enabled());   // the boss
  for (int map = 0; map < fc::world::kFishingMaps; ++map) {
    INFO("map " << map);
    CHECK_FALSE(r.fishing.pool(map)->empty());
    // at level 1, by day and at night, every map has something that bites
    CHECK_FALSE(fc::world::pool_weights(r.fishing, species(), map, 1, 0, 12.0f).empty());
    CHECK_FALSE(fc::world::pool_weights(r.fishing, species(), map, 1, 0, 23.0f).empty());
  }
}

TEST_CASE("world.fishing_sim", "[world][assets]") {
  const WorldRules& rules = fc::world::default_rules();
  fc::test::Fnv64 all;
  int diffs = 0;
  double wsum[2] = {0, 0};
  int wn[2] = {0, 0};
  for (int map = 0; map < fc::world::kFishingMaps; ++map) {
    const SimResult r = simulate(map, 1000 + static_cast<std::uint64_t>(map), rules);
    // FIX7: every wait inside bite_delay_s, and the waits really vary (A-FIX7-01).
    CHECK(r.wait_min >= rules.fishing.bite_delay_min_s);
    CHECK(r.wait_max <= rules.fishing.bite_delay_max_s);
    CHECK(r.wait_max - r.wait_min > 4.0);
    std::printf("map %d: wait after landing %.2f..%.2f s, mean %.2f s with a matching bait (%d), %.2f s without (%d)\n", map,
                r.wait_min, r.wait_max, r.wait_n[1] ? r.wait_sum[1] / r.wait_n[1] : 0.0, r.wait_n[1],
                r.wait_n[0] ? r.wait_sum[0] / r.wait_n[0] : 0.0, r.wait_n[0]);
    for (int k = 0; k < 2; ++k) {
      wsum[k] += r.wait_sum[k];
      wn[k] += r.wait_n[k];
    }
    all.add(r.hash);
    diffs += r.float_double_differences;
    int total = 0;
    for (const auto& [id, n] : r.caught) total += n;
    CHECK(total == kCasts);
    std::string line = "map " + std::to_string(map) + " (level " + std::to_string(r.levels) + "): ";
    for (const auto& [id, n] : r.caught) line += std::to_string(id) + ":" + std::to_string(n) + " ";
    std::printf("%s\n", line.c_str());
  }
  std::printf("fishing_sim: 11 x %d casts, exp formula float-vs-double differences %d, hash 0x%016llX\n", kCasts,
              diffs, static_cast<unsigned long long>(all.h));
  // A matching bait shortens the wait (A-FIX7-01: 0.3 of the range).
  REQUIRE(wn[0] > 0);
  REQUIRE(wn[1] > 0);
  CHECK(wsum[1] / wn[1] + 2.0 < wsum[0] / wn[0]);
  CHECK(all.h == kGoldenHash);
}

TEST_CASE("world.fishing_golden", "[world][assets]") {
  const WorldRules& rules = fc::world::default_rules();
  const SimResult a = simulate(3, 42, rules);
  const SimResult b = simulate(3, 42, rules);
  const SimResult c = simulate(3, 43, rules);
  CHECK(a.hash == b.hash);
  CHECK(a.caught == b.caught);
  CHECK(a.hash != c.hash);
}

TEST_CASE("world.fishing_sequence", "[world][assets]") {
  const fs::path dir = temp_profile("fishing_sequence");
  WorldService w(real_config(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  enter_world(c, "Fisher");
  const std::int32_t gold0 = c.g_.player.info.gold;
  REQUIRE(gold0 == 1000);
  const std::size_t from = c.received_.size();

  const int frames = sit_cast_wait_bite(c, w, 0);
  // FIX7: the headless client sends no cast motion, so the world waits for the body's longest cast
  // (C01, 6 s) and then 5..15 s (bite_delay_s); one frame is 1/60 s of the fake clock.
  CHECK(frames >= static_cast<int>((6.0 + 5.0) * 60) - 2);
  CHECK(frames <= static_cast<int>((6.0 + 15.0) * 60) + 2);
  const auto bite = c.g_.fishing;
  REQUIRE(fc::net::send_strike(c.net_, c.g_, true) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(fc::net::send_fighting_finish(c.net_, c.g_, true, static_cast<std::uint32_t>(bite.fish_id), 123.0f) ==
          fc::net::SendResult::kSent);
  c.frame(1);

  // W3's equipment: the cast uses one Earthworm (UsedItemNotify) and the catch wears the rod
  // (ChangeDurabilityNotify, after the rewards).
  const std::vector<std::string> expected = {"TakeChairReply",   "FishingReadyNotify",    "ThrowCorkReply",
                                             "UsedItemNotify",   "BiteFishNotify",        "StrikeFishReply",
                                             "FightingFinishReply", "UpdateGoldNotify",   "UpdateExpNotify",
                                             "ChangeDurabilityNotify"};
  CHECK(since(c.received_, from) == expected);

  // What the client handlers did with it.
  const auto& f = c.g_.fishing;
  CHECK(f.seated);
  CHECK(f.take_chair_status == 1);
  CHECK(f.ready_count == 1);
  CHECK(f.cork_landed == 1);
  const auto& sp = *species().find(static_cast<std::uint32_t>(f.last_catch.fish_id));
  CHECK(f.bite_size == f.last_catch.length_cm);
  CHECK(f.distance == f.bite_size * sp.f5106 * 0.15f);  // level 1 < 11
  CHECK(f.fight_table_built);
  CHECK(f.fight_table[0] == f.fight_table[49]);
  CHECK(f.finish_status == 1);
  CHECK(f.last_catch.category == 3);
  const auto& kn = c.g_.player.keep_net[f.last_catch.slot];
  CHECK(kn.fish_id == static_cast<std::int32_t>(f.last_catch.fish_id));
  CHECK(kn.length_cm == f.last_catch.length_cm);
  // exp: the shown number == the server's credit; ping unchanged (A-W4-03)
  CHECK(f.last_exp_display > 0);
  CHECK(c.g_.player.info.exp == static_cast<std::uint32_t>(f.last_exp_display));
  CHECK(c.g_.player.info.gold == gold0);
  char line[256];
  std::snprintf(line, sizeof line, "%s %.2fcm is added to net. You earned %d experience points", sp.name.c_str(),
                static_cast<double>(f.last_catch.length_cm), f.last_exp_display);
  CHECK(f.last_catch_line == line);
  REQUIRE_FALSE(c.chat_lines_.empty());
  CHECK(c.chat_lines_.back() == line);
  CHECK(c.g_.player.equipment[10].count == 19);  // 20 starter Earthworms - 1 cast
  const auto st = w.state_json();
  CHECK(st["char"]["keepnet"]["count"] == 1);
  CHECK(st["char"]["gold"] == gold0);
  CHECK(st["char"]["exp"] == f.last_exp_display);
  CHECK(st["fishing"]["phase"] == "idle");
  std::printf("fishing_sequence: %s (fish %u, %d frames to the bite)\n", line, f.last_catch.fish_id, frames);
}

TEST_CASE("world.fishing_levelup", "[world][assets]") {
  const fs::path dir = temp_profile("fishing_levelup");
  WorldConfig cfg = real_config(dir);
  cfg.rules.progression.base = 1.0;  // a fast curve: 1, 2, 5, 8, 11 ... exp per level
  WorldService w(std::move(cfg));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  enter_world(c, "Leveler");
  const std::size_t from = c.received_.size();
  sit_cast_wait_bite(c, w, 1);
  REQUIRE(fc::net::send_strike(c.net_, c.g_, true) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(fc::net::send_fighting_finish(c.net_, c.g_, true, static_cast<std::uint32_t>(c.g_.fishing.fish_id), 0) ==
          fc::net::SendResult::kSent);
  c.frame(1);
  const auto got = since(c.received_, from);
  REQUIRE(got.size() > 10);
  const std::vector<std::string> head(got.begin(), got.begin() + 9);
  CHECK(head == std::vector<std::string>{"TakeChairReply", "FishingReadyNotify", "ThrowCorkReply", "UsedItemNotify",
                                         "BiteFishNotify", "StrikeFishReply", "FightingFinishReply",
                                         "UpdateGoldNotify", "UpdateExpNotify"});
  for (std::size_t i = 9; i + 1 < got.size(); ++i) CHECK(got[i] == "LevelUpNotify");
  CHECK(got.back() == "ChangeDurabilityNotify");
  const int level = w.state_json()["char"]["level"].get<int>();
  CHECK(level == 1 + static_cast<int>(got.size() - 10));
  CHECK(c.g_.player.info.level == level);
  CHECK(c.g_.fishing.level_ups == level - 1);
  CHECK(c.g_.player.info.exp_progress >= 0.0f);
  CHECK(c.g_.player.info.exp_progress <= 100.0f);  // percent on the wire (A-O1-04)
  // The bar the HUD prints is the world's fraction in percent (reads 0..100).
  CHECK(c.g_.player.info.exp_progress ==
        fc::world::exp_bar_percent(w.state_json()["char"]["exp_progress"].get<float>()));
}

TEST_CASE("world.fishing_lost", "[world][assets]") {
  const fs::path dir = temp_profile("fishing_lost");
  WorldService w(real_config(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  enter_world(c, "Loser");
  const auto before = w.state_json()["char"];
  sit_cast_wait_bite(c, w, 2);
  REQUIRE(fc::net::send_strike(c.net_, c.g_, true) == fc::net::SendResult::kSent);
  c.frame(1);
  const std::size_t from = c.received_.size();
  REQUIRE(fc::net::send_fighting_finish(c.net_, c.g_, false, static_cast<std::uint32_t>(c.g_.fishing.fish_id), 0) ==
          fc::net::SendResult::kSent);
  c.frame(2);
  // G4b (A-G4B-01): the fish got away: status 0, the avatar stays seated; the rod wears 1.
  CHECK(since(c.received_, from) == std::vector<std::string>{"FightingFinishReply", "ChangeDurabilityNotify"});
  CHECK(c.g_.fishing.finish_status == 0);
  CHECK(c.g_.fishing.lost_count == 1);
  CHECK(c.g_.fishing.seated);
  CHECK(c.g_.player.equipment[8].durability == 49);
  CHECK_FALSE(std::any_of(c.ui_.begin(), c.ui_.end(), [](const auto& u) { return u.msg == 0x2082150u; }));
  const auto after = w.state_json()["char"];
  CHECK(after["keepnet"]["count"] == 0);
  CHECK(after["exp"] == before["exp"]);
  CHECK(after["gold"] == before["gold"]);
  CHECK(after["level"] == before["level"]);
  CHECK(after["fishing"]["fights_lost"] == 1);
  CHECK(c.g_.player.info.exp == 0);
  for (const auto& e : c.g_.player.keep_net) CHECK(e.fish_id == -1);
}

// FIX5 (A-FIX5-01..03): the line HP is the character's HP. StrikeFishReply p4 = the world's HP (no
// floor); a fight lost on a snapped line reports HP 0 (s4) and the world keeps it; outside a fight
// the world regenerates it like the client (+1 per 0.4 s), and the next p4 is that HP.
TEST_CASE("world.fishing_line_hp", "[world][assets]") {
  const fs::path dir = temp_profile("fishing_line_hp");
  WorldService w(real_config(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  enter_world(c, "LineHp");
  const int hp0 = w.state_json()["char"]["hp"].get<int>();
  CHECK(hp0 == fc::world::default_rules().start.hp_max);  // a new character is full
  CHECK(c.g_.player.info.hp == hp0);
  sit_cast_wait_bite(c, w, 2);
  REQUIRE(fc::net::send_strike(c.net_, c.g_, true) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(c.g_.fishing.fight_table_built);
  CHECK(fc::world::fight_table_value(c.g_.fishing.fight_table[0][4]) == hp0);  // p4 = HP
  // No regeneration while the fight runs.
  c.frame(120);
  CHECK(w.state_json()["char"]["hp"].get<int>() == hp0);
  // The line snapped: the client's HP is the empty slot 4, FightingFinishReq s4 = 0.
  c.g_.player.info.hp = 0;
  REQUIRE(fc::net::send_fighting_finish(c.net_, c.g_, false, static_cast<std::uint32_t>(c.g_.fishing.fish_id), 0) ==
          fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(c.g_.fishing.finish_status == 0);
  const int lost_hp = w.state_json()["char"]["hp"].get<int>();
  CHECK(lost_hp <= 1);  // 0, plus at most one regeneration step in the same frame
  // 6 s outside the fight: 1 HP per 0.4 s with the residual dropped at every step (24 frames of
  // 1/60 s per HP): 360 frames = 15 HP.
  c.frame(360);
  const int regen_hp = w.state_json()["char"]["hp"].get<int>();
  CHECK(regen_hp >= lost_hp + 14);
  CHECK(regen_hp <= lost_hp + 15);
  // The next fight's line HP is the regenerated HP, not a floor (the avatar is still seated).
  REQUIRE(fc::net::send_fishing_ready(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  const auto& seats = w.fishing().seats_of(w.state_json()["session"]["map_index"].get<int>());
  REQUIRE(seats.has_value());
  const auto& si = (*seats)[2];
  REQUIRE(fc::net::send_throw_cork(c.net_, si.x + 4.0f, si.z + 4.0f, 2.4f) == fc::net::SendResult::kSent);
  for (int i = 0; i < 60 * 60 && c.g_.fishing.bite_count < 2; ++i) c.frame(1);
  REQUIRE(c.g_.fishing.bite_count == 2);
  const int at_strike = w.state_json()["char"]["hp"].get<int>();
  CHECK(at_strike > regen_hp);  // it kept growing while waiting for the bite
  CHECK(at_strike < hp0);
  REQUIRE(fc::net::send_strike(c.net_, c.g_, true) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(fc::world::fight_table_value(c.g_.fishing.fight_table[0][4]) == at_strike);
}

TEST_CASE("world.fishing_rod_breaks", "[world][assets]") {
  // G4b (A-G4B-01): the coordinator's rule: only a lost fight that breaks the rod (durability
  // reaches 0) answers 2, so the client stands up (S7) and hides the fish-god count frame.
  const fs::path dir = temp_profile("fishing_rod_breaks");
  WorldService w(real_config(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  enter_world(c, "Breaker");
  sit_cast_wait_bite(c, w, 2);
  REQUIRE(w.wear_rod(49));  // 50 -> 1: the next lost fight breaks it
  REQUIRE(fc::net::send_strike(c.net_, c.g_, true) == fc::net::SendResult::kSent);
  c.frame(1);
  const std::size_t from = c.received_.size();
  REQUIRE(fc::net::send_fighting_finish(c.net_, c.g_, false, static_cast<std::uint32_t>(c.g_.fishing.fish_id), 0) ==
          fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(since(c.received_, from) == std::vector<std::string>{"FightingFinishReply", "ChangeDurabilityNotify"});
  CHECK(c.g_.fishing.finish_status == 2);
  CHECK(c.g_.player.equipment[8].durability == 0);
  CHECK(std::any_of(c.ui_.begin(), c.ui_.end(), [](const auto& u) { return u.msg == 0x2082150u; }));
  CHECK(w.check_cast() != 0);  // a broken rod refuses the next cast (W3)
}

TEST_CASE("world.fishing_refusals", "[world][assets]") {
  const fs::path dir = temp_profile("fishing_refusals");
  WorldConfig cfg = real_config(dir);
  cfg.rules.keep_net = 1;  // one fish fills the keep-net
  WorldService w(std::move(cfg));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  enter_world(c, "Refused");
  auto replies = [&](std::size_t from) { return since(c.received_, from); };

  // A strike without a bite is ignored.
  std::size_t from = c.received_.size();
  REQUIRE(fc::net::send_strike(c.net_, c.g_, true) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(replies(from).empty());

  // Sanctuary seat 51 needs level 100; seat 255 does not exist.
  const auto& seats = *w.fishing().seats_of(0);
  REQUIRE(seats.size() > 51);
  CHECK(seats.size() < 255);
  fc::net::send_take_chair(c.net_, 51);
  c.frame(1);
  CHECK(c.g_.fishing.take_chair_status == 0);
  CHECK(c.chat_lines_.back() == "This seat is already taken.");  // GAMEIN 0x15
  fc::net::send_take_chair(c.net_, 255);
  c.frame(1);
  CHECK(c.g_.fishing.take_chair_status == 0);

  // Cast before sitting / before ready.
  from = c.received_.size();
  fc::net::send_throw_cork(c.net_, seats[3].x, seats[3].z, 2.4f);
  c.frame(1);
  CHECK(replies(from) == std::vector<std::string>{"ThrowCorkReply"});
  CHECK(c.g_.fishing.cork_landed == 0);
  fc::net::send_take_chair(c.net_, 3);
  c.frame(1);
  CHECK(c.g_.fishing.take_chair_status == 1);
  fc::net::send_take_chair(c.net_, 4);  // already seated elsewhere
  c.frame(1);
  CHECK(c.g_.fishing.take_chair_status == 0);
  fc::net::send_throw_cork(c.net_, seats[3].x, seats[3].z, 2.4f);  // not ready yet
  c.frame(1);
  CHECK(c.g_.fishing.cork_landed == 0);
  fc::net::send_fishing_ready(c.net_);
  c.frame(1);
  fc::net::send_throw_cork(c.net_, seats[3].x + 500.0f, seats[3].z, 2.4f);  // out of reach
  c.frame(1);
  CHECK(c.g_.fishing.cork_landed == 0);
  fc::net::send_throw_cork(c.net_, seats[3].x, seats[3].z, 0.0f);  // no power
  c.frame(1);
  CHECK(c.g_.fishing.cork_landed == 0);

  // A miss (flag 0): no reply, the cast is over; the next cast works.
  fc::net::send_throw_cork(c.net_, seats[3].x + 2.0f, seats[3].z + 2.0f, 2.4f);
  c.frame(1);
  CHECK(c.g_.fishing.cork_landed == 1);
  fc::net::send_throw_cork(c.net_, seats[3].x + 2.0f, seats[3].z + 2.0f, 2.4f);  // a cast is running
  c.frame(1);
  CHECK(c.g_.fishing.cork_landed == 1);
  for (int i = 0; i < 60 * 22 && c.g_.fishing.bite_count == 0; ++i) c.frame(1);
  REQUIRE(c.g_.fishing.bite_count == 1);
  from = c.received_.size();
  fc::net::send_strike(c.net_, c.g_, false);
  c.frame(2);
  CHECK(replies(from).empty());
  CHECK(w.state_json()["fishing"]["phase"] == "idle");
  CHECK(w.state_json()["char"]["fishing"]["strikes_missed"] == 1);

  // Catch one fish: the keep-net (capacity 1) is full, the next cast is refused (GAMEIN 0x1E).
  fc::net::send_throw_cork(c.net_, seats[3].x + 2.0f, seats[3].z + 2.0f, 2.4f);
  c.frame(1);
  for (int i = 0; i < 60 * 22 && c.g_.fishing.bite_count == 1; ++i) c.frame(1);
  REQUIRE(c.g_.fishing.bite_count == 2);
  fc::net::send_strike(c.net_, c.g_, true);
  c.frame(1);
  fc::net::send_fighting_finish(c.net_, c.g_, true, static_cast<std::uint32_t>(c.g_.fishing.fish_id), 0);
  c.frame(1);
  CHECK(c.g_.fishing.finish_status == 1);
  const int landed = c.g_.fishing.cork_landed;
  fc::net::send_throw_cork(c.net_, seats[3].x + 2.0f, seats[3].z + 2.0f, 2.4f);
  c.frame(1);
  CHECK(c.g_.fishing.cork_landed == landed);

  // A bite that is never struck expires; a late strike is then ignored.
  // (finish without a fight -> status 0, the client's error path)
  from = c.received_.size();
  fc::net::send_fighting_finish(c.net_, c.g_, true, 1, 0);
  c.frame(1);
  CHECK(replies(from) == std::vector<std::string>{"FightingFinishReply"});
  CHECK(c.g_.fishing.finish_status == 0);

  // Rise: RiseChairNotify, the seat is free again.
  from = c.received_.size();
  fc::net::send_rise_chair(c.net_);
  c.frame(1);
  CHECK(replies(from) == std::vector<std::string>{"RiseChairNotify"});
  CHECK_FALSE(c.g_.fishing.seated);
  CHECK(w.state_json()["fishing"]["seat"] == -1);
}

TEST_CASE("world.fishing_catalog_persist", "[world][assets]") {
  const fs::path dir = temp_profile("fishing_catalog");
  std::uint32_t caught_fish = 0;
  float caught_len = 0;
  {
    WorldService w(real_config(dir));
    std::string err;
    REQUIRE(w.load(err));
    HeadlessClient c(w, &real_data());
    enter_world(c, "Album");
    for (int k = 0; k < 2; ++k) {  // two fish
      if (k == 0) {
        sit_cast_wait_bite(c, w, 5);
      } else {
        const auto& si = (*w.fishing().seats_of(0))[5];
        fc::net::send_throw_cork(c.net_, si.x + 1.0f, si.z + 1.0f, 2.4f);
        c.frame(1);
        for (int i = 0; i < 60 * 22 && c.g_.fishing.bite_count == 1; ++i) c.frame(1);
        REQUIRE(c.g_.fishing.bite_count == 2);
      }
      fc::net::send_strike(c.net_, c.g_, true);
      c.frame(1);
      fc::net::send_fighting_finish(c.net_, c.g_, true, static_cast<std::uint32_t>(c.g_.fishing.fish_id), 0);
      c.frame(1);
      REQUIRE(c.g_.fishing.finish_status == 1);
    }
    REQUIRE(w.state_json()["char"]["keepnet"]["count"] == 2);
    // Register keep-net slot 0 in the catalog.
    caught_fish = static_cast<std::uint32_t>(c.g_.player.keep_net[0].fish_id);
    caught_len = c.g_.player.keep_net[0].length_cm;
    const std::size_t from = c.received_.size();
    REQUIRE(fc::net::send_catalog_update(c.net_, c.g_, 0) == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(since(c.received_, from) == std::vector<std::string>{"CatalogUpdateReply"});
    CHECK(c.g_.player.keep_net[0].fish_id == -1);
    const auto& sp = *species().find(caught_fish);
    const auto& cat = c.g_.catalog[static_cast<std::size_t>(sp.catalog_no - 1)];
    CHECK(cat.registered == 1);
    CHECK(cat.fish_id == static_cast<std::int32_t>(caught_fish));
    CHECK(w.state_json()["char"]["keepnet"]["count"] == 1);
    // A wrong slot is refused.
    fc::net::send_catalog_update(c.net_, c.g_, 0);
    c.frame(1);
    CHECK(w.state_json()["char"]["keepnet"]["count"] == 1);
  }
  // Restart: the keep-net (1 fish) and the catalog arrive with the world-entry pushes.
  WorldService w(real_config(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  enter_world(c, "Album", false);
  int in_net = 0;
  for (const auto& e : c.g_.player.keep_net) in_net += e.fish_id >= 0 ? 1 : 0;
  CHECK(in_net == 1);
  const auto& sp = *species().find(caught_fish);
  const auto& cat = c.g_.catalog[static_cast<std::size_t>(sp.catalog_no - 1)];
  CHECK(cat.registered == 1);
  CHECK(cat.length_cm == caught_len);
  const auto st = w.state_json()["char"]["fishing"];
  CHECK(st["catches"] == 2);
  CHECK(st["catalog"].size() == 1);
  CHECK(st["species"].size() >= 1);
}
