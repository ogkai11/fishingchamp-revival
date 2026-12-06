// unit.aim (PLAN G4a): aim, cast style and power with the exe constants
// (0.00305 rad/px, +-0.61 /84, 0.35, power table).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "fl_objects/fishing/aim.h"
#include "fl_objects/fishing/fishing_tables.h"

using Catch::Approx;
using namespace fc::fishing;

TEST_CASE("unit.aim", "[unit][fishing]") {
  SECTION("each pixel of mouse x turns the aim by 0.00305 rad and the avatar with it") {
    const AimResult r = aim_step(0.0f, 10, true);
    CHECK(r.changed);
    CHECK(r.angle == Approx(0.0305f));
    CHECK(r.yaw_delta == Approx(0.0305f));
    CHECK_FALSE(r.clamped);
    const AimResult l = aim_step(0.0f, 10, false);  // the other camera side reverses the sign
    CHECK(l.angle == Approx(-0.0305f));
    CHECK(l.yaw_delta == Approx(-0.0305f));
    CHECK_FALSE(aim_step(0.2f, 0, true).changed);  // no movement: early return
  }

  SECTION("the angle clamps at +-0.61 (0x3F1C28F6) and stops turning the avatar") {
    float a = 0.0f;
    int clamps = 0;
    for (int i = 0; i < 100; ++i) {
      const AimResult r = aim_step(a, 5, true);
      a = r.angle;
      if (r.clamped) {
        ++clamps;
        CHECK(r.yaw_delta == 0.0f);
      }
      REQUIRE(a <= 0.61f);
    }
    CHECK(a == 0.61f);
    CHECK(clamps > 0);
    for (int i = 0; i < 200; ++i) a = aim_step(a, -7, true).angle;
    CHECK(a == -0.61f);
    // One big jump clamps at once.
    CHECK(aim_step(0.0f, 1000, true).angle == 0.61f);
    CHECK(aim_step(0.0f, 1000, false).angle == -0.61f);
    CHECK(tables::kAimMax == 0.61f);
  }

  SECTION("cast style 2 when |angle| <= 0.35, else 1") {
    CHECK(cast_style(0.0f) == 2);
    CHECK(cast_style(0.35f) == 2);
    CHECK(cast_style(-0.35f) == 2);
    CHECK(cast_style(0.3501f) == 1);
    CHECK(cast_style(-0.61f) == 1);
    CHECK(cast_style(0.61f) == 1);
  }

  SECTION("ThrowCorkReq power from 0x0089B8DC[style + char_type * 4]") {
    CHECK(cast_power(1, 0) == Approx(2.4f));
    CHECK(cast_power(2, 0) == Approx(2.4f));
    CHECK(cast_power(1, 1) == Approx(3.6f));
    CHECK(cast_power(2, 1) == Approx(3.6f));
    CHECK(cast_power(0, 1) == Approx(3.2f));
    CHECK(cast_power(1, 2) == Approx(200.0f));
    CHECK(cast_power(1, 3) == Approx(3.7f));
    CHECK(cast_power(3, 3) == Approx(1.3f));
  }

  SECTION("cast pre-checks in the original order") {
    CastEquipment eq;
    CHECK(cast_precheck(eq) == CastCheck::kOk);
    eq.keep_net_free = false;
    CHECK(cast_precheck(eq) == CastCheck::kKeepNetFull);
    eq.area_blocked = true;
    CHECK(cast_precheck(eq) == CastCheck::kAreaBlocked);
    eq.rod_value = 0;
    CHECK(cast_precheck(eq) == CastCheck::kRodBroken);
    eq.slot12 = false;
    CHECK(cast_precheck(eq) == CastCheck::kNoHook);
    eq.slot11 = false;
    CHECK(cast_precheck(eq) == CastCheck::kNoFloat);
    eq.slot10 = false;
    CHECK(cast_precheck(eq) == CastCheck::kNoBait);
    eq.casting = true;
    CHECK(cast_precheck(eq) == CastCheck::kAlreadyCasting);
  }
}
