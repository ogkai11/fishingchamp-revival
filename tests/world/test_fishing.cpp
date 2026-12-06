// W4 rules without the install (ctest -L world): progression curve, the proven exp formula,
// the fight table encoding, the night window, pool weights, rules parsing, and the fishing
// service on a synthetic species table.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>

#include <nlohmann/json.hpp>

#include "fishing_test_support.h"
#include "fl_network/handlers/fishing_handlers.h"
#include "world/fishing.h"
#include "world/fishing_rules.h"
#include "world/inventory.h"
#include "world/progression.h"
#include "world/rules.h"

namespace msg = fc::net::msg;
using namespace fc::world;

namespace {

SpeciesTable two_fish() {
  SpeciesTable t;
  t.rows.resize(3);
  SpeciesInfo& a = t.rows[0];  // like Snakehead
  a.id = 0;
  a.name = "Snakehead";
  a.catalog_no = 1;
  a.f5105 = 1.0f;
  a.f5106 = 210.0f;
  a.f5107 = 4.0f;
  a.f5108 = 80.0f;
  a.f510a = 1.0f;
  a.f510b = 3.0f;
  a.max_cm = 102.0f;
  SpeciesInfo& b = t.rows[1];  // like Tench, nocturnal here
  b = a;
  b.id = 1;
  b.name = "Tench";
  b.catalog_no = 2;
  b.f5105 = 3.0f;
  b.f5106 = 90.0f;
  b.f5107 = 3.0f;
  b.f5108 = 60.0f;
  b.max_cm = 13.0f;
  SpeciesInfo& boss = t.rows[2];
  boss = a;
  boss.id = 2;
  boss.category = 1;
  return t;
}

WorldRules rules_with(const char* fishing_json) {
  WorldRules r = default_rules();
  std::string err;
  REQUIRE(parse_fishing_rules(nlohmann::json::parse(fishing_json), r.fishing, err));
  return r;
}

}  // namespace

TEST_CASE("world.progression_curve", "[world]") {
  const ProgressionRules& p = default_rules().progression;
  CHECK(exp_to_next(p, 1) == 100);   // 100 * 1^1.5
  CHECK(exp_to_next(p, 2) == 282);   // trunc(282.84)
  CHECK(exp_to_next(p, 4) == 800);
  CHECK(exp_at_level_start(p, 3) == 382);
  CHECK(level_for_exp(p, 0) == 1);
  CHECK(level_for_exp(p, 99) == 1);
  CHECK(level_for_exp(p, 100) == 2);
  CHECK(level_for_exp(p, 381) == 2);
  CHECK(level_for_exp(p, 382) == 3);
  CHECK(level_progress(p, 50) == 0.5f);
  const ExpGain g = add_exp(p, 90, 1, 300);  // 390: past level 3's start (382)
  CHECK(g.new_level == 3);
  CHECK(g.levels_reached == std::vector<int>{2, 3});
  CHECK(g.new_exp == 390);
  const ExpGain stay = add_exp(p, 0, 5, 10);  // a given level is never lowered
  CHECK(stay.new_level == 5);
  CHECK(stay.levels_reached.empty());
  CHECK(level_for_exp(p, 0xFFFFFFFFull) <= p.max_level);
}

TEST_CASE("world.catch_exp_formula", "[world]") {
  // ftol(((len * 0.1f) * f5107) * f5105) [+ ftol(n * 0.2f)].
  CHECK(fish_catch_exp(1.0f, 4.0f, 60.0f, false) == 24);
  CHECK(fish_catch_exp(1.0f, 4.0f, 60.0f, true) == 28);   // 24 + ftol(4.8)
  CHECK(fish_catch_exp(2.0f, 3.0f, 12.34f, false) == 7);  // 7.404
  CHECK(fish_catch_exp(1.0f, 1.0f, 0.01f, false) == 0);
  // the world's formula and the client handler's independent port agree everywhere
  for (int i = 1; i < 200000; i += 7) {
    const float len = static_cast<float>(i) / 100.0f;
    for (float f5105 : {1.0f, 2.0f, 3.0f}) {
      for (float f5107 : {1.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f}) {
        REQUIRE(static_cast<int>(fish_catch_exp(f5105, f5107, len, false)) ==
                fc::net::catch_line_exp(len, f5105, f5107, false));
        REQUIRE(static_cast<int>(fish_catch_exp(f5105, f5107, len, true)) ==
                fc::net::catch_line_exp(len, f5105, f5107, true));
      }
    }
  }
  CHECK(fc::net::catch_line("Snakehead", 60.0f, " is added to net.", 24, "experience points") ==
        "Snakehead 60.00cm is added to net. You earned 24 experience points");
}

TEST_CASE("world.fight_table_encoding", "[world]") {
  FightParams p;
  p.p0 = 65535;
  p.p1 = 12;
  p.p2 = 700;
  p.p3 = 80;
  p.p4 = -3;
  const auto row = fight_table_row(p);  // v * 100 >> 2
  CHECK(row[0] == 65535 * 25);
  CHECK(row[1] == 300);
  CHECK(row[4] == -75);
  CHECK(fight_table_value(row[0]) == 65535);
  CHECK(fight_table_value(row[2]) == 700);
  CHECK(fight_table_value(row[4]) == -3);
  // the formula's p values for a Snakehead-like fish
  const SpeciesTable t = two_fish();
  const FightParams f = fight_params(default_rules().fishing, t.rows[0], 60.0f, 20, 100);
  // A-FIX4-01: expected gain per hit E = 210 * 102 * 60 / (400 * 80) = 40.16; p0 = floor(E / 1.3) = 30,
  // the rest in the bonus: (E - 30) / 6 % = 169.4 = p2 * p3 / 100 -> p2 = 212.
  CHECK(f.p0 == 30);
  CHECK(f.p1 == 12);   // (4 + 2 * f510a) % chance -> p1 = 2 * 6 (the client: p1 / 2 %, A-FIX4-02)
  CHECK(f.p3 == 80);   // 50 + 10 * f510b
  CHECK(f.p2 == 212);
  CHECK(f.p4 == 100);  // the character's HP, no floor (A-FIX5-01)
  CHECK(f.distance == 60.0f * 210.0f);
  CHECK(client_distance(t.rows[0], 60.0f, 10) == 60.0f * 210.0f * 0.15f);  // level < 11
  CHECK(fight_params(default_rules().fishing, t.rows[0], 60.0f, 20, 0).p4 == 0);  // an empty HP snaps at once
  CHECK(fight_params(default_rules().fishing, t.rows[0], 60.0f, 20, 37).p4 == 37);
  CHECK(fight_params(default_rules().fishing, t.rows[0], 60.0f, 20, 1650).p4 == 1650);
}

// FIX4 (A-FIX4-01): p0 compensates the client's x0.15 fight distance below level 11
// so the expected number of reel hits to land a fish is the same at levels 1, 10, 11 and 30:
// turns_per_factor * f5108 / difficulty_ref for the largest fish.
TEST_CASE("world.fight_params_levels", "[world]") {
  const FishingRules& r = default_rules().fishing;
  CHECK(r.fight.turns_per_factor == 400.0);
  CHECK(default_rules().start.hp_max == 300);  // FIX5 (A-FIX5-02): the line HP pool
  CHECK(default_rules().start.hp == default_rules().start.hp_max);
  const SpeciesTable t = two_fish();
  const SpeciesInfo& snakehead = t.rows[0];
  // The client's expected gain per hit from the reply.
  auto expected_gain = [](const FightParams& p) {
    return static_cast<double>(p.p0) + (p.p1 / 2) / 100.0 * (p.p2 * (p.p3 * 0.01));
  };
  const double target_hits = 400.0 * 80.0 / 60.0;  // 533.3 for the largest Snakehead
  struct Expect {
    int level;
    std::uint16_t p0, p2;
  };
  for (const Expect e : {Expect{1, 4, 42}, Expect{10, 4, 42}, Expect{11, 30, 212}, Expect{30, 30, 212}}) {
    const FightParams p = fight_params(r, snakehead, snakehead.max_cm, e.level, 100);
    INFO("level " << e.level << ": p0 " << p.p0 << " p2 " << p.p2 << " distance " << p.distance);
    CHECK(p.p0 == e.p0);
    CHECK(p.p2 == e.p2);
    CHECK(p.p1 == 12);
    CHECK(p.p3 == 80);
    CHECK(p.p4 == 100);  // the HP (A-FIX5-01)
    CHECK(p.distance == client_distance(snakehead, snakehead.max_cm, e.level));
    const double hits = p.distance / expected_gain(p);
    CHECK(hits > target_hits * 0.99);
    CHECK(hits < target_hits * 1.01);
    // A smaller fish of the same species: fewer hits in proportion to its length.
    const FightParams half = fight_params(r, snakehead, snakehead.max_cm * 0.5f, e.level, 100);
    CHECK(half.p0 == p.p0);
    CHECK(half.p2 == p.p2);
    CHECK(half.distance / expected_gain(half) == Catch::Approx(hits * 0.5).epsilon(0.001));
  }
  // Below one distance unit per hit the integer p0 stays 1 and there is no bonus: a level-1 Tench
  // (13 cm, distance 175.5) takes at most 176 hits instead of 400 (sim exemption, A-FIX4-01).
  const SpeciesInfo& tench = t.rows[1];
  const FightParams small = fight_params(r, tench, tench.max_cm, 1, 100);
  CHECK(small.p0 == 1);
  CHECK(small.p2 == 0);
  const FightParams big = fight_params(r, tench, tench.max_cm, 30, 100);
  CHECK(big.p0 == 2);  // E = 1170 * 60 / (400 * 60) = 2.925 -> floor(2.925 / 1.3) = 2
  CHECK(big.distance / expected_gain(big) == Catch::Approx(400.0).epsilon(0.01));
}

TEST_CASE("world.fishing_night_and_weights", "[world]") {
  const FishingRules& r = default_rules().fishing;
  CHECK(is_night(r, 21.5f));
  CHECK(is_night(r, 23.9f));
  CHECK(is_night(r, 0.0f));
  CHECK(is_night(r, 5.24f));
  CHECK_FALSE(is_night(r, 5.25f));
  CHECK_FALSE(is_night(r, 12.0f));
  CHECK_FALSE(is_night(r, 21.49f));
  const WorldRules w = rules_with(R"({
    "pools": [{"map": 0, "fish": [[0, 10], {"id": 1, "w": 10, "night": 3.0, "min_level": 2}, [2, 50]]}],
    "bait_rules": [{"baits": ["0A0005"], "fish": [0], "x": 4.0}]})");
  const SpeciesTable t = two_fish();
  CHECK(validate_pools(w.fishing, t).size() == 1);  // fish 2 is a boss
  auto day1 = pool_weights(w.fishing, t, 0, 1, 0, 12.0f);
  REQUIRE(day1.size() == 1);  // fish 1 needs level 2, the boss never bites
  CHECK(day1[0].first == 0);
  auto night2 = pool_weights(w.fishing, t, 0, 2, 0x0A0005, 23.0f);
  REQUIRE(night2.size() == 2);
  CHECK(night2[0].second == 40.0);  // bait x4
  CHECK(night2[1].second == 30.0);  // night x3
  WorldRng a(5), b(5);
  for (int i = 0; i < 1000; ++i) {
    const auto x = roll_bite(w.fishing, t, 0, 2, 0, 23.0f, a);
    const auto y = roll_bite(w.fishing, t, 0, 2, 0, 23.0f, b);
    REQUIRE(x.has_value());
    REQUIRE(x->fish_id == y->fish_id);
    REQUIRE(x->length_cm == y->length_cm);
    REQUIRE(x->factor > 0.0f);
    REQUIRE(x->factor <= 1.0f);
    REQUIRE(x->factor >= 0.3f);
  }
}

TEST_CASE("world.fishing_rules_parse", "[world]") {
  const WorldRules& r = default_rules();
  CHECK(r.fishing.enabled);
  CHECK(r.fishing.bite_delay_min_s == 5.0);  // FIX7: the wait after the landing (A-FIX7-01)
  CHECK(r.fishing.bite_delay_max_s == 15.0);
  CHECK_FALSE(r.fishing.catch_gold_value);  // A-W4-03: "none"
  CHECK(r.fishing.seat_min_level(0, 51) == 100);
  CHECK(r.fishing.seat_min_level(1, 51) == 0);
  CHECK(r.fishing.starter_bait_code == 0x0A0003);
  for (int m = 0; m < kFishingMaps; ++m) CHECK_FALSE(r.fishing.pool(m)->empty());
  FishingRules out;
  std::string err;
  CHECK_FALSE(parse_fishing_rules(nlohmann::json::parse(R"({"catch_gold": "lots"})"), out, err));
  CHECK_FALSE(parse_fishing_rules(nlohmann::json::parse(R"({"bite_delay_s": [5, 2]})"), out, err));
  CHECK_FALSE(parse_fishing_rules(nlohmann::json::parse(R"({"pools": [{"map": 11, "fish": []}]})"), out, err));
  CHECK_FALSE(parse_fishing_rules(nlohmann::json::parse(R"({"pools": [{"map": 0, "fish": [[1, 0]]}]})"), out, err));
  CHECK_FALSE(parse_fishing_rules(nlohmann::json::parse(R"({"size": {"min_factor": 0}})"), out, err));
  ProgressionRules pr;
  CHECK_FALSE(parse_progression_rules(nlohmann::json::parse(R"({"max_level": 300})"), pr, err));
}

TEST_CASE("world.fishing_service_synthetic", "[world]") {
  const WorldRules w = rules_with(R"({"pools": [{"map": 0, "fish": [[0, 1], [1, 1]]}], "fallback_seat_count": 4})");
  fc::test::RecordingHost h;
  h.ch.slot = 1;
  h.ch.level = 1;
  h.ch.hp = h.ch.hp_max = 100;
  FishingService f(w, two_fish(), {}, 9, h.host());
  f.enter_zone(0, 77);
  msg::TakeChairReq seat;
  seat.seat_index = 4;  // fallback: seats 0..3
  f.on_take_chair(seat);
  CHECK(h.last<msg::TakeChairReply>()->status == 0);
  seat.seat_index = 3;
  f.on_take_chair(seat);
  CHECK(h.last<msg::TakeChairReply>()->status == 1);
  f.on_fishing_ready();
  msg::ThrowCorkReq cast;
  cast.cast_x = 1;
  cast.cast_z = 1;
  cast.power = 2.4f;
  f.on_throw_cork(cast);
  REQUIRE(h.last<msg::ThrowCorkReply>()->status == 1);
  f.tick(30.0f);  // the bite (flight <= 6 s + wait <= 15 s), then the window: one more long tick expires it
  REQUIRE(h.last<msg::BiteFishNotify>() != nullptr);
  CHECK(f.phase() == FishingService::Phase::kBite);
  f.tick(25.0f);
  CHECK(f.phase() == FishingService::Phase::kIdle);
  const std::size_t n = h.sent.size();
  msg::StrikeFishTrade st;
  st.object_id = 77;
  st.strike_flag = 1;
  f.on_strike(st);  // too late: ignored
  CHECK(h.sent.size() == n);
  CHECK(f.starter_gear().consumed() == 1);  // one bait per accepted cast (A-W4-10)
  // a strike for another object is ignored too
  f.on_throw_cork(cast);
  f.tick(21.5f);
  st.object_id = 78;
  f.on_strike(st);
  CHECK(f.phase() == FishingService::Phase::kBite);
  st.object_id = 77;
  f.on_strike(st);
  CHECK(f.phase() == FishingService::Phase::kFight);
  CHECK(f.starter_gear().consumed() == 2);
  msg::FightingFinishReq fin;
  fin.result = 1;
  fin.fish_or_monster_id = 99;  // not the hooked fish: treated as lost
  f.on_fighting_finish(fin);
  CHECK(h.last<msg::FightingFinishReply>()->status == 0);  // escaped, stay seated (A-G4B-01)
  CHECK(h.ch.fishing.fights_lost == 1);
  CHECK(h.ch.exp == 0);
  // "value" switch: a catch also credits the value as gold
  WorldRules wv = w;
  wv.fishing.catch_gold_value = true;
  FishingService g(wv, two_fish(), {}, 9, h.host());
  g.enter_zone(0, 77);
  g.on_take_chair(seat);
  g.on_fishing_ready();
  g.on_throw_cork(cast);
  g.tick(21.5f);
  g.on_strike(st);
  fin.fish_or_monster_id = g.pending_bite()->fish_id;
  const std::int32_t gold0 = h.ch.gold;
  g.on_fighting_finish(fin);
  const auto* fr = h.last<msg::FightingFinishReply>();
  REQUIRE(fr->status == 1);
  CHECK(fr->at_18 == 0);  // L11: map of the catch (A-L11-01)
  const std::uint32_t paid = catch_value(wv.fishing, *two_fish().find(fin.fish_or_monster_id), fr->at_10);
  CHECK(paid > 0);
  CHECK(h.ch.gold == gold0 + static_cast<std::int32_t>(paid));
  CHECK(h.last<msg::UpdateGoldNotify>()->gold == h.ch.gold);
}

// FIX7: the bite comes after the cork has landed (the cast clip's flight)
// and a wait inside bite_delay_s that a matching bait and a common species shorten (A-FIX7-01).
TEST_CASE("world.fishing_bite_after_landing", "[world]") {
  // The cast clips' landing times: C01 PC001/PC002 6 s, PC003 1.5 s; C02 4.8 s; C03 2.67 s;
  // C04 5 s; motion 0 (not known yet) = the body's longest of PC001/PC002.
  CHECK(cast_flight_s(1, 8) == Catch::Approx(6.0));
  CHECK(cast_flight_s(1, 9) == Catch::Approx(6.0));
  CHECK(cast_flight_s(1, 10) == Catch::Approx(1.5));
  CHECK(cast_flight_s(3, 11) == Catch::Approx(2.0));  // PC004 (boss cast) 10 -> 70
  CHECK(cast_flight_s(2, 8) == Catch::Approx(4.8));
  CHECK(cast_flight_s(2, 9) == Catch::Approx(4.8));  // A-FIX7-02: table frame 200 < clip start 620
  CHECK(cast_flight_s(3, 9) == Catch::Approx(80.0 / 30));
  CHECK(cast_flight_s(4, 0) == Catch::Approx(5.0));
  CHECK(cast_flight_s(0, 0) == Catch::Approx(6.0));  // unknown body: C01

  // The wait formula stays inside the range and orders the cases.
  FishingRules r;
  r.bite_delay_min_s = 5.0;
  r.bite_delay_max_s = 15.0;
  CHECK(bite_wait_s(r, 0.0, true, 1.0) == Catch::Approx(5.0));
  CHECK(bite_wait_s(r, 1.0, false, 0.0) == Catch::Approx(15.0));
  CHECK(bite_wait_s(r, 0.5, true, 0.5) < bite_wait_s(r, 0.5, false, 0.5));
  CHECK(bite_wait_s(r, 0.5, true, 0.9) < bite_wait_s(r, 0.5, true, 0.1));
  for (double u = 0; u <= 1.0; u += 0.125) {
    for (double share = 0; share <= 1.0; share += 0.25) {
      for (bool m : {false, true}) {
        CHECK(bite_wait_s(r, u, m, share) >= 5.0);
        CHECK(bite_wait_s(r, u, m, share) <= 15.0);
      }
    }
  }
  r.bite_delay_min_s = r.bite_delay_max_s = 12.0;  // pinned (the G4a test rules): exactly 12 s
  CHECK(bite_wait_s(r, 0.0, false, 0.0) == Catch::Approx(12.0));

  // The service: no BiteFishNotify before the landing + the minimum; the cast motion fixes the flight.
  const WorldRules w = rules_with(R"({"pools": [{"map": 0, "fish": [[0, 1], [1, 1]]}], "fallback_seat_count": 4})");
  for (int motion : {0, 8, 10}) {
    INFO("motion " << motion);
    fc::test::RecordingHost h;
    h.ch.slot = 1;
    h.ch.level = 1;
    h.ch.hp = h.ch.hp_max = 100;
    FishingService f(w, two_fish(), {}, 5 + motion, h.host());
    f.enter_zone(0, 77);
    msg::TakeChairReq seat;
    seat.seat_index = 0;
    f.on_take_chair(seat);
    f.on_fishing_ready();
    f.on_motion(9);  // no cast running: ignored
    msg::ThrowCorkReq cast;
    cast.cast_x = 1;
    cast.cast_z = 1;
    cast.power = 2.4f;
    f.on_throw_cork(cast);
    REQUIRE(h.last<msg::ThrowCorkReply>()->status == 1);
    CHECK(f.pending_flight_s() == Catch::Approx(6.0));  // C01, the motion not seen yet
    f.tick(0.2f);
    if (motion != 0) f.on_motion(motion);
    f.on_motion(9);  // only the first cast motion counts
    const double flight = motion == 10 ? 1.5 : 6.0;
    CHECK(f.pending_flight_s() == Catch::Approx(flight));
    const double wait = f.pending_wait_s();
    CHECK(wait >= w.fishing.bite_delay_min_s);
    CHECK(wait <= w.fishing.bite_delay_max_s);
    const std::size_t n = h.sent.size();
    f.tick(static_cast<float>(flight - 0.2));  // the cork lands
    CHECK(f.phase() == FishingService::Phase::kWaiting);
    f.tick(static_cast<float>(w.fishing.bite_delay_min_s) - 0.05f);
    CHECK(h.sent.size() == n);  // no BiteFishNotify before the minimum wait
    CHECK(h.last<msg::BiteFishNotify>() == nullptr);
    f.tick(static_cast<float>(wait - w.fishing.bite_delay_min_s) + 0.1f);
    REQUIRE(h.last<msg::BiteFishNotify>() != nullptr);
    CHECK(f.phase() == FishingService::Phase::kBite);
    CHECK(f.since_cast_s() == Catch::Approx(flight + wait).margin(0.11));
  }
}
