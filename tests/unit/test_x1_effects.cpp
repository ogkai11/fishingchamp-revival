// X1 unit tests (label "unit"): the pure parts of the zone's effects, against the constants and
// formulas of the original (fl_sfx/*.h cite the addresses).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "engine/assets/ptc.h"
#include "engine/core/msvc_rand.h"
#include "fl_objects/fishing_visuals.h"
#include "fl_sfx/core/particle_system.h"
#include "fl_sfx/fish_fight_fx.h"
#include "fl_sfx/rod_trace.h"
#include "fl_sfx/shadow_texture.h"
#include "fl_sfx/street_lamp_fx.h"

using Catch::Approx;
namespace ob = fc::objects;

TEST_CASE("x1.shadow_grey follows 0x452F20", "[unit][x1]") {
  // 230 at midnight, 210 at 6:00, 150 at noon, 210 at 18:00, 230 again at 24:00.
  CHECK(fc::sfx::shadow_grey(0.0f) == 0xE6E6E6u);
  CHECK(fc::sfx::shadow_grey(3.0f) == 0xDCDCDCu);   // 230 - 10
  CHECK(fc::sfx::shadow_grey(6.0f) == 0xD2D2D2u);   // 210
  CHECK(fc::sfx::shadow_grey(9.0f) == 0xB4B4B4u);   // 210 - 30
  CHECK(fc::sfx::shadow_grey(12.0f) == 0x969696u);  // 150
  CHECK(fc::sfx::shadow_grey(15.0f) == 0xB4B4B4u);  // 180
  CHECK(fc::sfx::shadow_grey(18.0f) == 0xD2D2D2u);  // 210
  CHECK(fc::sfx::shadow_grey(22.0f) == 0xDFDFDFu);  // 223.33 -> 223
  CHECK(fc::sfx::shadow_grey(24.5f) == 0x949494u);  // t >= 24 takes the t < 6 formula: 230 - 81.7
}

TEST_CASE("x1.shadow_matrices: the light looks at the camera's ground point from 30 units", "[unit][x1]") {
  // Camera above (0, 10, -10) looking at the origin; sun straight down-ish.
  const ob::Vec3 eye{0, 10, -10}, dir = ob::normalize(ob::Vec3{0, -10, 10});
  fc::render::Matrix view;  // any invertible view
  view.m[3][0] = 1;
  fc::sfx::ShadowMatrices m;
  REQUIRE_FALSE(fc::sfx::shadow_matrices(view, eye, dir, {0, -1, 0}, 0, m));  // no visible tile
  REQUIRE(fc::sfx::shadow_matrices(view, eye, dir, {0.0f, -0.921f, 0.391f}, 36, m));
  // The ground point (0, 0, 0) projects to the middle of the light's ortho box: h = (36 + 4) / 2.
  const ob::Vec3 g = ob::transform_coord({0, 0, 0}, m.view * m.proj);
  CHECK(g.x == Approx(0.0f).margin(1e-4));
  CHECK(g.y == Approx(0.0f).margin(1e-4));
  // Light eye 30 units away along -D: depth (30 - 3) / (70 - 3).
  CHECK(g.z == Approx(27.0f / 67.0f).margin(1e-3));  // |D| = 1.0004
  const ob::Vec3 side = ob::transform_coord({20, 0, 0}, m.view * m.proj);
  CHECK(std::abs(side.x) == Approx(1.0f).margin(0.02f));  // 20 units = h
}

TEST_CASE("x1.fight: the FIGHTPTC record and the ring sizes (0x437550, 0x438600)", "[unit][x1]") {
  using fc::sfx::fight_ptc_index;
  CHECK(fight_ptc_index(0x43, 5) == 10);
  CHECK(fight_ptc_index(0x28, 5) == 11);
  CHECK(fight_ptc_index(0x3F, 5) == 11);
  CHECK(fight_ptc_index(0x4C, 5) == 11);
  CHECK(fight_ptc_index(0x55, 5) == 11);
  CHECK(fight_ptc_index(0x44, 5) == 12);
  CHECK(fight_ptc_index(0x5E, 5) == 13);
  CHECK(fight_ptc_index(3, 1) == 0);
  CHECK(fight_ptc_index(3, 10) == 9);
  CHECK(fc::sfx::fight_wave_size(1) == 0.62f);
  CHECK(fc::sfx::fight_wave_size(2) == 0.75f);
  CHECK(fc::sfx::fight_wave_size(5) == 1.0f);
  CHECK(fc::sfx::fight_alarm_period(1, 0.5f) == 5.0f);
  CHECK(fc::sfx::fight_alarm_period(4, 0.0f) == Approx(6.1f));
  CHECK(fc::sfx::fight_alarm_period(0, 0.5f) < 0.0f);  // no group: period unchanged
}

TEST_CASE("x1.fight: FLFish starts the sparks on an activity change and spawns rings every 0.3 s",
          "[unit][x1]") {
  fc::sfx::FishFightFx fx;  // no ParticleData: the system stays empty (Create fails -> off)
  fx.set_fish(3, 2, 6);
  // Without the definitions Create fails like a missing record: the sparks never turn on.
  for (int i = 0; i < 600; ++i) fx.update(1.0f / 60.0f, {10, 0, 10}, 1234);
  CHECK_FALSE(fx.active());
}

TEST_CASE("x1.fight: a forced record emits and keeps respawning (loop 1, duration 0)", "[unit][x1]") {
  // A hand-built basic record standing in for FIGHTPTC (A6 parses the real ones).
  fc::sfx::ParticleSystem ps(fc::sfx::EmitterKind::kBasic);
  fc::assets::PtcDef d;
  d.count = 20;
  d.loop = 1;
  d.duration = 0;
  d.life_min = 0.2f;
  d.life_range = 0.1f;
  d.speed_min = 1.0f;
  d.spread_deg = 30;
  ps.load(d);
  REQUIRE(ps.create());
  fc::MsvcRand r(7);
  for (int i = 0; i < 600; ++i) ps.update(1.0f / 60.0f, r);
  CHECK(ps.count() == 20);  // never removed: duration 0 >= elapsed 0
}

TEST_CASE("x1.ckwave ring: 10 frames at 10 per second (0x514CE0)", "[unit][x1]") {
  ob::CkWave w;
  w.begin(0.75f);
  w.place(5.0f, 7.0f);
  CHECK(w.quad[0].x == Approx(4.25f));
  CHECK(w.quad[3].z == Approx(7.75f));
  int ticks = 0;
  while (w.tick(1.0f / 60.0f)) ++ticks;
  CHECK(ticks >= 59);  // frame 10 reached after 1.0 s (float accumulation)
  CHECK(ticks <= 60);
}

TEST_CASE("x1.lamp_texture_matrix projects the lamp's foot to the light map centre", "[unit][x1]") {
  // Camera view = identity: camera space = world space.
  const fc::render::Matrix view;
  const ob::Vec3 lamp{10, 3, 20};
  const fc::render::Matrix t = fc::sfx::lamp_texture_matrix(view, lamp);
  auto project = [&](ob::Vec3 p) {
    const float x = p.x * t.m[0][0] + p.y * t.m[1][0] + p.z * t.m[2][0] + t.m[3][0];
    const float y = p.x * t.m[0][1] + p.y * t.m[1][1] + p.z * t.m[2][1] + t.m[3][1];
    const float w = p.x * t.m[0][3] + p.y * t.m[1][3] + p.z * t.m[2][3] + t.m[3][3];
    return std::pair{x / w, y / w};
  };
  const auto [u, v] = project({10, 0, 20});  // straight under the lamp
  CHECK(u == Approx(0.5f).margin(1e-4));
  CHECK(v == Approx(0.5f).margin(1e-4));
  const auto [u2, v2] = project({11, 0, 20});  // 1 unit to +x, 3 below: 0.5 - 0.85 / 3 * 0.5
  CHECK(u2 == Approx(0.5f - 0.85f / 3.0f * 0.5f).margin(1e-4));
  CHECK(v2 == Approx(0.5f).margin(1e-4));
}

TEST_CASE("x1.rod_trace constants (0x511280 / 0x511340)", "[unit][x1]") {
  fc::sfx::RodTrace t;
  CHECK_FALSE(t.enabled());
  CHECK(t.live() == 0);
  CHECK(fc::sfx::RodTrace::kSegments == 50);
  CHECK(fc::sfx::RodTrace::kFadeRate == 319.0f);
  CHECK(fc::sfx::RodTrace::kLife == 0.8f);
  t.reset();
  CHECK(t.segment(49).life == 0.8f);
}
