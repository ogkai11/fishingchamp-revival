// FIX4 (A-FIX4-02): the fish-turn chance of the tension arrow
//   (*(int *)(slot + 4) << 2) / 200; // slot = the fight-table row, +4 = slot[1] STORED
//   if (rand() % 100 <) fish turn;
// The stored value is p1 * 100 >> 2, so the chance is p1 / 2 %. Slots 0, 2, 3, 4 are
// de-obfuscated first ((stored << 2) / 100); slot 1 is not. The port read the de-obfuscated p1,
// which made the chance p1 / 50 = 0 % for every species.
#include <catch2/catch_test_macros.hpp>

#include "engine/core/msvc_rand.h"
#include "fl_objects/fishing/orig_math.h"
#include "fl_objects/tension/tension_arrow.h"
#include "fishing_harness.h"

using namespace fc;

namespace {

// The original formula, on the value the handler stores.
int orig_chance(std::uint16_t p1) { return (fishing::orig::obfuscate(p1) << 2) / 200; }

// Hits the fish `hits` times (one reel turn on the matching side per frame, 0.1 s apart) and
// counts the fish turns (turn_event).
int count_turns(std::uint16_t p1, int hits, std::uint32_t seed) {
  tension::TensionArrow a;
  a.init(test::fighting_data_reference());
  tension::FightTable table;
  table.build(4, p1, 10, 50, 30000);
  tension::FishFightColumns fish{30.0f, 1.0f, 2.0f, 1};
  MsvcRand rng(seed);
  a.enable(true, fish, &table, rng);
  fishing::FishOnHook hooked;
  hooked.set_distance(1.0e9f);
  a.setup_fish(20.0f, 4, 30.0f, hooked);
  int hp = 100;
  int ta = 0, tb = 0, turns = 0;
  tension::ArrowContext ctx;
  ctx.turn_a = &ta;
  ctx.turn_b = &tb;
  ctx.fish = &hooked;
  ctx.player_hp = &hp;
  ctx.player_max_hp = 100;
  ctx.rng = &rng;
  for (int i = 0; i < hits; ++i) {
    // A reel turn in the direction that hits the current side (0x0043B3xx).
    if (a.side_ != 0) ta = 1;
    else tb = 1;
    ctx.turn_event = false;
    a.animate(0.1f, ctx);
    turns += ctx.turn_event ? 1 : 0;
  }
  return turns;
}

}  // namespace

TEST_CASE("unit.fight_turn_chance_orig_formula", "[unit][fishing]") {
  // p1 values W4 sends (2 * (turn_chance_base + per_510a * f510a), f510a 1..3) -> p1/2 %.
  CHECK(orig_chance(12) == 6);
  CHECK(orig_chance(16) == 8);
  CHECK(orig_chance(20) == 10);
  CHECK(orig_chance(200) == 100);
  // The de-obfuscated read the port used gave 0 for these.
  CHECK((fishing::orig::deobfuscate(fishing::orig::obfuscate(20)) << 2) / 200 == 0);
}

TEST_CASE("unit.fight_turn_chance_arrow", "[unit][fishing]") {
  constexpr int kHits = 6000;
  for (std::uint16_t p1 : {std::uint16_t{0}, std::uint16_t{12}, std::uint16_t{20}, std::uint16_t{100}}) {
    const int turns = count_turns(p1, kHits, 7u + p1);
    const double rate = static_cast<double>(turns) / kHits * 100.0;
    INFO("p1 " << p1 << ": " << turns << " fish turns in " << kHits << " hits = " << rate << " %, expected "
               << orig_chance(p1) << " %");
    CHECK(rate >= orig_chance(p1) - 1.5);
    CHECK(rate <= orig_chance(p1) + 1.5);
  }
}
