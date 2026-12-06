// FIX6 (user issue 5): the gee flow of the fight. The combo spark fills the user gee
// the '1' key spends it by tier on a critical hit
// (focus power * (3 tier + 2) off the fish distance), and the fish gee at
// 100 starts the fish skill flee / recover / resist, lists run by
// The digit effects' atlas cells.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>

#include "fl_2dui/fight/sprite_effects.h"
#include "fl_2dui/fight/tension_view.h"
#include "fl_objects/fishing/fishing_tables.h"
#include "fl_objects/tension/tension_system.h"

using Catch::Matchers::WithinAbs;
using fc::fishing::Ev;
using fc::fishing::Events;
using fc::fishing::FishOnHook;
using fc::tension::SkillContext;
using fc::tension::TensionSystem;
namespace X = fc::tension::skill_fx;

namespace {

struct Rig {
  TensionSystem sys;
  FishOnHook fish;
  int turn_a = 1, turn_b = 1;
  Events ev;
  fc::MsvcRand rng;
  SkillContext ctx() {
    SkillContext c;
    c.fish = &fish;
    c.turn_a = &turn_a;
    c.turn_b = &turn_b;
    c.ev = &ev;
    c.rng = &rng;
    return c;
  }
  Rig() {
    fish.set_distance(500.0f);
    sys.face.visible = 1;
    sys.arrow.visible_ = 1;
  }
  bool has(Ev k, int a) const { return ev.has(k, a); }
  float announce_value(int id) const {
    for (const auto& e : ev.events) {
      if (e.kind == Ev::kAnnounce && e.a == id) return e.f;
    }
    return -1.0f;
  }
};

fc::ui::fight::TensionSnapshot running() {
  fc::ui::fight::TensionSnapshot s;
  s.running = s.enabled = s.visible = true;
  s.combo_enabled = s.combo_visible = s.arrow_active = s.arrow_visible = true;
  s.arrow_x = 497;
  s.arrow_y = 484;
  return s;
}

}  // namespace

TEST_CASE("unit.fix6_combo_spark_fills_user_gee", "[unit]") {
  // A COOL / GOOD of FlCFightingCombo: the
  // next Generate launches a spark worth 2 (count 1..5), 3 (6..10), 4 (11..15), 5 (16+) gee that
  // reaches FlCFightingContol after 1 s.
  fc::ui::fight::TensionView v;
  float gee = 0;
  int arrivals = 0;
  for (int count = 1; count <= 16; ++count) {
    v.combo(count);
    for (int i = 0; i < 62; ++i) {
      auto s = running();
      s.user_gee = gee;
      v.generate(s);
      const auto out = v.animate(1.0f / 60.0f, 0.0);
      for (float g : out.gee_arrivals) {
        gee = std::min(100.0f, gee + g);  // (capped at 100)
        ++arrivals;
      }
    }
  }
  CHECK(arrivals == 16);
  CHECK(gee == 5 * 2.0f + 5 * 3.0f + 5 * 4.0f + 5.0f);  // 50: tier 1 of the '1' key
}

TEST_CASE("unit.fix6_critical_hit", "[unit]") {
  Rig r;
  auto c = r.ctx();
  // Tier 0 (25..50 gee): focus power 100 * 2 = 200 off the distance, score / total gain + 200.
  const int dmg = r.sys.skills.critical(r.sys, 0, 100, c);
  CHECK(dmg == 200);
  CHECK(r.fish.distance == 300.0f);
  CHECK(r.sys.arrow.score_ == 200.0f);
  CHECK(r.sys.arrow.total_gain_ == 200.0f);
  CHECK(r.sys.arrow.last_gain_ == 0.0f);
  CHECK(r.has(Ev::kAnnounceStop, 0));
  CHECK(r.announce_value(X::kDigit100) == 200.0f);  // the digits read arrow damage
  CHECK(r.has(Ev::kAnnounce, X::kDigit010));
  CHECK(r.has(Ev::kAnnounce, X::kDigit001));
  CHECK_FALSE(r.has(Ev::kAnnounce, X::kDigit1000));
  CHECK(r.sys.face.mood == 7);  // the hurt face, TB_FISH_014/015
  CHECK(r.sys.face.locked == 0);
  CHECK(r.sys.face.visible == 1);
  REQUIRE(r.sys.skills.criticals().size() == 1);
  // 1 s later the record ends and FlCFightingContol goes back to 0.
  r.ev.clear();
  r.sys.skills.animate(r.sys, 0.5f, c);
  CHECK_FALSE(r.has(Ev::kUi, X::kUiCriticalFlag));
  r.sys.skills.animate(r.sys, 0.5f, c);
  CHECK(r.sys.skills.criticals().empty());
  CHECK(r.has(Ev::kUi, X::kUiCriticalFlag));

  // Tier 3 (100 gee): focus power * 11, the user skill effect 0x21 and the face hidden; 1000+
  // damage uses the four-digit rows 0x24..0x27.
  Rig r3;
  r3.fish.set_distance(5000.0f);
  auto c3 = r3.ctx();
  CHECK(r3.sys.skills.critical(r3.sys, 3, 100, c3) == 1100);
  CHECK(r3.fish.distance == 3900.0f);
  CHECK(r3.has(Ev::kAnnounce, X::kUserSkill));
  CHECK(r3.sys.face.visible == 0);
  CHECK(r3.has(Ev::kAnnounce, X::kDigit1000));
  CHECK(r3.has(Ev::kAnnounce, X::kDigit0001));
  CHECK_FALSE(r3.has(Ev::kAnnounce, X::kDigit100));
  // The tiers 1 / 2: * 5 / * 8.
  Rig r1;
  auto c1 = r1.ctx();
  CHECK(r1.sys.skills.critical(r1.sys, 1, 10, c1) == 50);
  CHECK(r1.sys.skills.critical(r1.sys, 2, 10, c1) == 80);
  CHECK(r1.fish.distance == 500.0f - 130.0f);
}

TEST_CASE("unit.fix6_fish_skills", "[unit]") {
  // Type 0 flee: the arrow and the face hidden for 5..10 s; 0.4 s before the end the OPEN effect
  // and sound 0xC once; at the end both shown, sound 0xB stopped, FlCFightingContol.
  {
    Rig r;
    auto c = r.ctx();
    CHECK(r.sys.skills.fish_skill(r.sys, 0, 0, false, c) == 0);  // a = 0 -> type = b
    const float dur = r.sys.skills.skills().at(0).duration;
    CHECK(dur >= 5.0f);
    CHECK(dur <= 10.0f);
    CHECK(r.sys.arrow.visible_ == 0);
    CHECK(r.sys.face.visible == 0);
    CHECK(r.sys.face.mood == 4);
    CHECK(r.has(Ev::kAnnounce, X::kFleeClosed));
    CHECK(r.has(Ev::kFightSound, X::kSoundFlee));
    r.ev.clear();
    r.sys.skills.animate(r.sys, dur - 0.3f, c);
    CHECK(r.has(Ev::kAnnounce, X::kFleeOpen));
    CHECK(r.has(Ev::kFightSound, X::kSoundFleeEnd));
    CHECK(r.sys.arrow.visible_ == 0);
    r.ev.clear();
    r.sys.skills.animate(r.sys, 0.2f, c);
    CHECK_FALSE(r.has(Ev::kAnnounce, X::kFleeOpen));
    r.sys.skills.animate(r.sys, 0.2f, c);
    CHECK(r.sys.skills.skills().empty());
    CHECK(r.sys.arrow.visible_ == 1);
    CHECK(r.sys.face.visible == 1);
    CHECK(r.has(Ev::kFightSoundStop, X::kSoundFlee));
    CHECK(r.has(Ev::kUi, X::kUiFishSkillFlag));
  }
  // Type 1 recover: 5 s; at 1, 2, 3, 4 s the fish swims away by distance0 * (10..20 %) / 5.
  {
    Rig r;
    r.fish.distance = 250.0f;
    auto c = r.ctx();
    CHECK(r.sys.skills.fish_skill(r.sys, 0, 1, false, c) == 1);
    CHECK(r.sys.face.mood == 5);
    float last = r.fish.distance;
    int steps = 0;
    for (int i = 0; i < 310; ++i) {
      r.sys.skills.animate(r.sys, 1.0f / 60.0f, c);
      if (r.fish.distance != last) {
        ++steps;
        const float gain = r.fish.distance - last;
        CHECK(gain >= 500.0f * 0.02f - 0.01f);
        CHECK(gain <= 500.0f * 0.04f + 0.01f);
        last = r.fish.distance;
      }
    }
    CHECK(steps == 4);
    CHECK(r.sys.skills.skills().empty());
    CHECK(r.has(Ev::kAnnounceStop, X::kRecover));
    // never past distance0
    Rig r2;
    r2.fish.distance = 499.0f;
    auto c2 = r2.ctx();
    r2.sys.skills.fish_skill(r2.sys, 0, 1, false, c2);
    r2.sys.skills.animate(r2.sys, 1.0f, c2);
    CHECK(r2.fish.distance == 500.0f);
  }
  // Type 2 resist: 4..10 s, avatar (the arrow cues the side), the turn flags cleared.
  {
    Rig r;
    auto c = r.ctx();
    CHECK(r.sys.skills.fish_skill(r.sys, 0, 2, false, c) == 2);
    CHECK_FALSE(r.sys.skills.input_on());
    CHECK(r.turn_a == 0);
    CHECK(r.turn_b == 0);
    CHECK(r.has(Ev::kAnnounce, X::kResist));
    CHECK(r.has(Ev::kAnnounce, X::kResistLeft));  // arrow side 0
    r.sys.skills.animate(r.sys, 10.0f, c);
    CHECK(r.sys.skills.input_on());
    CHECK(r.has(Ev::kAnnounceStop, X::kResistLeft));
  }
  // The normal call (1, 0) picks ((rand() % 123456789) / 1000) % 3; the boss takes a as is.
  {
    Rig r;
    auto c = r.ctx();
    fc::MsvcRand copy = r.rng;
    const int expect = ((copy.rand() % 123456789) / 1000) % 3;
    CHECK(r.sys.skills.fish_skill(r.sys, 1, 0, false, c) == expect);
    Rig b;
    auto cb = b.ctx();
    CHECK(b.sys.skills.fish_skill(b.sys, 1, 0, true, cb) == 1);
  }
}

TEST_CASE("unit.fix6_damage_digits", "[unit]") {
  using fc::ui::fight::digit_cell;
  // on 200: hundreds 2, tens 0, ones 0; on 45: hundreds hidden.
  CHECK(digit_cell(0x10, 200).cell == 2);
  CHECK_FALSE(digit_cell(0x10, 200).hidden);
  CHECK(digit_cell(0x11, 200).cell == 0);
  CHECK(digit_cell(0x12, 200).cell == 0);
  CHECK(digit_cell(0x10, 45).hidden);
  CHECK(digit_cell(0x11, 45).cell == 4);
  CHECK(digit_cell(0x12, 45).cell == 5);
  CHECK(digit_cell(0x24, 1100).cell == 1);
  CHECK(digit_cell(0x25, 1100).cell == 1);
  CHECK(digit_cell(0x26, 1100).cell == 0);
  CHECK(digit_cell(0x27, 1100).cell == 0);
  // on the combo count.
  CHECK(digit_cell(0x2D, 7).cell == 7);
  CHECK(digit_cell(0x2D, 14).cell == 1);
  CHECK(digit_cell(0x2E, 14).cell == 4);
  CHECK(digit_cell(0x2D, 123).cell == 1);
  CHECK(digit_cell(0x2E, 123).cell == 2);
  CHECK(digit_cell(0x2F, 123).cell == 3);
  CHECK(digit_cell(0x2C, 5).cell == -1);  // the COMBO word
  // The face moods 4..7 (TB_FISH_008..015).
  CHECK(fc::fishing::tables::kFaceMoods[7].first == 14);
  CHECK(fc::fishing::tables::kFaceMoods[4].first == 8);
}
