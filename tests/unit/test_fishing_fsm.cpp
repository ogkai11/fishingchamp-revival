// The headless FLMyAvatar fishing FSM walked end to end by a scripted input trace:
// S2 (ready) -> aim -> click -> S3 cast -> bite -> S4 strike on the cork window -> S5 -> S6 fight
// (scripted reeler) -> finish -> S8 catch display -> click -> S2. Checks the exact message
// sequence and that every message encodes as the generated fl_network frame.
// Tables here are small hand-made FISH/CORK rows; the same walk on the real tables runs in
// tests/assets/test_fight_sim.cpp.
#include <catch2/catch_test_macros.hpp>

#include <vector>

#include "fl_network/message.h"
#include "fl_objects/fishing/fishing_tables.h"
#include "fl_objects/fishing/net_adapter.h"
#include "fishing_harness.h"

using namespace fc::fishing;
using fc::test::FishingRun;
using fc::test::float_bits;

namespace {

struct Tables {
  fc::data::FishTable fish;
  fc::data::CorkTable cork;
  Tables() {
    for (std::uint16_t i = 0; i < 6; ++i) {
      fc::data::FishRecord r;
      r.id = i;
      r.enabled = 1;
      r.name = "Test" + std::to_string(i);
      r.f5105 = float_bits(1.0f);
      r.f5106 = float_bits(100.0f);  // length scale -> fight distance = size * 100
      r.f5107 = float_bits(4.0f);
      r.f5108 = float_bits(60.0f);
      r.f5109 = float_bits(160.0f);  // base pull amplitude
      r.f510a = float_bits(1.0f);
      r.f510b = float_bits(3.0f);
      r.f510c = 2;
      fish.records.push_back(r);
    }
    fish.declared_count = 6;
    cork.pairs = {{1u, 2u}};  // cork type 1, base strength 2
    cork.singles = {1u};      // nibble kind 1
    for (int i = 0; i < 6; ++i) {
      std::array<std::uint32_t, 24> rec{};
      for (int c = 0; c < 6; ++c) {
        rec[static_cast<std::size_t>(c)] = 3;          // strength 3 -> C = 4 - (3 - 2) = 3
        rec[static_cast<std::size_t>(6 + 3 * c)] = 100;  // always kind 1
      }
      cork.records.push_back(rec);
    }
  }
};

FishingConfig make_config(const Tables& t, int scheme) {
  FishingConfig cfg;
  cfg.fish = &t.fish;
  cfg.cork = &t.cork;
  cfg.fighting = fc::test::fighting_data_reference();
  cfg.object_id = 77;
  cfg.char_type = 0;
  cfg.cork_index = 1;
  cfg.control_scheme = scheme;
  return cfg;
}

// Runs the walk up to the StrikeFishReply. Returns false on a timeout.
bool walk_to_fight(FishingRun& run, const Tables& t, int p4 = -1) {
  Events e;
  run.core.player().level = 30;
  run.core.enter_seated(e);
  run.frames(1);
  REQUIRE(run.core.state() == kSeated);
  for (int i = 0; i < 120 && run.core.anim() != tables::anim::kReady; ++i) run.step();
  REQUIRE(run.core.anim() == tables::anim::kReady);
  // Aim 50 px to the right in 5 frames, then click (left button up).
  for (int i = 0; i < 5; ++i) {
    run.cursor_x += 10;
    run.step();
  }
  REQUIRE(run.core.aim_angle() > 0.15f);
  run.step([](FrameInput& in) { in.lbutton_up = true; });
  const auto* cork = run.last<MsgThrowCorkReq>();
  REQUIRE(cork != nullptr);
  CHECK(cork->power == tables::kCastPower[2]);  // style 2 (|0.1525| <= 0.35), char type 0
  e.clear();
  run.core.on_throw_cork_reply(1, 12.0f, false, e);
  for (int i = 0; i < 600 && run.core.anim() != tables::anim::kCorkFloat; ++i) run.step();
  REQUIRE(run.core.state() == kCast);
  REQUIRE(run.core.anim() == tables::anim::kCorkFloat);
  run.frames(60);  // a second of waiting
  e.clear();
  run.core.on_bite(77, 0, 5, 40.0f, e);
  run.frames(1);
  REQUIRE(run.core.state() == kBite);
  CHECK(run.core.fish().distance0 == 4000.0f);  // 40 * f5106 100
  // Strike with Space while the cork's bite clip is inside its window.
  for (int i = 0; i < 1200 && run.count<MsgStrikeFishTrade>() == 0; ++i) {
    const bool go = run.cork_in_window();
    run.step([&](FrameInput& in) {
      if (go) in.key_pressed.set(dik::kSpace);
    });
  }
  const auto* strike = run.last<MsgStrikeFishTrade>();
  REQUIRE(strike != nullptr);
  CHECK(strike->strike_flag == 1);
  CHECK(strike->object_id == 77);
  CHECK(run.core.cork().a == 1);
  CHECK(run.core.cork().b == 1);
  CHECK(run.core.cork().c == 3);  // "Cork_113", window (38, 82)
  for (int i = 0; i < 600 && run.count<MsgFightingStartTrade>() == 0; ++i) run.step();
  const auto* start = run.last<MsgFightingStartTrade>();
  REQUIRE(start != nullptr);
  CHECK(start->fish_id == 5u);
  // The world answers the strike.
  FishColumnStandIn standin;
  StrikeReplyData reply = standin.make(*t.fish.find(5), 40.0f, run.core.fish().distance0, 30);
  if (p4 >= 0) reply.p4 = static_cast<std::int16_t>(p4);
  e.clear();
  run.core.on_strike_reply(reply, e);
  CHECK(run.core.tension_running());
  return true;
}

void check_encodes(const std::vector<OutMsg>& msgs) {
  for (const auto& m : msgs) {
    auto net = to_net_message(m);
    std::vector<std::uint8_t> frame;
    REQUIRE(fc::net::encode_frame(*net, frame));
    REQUIRE(frame.size() >= 4);
    const std::uint16_t op = static_cast<std::uint16_t>(frame[0] | (frame[1] << 8));
    CHECK(op == net->get_opcode());
  }
}

}  // namespace

TEST_CASE("unit.fishing_fsm_walk_catch", "[unit][fishing]") {
  for (int scheme : {0, 1}) {
    Tables t;
    FishingRun run(make_config(t, scheme), 11);
    REQUIRE(walk_to_fight(run, t));
    // Fight with the scripted reeler until the finish request.
    fc::test::Reeler reeler;
    reeler.scheme = scheme;
    for (int i = 0; i < 120 * 60 && run.count<MsgFightingFinishReq>() == 0; ++i) {
      if (run.core.state() != kFight) {
        run.step();
        continue;
      }
      run.step([&](FrameInput& in) { reeler.apply(run, in); });
    }
    const auto* fin = run.last<MsgFightingFinishReq>();
    INFO("scheme " << scheme << " t=" << run.t);
    REQUIRE(fin != nullptr);
    CHECK(fin->result == 1);
    CHECK(fin->fish_or_monster_id == 5u);
    CHECK(fin->ftol_u32 >= 3990u);  // the reel gains add up to the 4000 fight distance
    CHECK(run.core.fight_over());
    CHECK(run.core.state() == kFight);  // waiting for FightingFinishReply
    Events e;
    CatchRecord rec;
    rec.fish_id = 5;
    rec.length_cm = 40.0f;
    run.core.on_fighting_finish_reply(1, rec, e);
    run.frames(2);
    CHECK(run.core.state() == kLift);
    CHECK(run.core.anim() == 0x20);  // size 40 -> size group 2 -> lift animation 0x20
    run.frames(90);
    run.step([](FrameInput& in) { in.lbutton_up = true; });  // back to the seat
    run.frames(1);
    CHECK(run.core.state() == kSeated);
    const std::vector<std::string> expected = {"FishingReadyReq",     "ThrowCorkReq",
                                               "FightingMotionTrade", "StrikeFishTrade",
                                               "FightingStartTrade",  "FightingFinishReq",
                                               "FishingReadyReq"};
    CHECK(run.log == expected);
    const auto* motion = std::get_if<MsgFightingMotionTrade>(&run.sent[2]);
    REQUIRE(motion != nullptr);
    CHECK(motion->motion == 9);  // cast style 2 -> animation 9
    check_encodes(run.sent);
  }
}

TEST_CASE("unit.fishing_fsm_walk_lose", "[unit][fishing]") {
  Tables t;
  FishingRun run(make_config(t, 0), 5);
  REQUIRE(walk_to_fight(run, t));
  // No input: the fish pulls the arrow into the danger zone until the line HP is gone.
  for (int i = 0; i < 300 * 60 && run.count<MsgFightingFinishReq>() == 0; ++i) run.step();
  const auto* fin = run.last<MsgFightingFinishReq>();
  REQUIRE(fin != nullptr);
  CHECK(fin->result == 0);
  CHECK(run.core.player().hp == 0);
  run.frames(2);
  CHECK(run.core.state() == kSeated);  // S2 (stays seated)
  for (int i = 0; i < 120 && run.core.anim() != tables::anim::kReady; ++i) run.step();
  Events e;
  run.core.on_fighting_finish_reply(0, CatchRecord{}, e);  // status 0: escaped, stay seated
  run.frames(2);
  CHECK(run.core.state() == kSeated);
  const std::vector<std::string> expected = {
      "FishingReadyReq",    "ThrowCorkReq",      "FightingMotionTrade", "StrikeFishTrade",
      "FightingStartTrade", "FightingFinishReq", "FishingReadyReq",     "FightingMotionTrade"};
  CHECK(run.log == expected);
  const auto* last_motion = run.last<MsgFightingMotionTrade>();
  REQUIRE(last_motion != nullptr);
  CHECK(last_motion->motion == 6);  // lost animation 0x1A -> sit 6
  check_encodes(run.sent);
}

// FIX5 (A-FIX5-01): the line HP (fight table slot 4 = StrikeFishReply p4) IS the player's HP. With
// p4 below the maximum (the world sends the character's HP), every 0.1 s in the danger zone takes
// one point off both, so the HUD's HP bar (hp / hp_max) and the fight panel's user gauge
// (line HP * 100 / max) drop from the first danger tick; at 0 the line snaps (result 0)
// and the HP stays 0. Before FIX5 the world sent p4 = 1000 > max 100 and the client's clamped write
// kept the bar full for 90 s of danger.
TEST_CASE("unit.fight_line_hp_is_player_hp", "[unit][fishing]") {
  Tables t;
  FishingRun run(make_config(t, 0), 5);
  run.core.player().hp = 120;
  run.core.player().max_hp = 300;
  REQUIRE(walk_to_fight(run, t, 120));
  const auto& a = run.core.tension().arrow;
  int ticks = 0, last = 120, min_gauge = 100;
  bool below = false;
  for (int i = 0; i < 300 * 60 && run.count<MsgFightingFinishReq>() == 0; ++i) {
    run.step();
    if (run.count<MsgFightingFinishReq>() != 0) break;
    const int line = run.core.tension().table.real(a.round_, 4);
    const int hp = run.core.player().hp;
    CHECK(hp == line);  // the player's HP follows the line HP every frame
    if (a.active_ != 0) {  // the arrow runs from S6 begin (after the hook clip S5)
      CHECK(static_cast<int>(a.hp_) == line);
      CHECK(a.max_hp_ == 300.0f);
    }
    if (line < last) {
      CHECK(line == last - 1);  // one point per 0.1 s tick
      ++ticks;
      last = line;
    }
    if (hp < 120) below = true;
    if (a.active_ != 0) min_gauge = std::min(min_gauge, static_cast<int>(a.hp_ * 100.0f / a.max_hp_));
  }
  CHECK(below);
  CHECK(ticks == 119);  // 120 -> 1 by ticks, the 120th tick snaps the line
  CHECK(min_gauge <= 1);
  const auto* fin = run.last<MsgFightingFinishReq>();
  REQUIRE(fin != nullptr);
  CHECK(fin->result == 0);  // the line snapped: lost
  CHECK(fin->s4 == 0);      // the HP the world keeps (A-FIX5-01)
  CHECK(run.core.player().hp == 0);
  run.frames(30);
  CHECK(run.core.player().hp == 0);  // no regeneration inside the core: MainGameProc does it
}

// FIX5: the fight panel's line-HP gauge (ftol(line HP * 100 / max HP)) is only drawn up to
// 100 %. On a drain tick the arrow shows slot 4 - 1 before the clamped write to the
// player's HP; with the old p4 = hp_floor 1000 > max 100 that frame showed 999 % (the bar
// vanished, FIX6's `gee_full` shot) and the next frame 100 % again. With p4 = the HP, never above
// the maximum, the gauge stays within 0..100 % on every frame, from a full character too.
TEST_CASE("unit.fight_line_hp_gauge_in_range", "[unit][fishing]") {
  for (const int p4 : {300, 1000}) {
    Tables t;
    FishingRun run(make_config(t, 0), 5);
    const int max_hp = p4 == 1000 ? 100 : 300;  // 1000 vs 100: the pre-FIX5 world (A-FIX4-01)
    run.core.player().hp = max_hp;
    run.core.player().max_hp = max_hp;
    REQUIRE(walk_to_fight(run, t, p4));
    const auto& a = run.core.tension().arrow;
    int over = 0, frames = 0, ticks = 0;
    for (int i = 0; i < 60 * 60 && run.count<MsgFightingFinishReq>() == 0; ++i) {
      run.step();
      if (a.active_ == 0) continue;
      ++frames;
      const int gauge = static_cast<int>(a.hp_ * 100.0f / a.max_hp_);
      if (gauge > 100) ++over;
      if (run.core.tension().table.real(a.round_, 4) < p4) ticks = p4 - run.core.tension().table.real(a.round_, 4);
    }
    INFO("p4 " << p4 << " max " << max_hp << ": " << frames << " frames, " << ticks << " drain ticks, gauge > 100 % on "
               << over);
    REQUIRE(ticks > 10);
    if (p4 <= max_hp) {
      CHECK(over == 0);
    } else {
      CHECK(over > 0);  // the pre-FIX5 flicker, reproduced
    }
  }
}

TEST_CASE("unit.fishing_fsm_reel_in_and_stand", "[unit][fishing]") {
  Tables t;
  FishingRun run(make_config(t, 0), 3);
  Events e;
  run.core.enter_seated(e);
  for (int i = 0; i < 120 && run.core.anim() != tables::anim::kReady; ++i) run.step();
  run.step([](FrameInput& in) { in.lbutton_up = true; });
  run.core.on_throw_cork_reply(1, 23.0f, false, e);  // night, level 1, no chemilight -> tip 8
  CHECK(e.has(Ev::kTip, 8));
  for (int i = 0; i < 600 && run.core.anim() != tables::anim::kCorkFloat; ++i) run.step();
  REQUIRE(run.core.anim() == tables::anim::kCorkFloat);
  // A click while the cork floats reels: animation 0x11 and back to S2.
  run.step([](FrameInput& in) { in.lbutton_up = true; });
  CHECK(run.core.anim() == tables::anim::kReelIn);
  run.frames(1);
  CHECK(run.core.state() == kSeated);
  // A bite during the reel-in animation is ignored.
  e.clear();
  run.core.on_bite(77, 0, 1, 10.0f, e);
  run.frames(1);
  CHECK(run.core.state() == kSeated);
  // FightingFinishReply status 2: stand up through S7 (0x1C, 0x1D) to S0.
  run.core.on_fighting_finish_reply(2, CatchRecord{}, e);
  run.frames(1);
  CHECK(run.core.state() == kRise);
  for (int i = 0; i < 240 && run.core.state() != kStand; ++i) run.step();
  CHECK(run.core.state() == kStand);
  CHECK(run.log == std::vector<std::string>{"FishingReadyReq", "ThrowCorkReq", "FightingMotionTrade",
                                            "FightingMotionTrade", "FishingReadyReq"});
}

TEST_CASE("unit.fishing_fsm_activities", "[unit][fishing]") {
  Tables t;
  FishingRun run(make_config(t, 0), 9);
  // S10 bait collecting: 0x29, four 0x2A loops, 0x2B + CollectBaitFinishReq,
  // then the result clip and idle.
  run.core.start_activity(kCollectBait, 1234, 1);
  for (int i = 0; i < 60 * 20 && run.core.anim() != 0x2B; ++i) run.step();
  CHECK(run.core.anim() == 0x2B);
  const auto* bait = run.last<MsgCollectBaitFinishReq>();
  REQUIRE(bait != nullptr);
  CHECK(bait->f0 == 1234);
  CHECK(run.count<MsgCollectBaitFinishReq>() == 1);
  for (int i = 0; i < 120 && run.core.anim() != 0x2D; ++i) run.step();
  CHECK(run.core.anim() == 0x2D);
  for (int i = 0; i < 120 && run.core.anim() != tables::anim::kIdle; ++i) run.step();
  CHECK_FALSE(run.core.busy());
  // S12 emote 0x0C -> clip 0x31, then S0.
  run.core.start_activity(kEmote, 0xC);
  run.frames(1);
  CHECK(run.core.state() == kEmote);
  CHECK(run.core.anim() == 0x31);
  for (int i = 0; i < 120 && run.core.state() != kStand; ++i) run.step();
  CHECK(run.core.state() == kStand);
  // S9: clip 0x3A loops (the original never leaves by itself).
  run.core.start_activity(kState9, 0);
  run.frames(100);
  CHECK(run.core.state() == kState9);
}
