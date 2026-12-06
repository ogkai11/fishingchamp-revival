// G4c: the hooked fish's swim during the fight fl_objects/fish_swim.*, FLFish hooked state
// the cork mini window's water plane (fl_objects/cork_window.*).
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <string>

#include "engine/assets/vfs.h"
#include "engine/core/msvc_rand.h"
#include "fl_objects/cork_window.h"
#include "fl_objects/fish_swim.h"
#include "fl_objects/my_avatar.h"

using Catch::Matchers::WithinAbs;
namespace ob = fc::objects;

namespace {

constexpr float kDt = 1.0f / 60.0f;

// A FIGHTPTC-like record (the shipped ones: kBasic, loop 1, duration 0 -> the burst never ends).
fc::assets::PtcDef fight_def() {
  fc::assets::PtcDef d;
  d.count = 50;
  d.loop = 1;
  d.duration = 0.0f;
  d.life_min = 0.3f;
  d.life_range = 0.2f;
  d.speed_min = 1.0f;
  d.speed_range = 0.5f;
  d.spread_deg = 30;
  d.gravity = -3.0f;
  return d;
}

fc::render::Matrix turned(float yaw, ob::Vec3 at) {
  fc::render::Matrix m = ob::rotation_y(yaw);
  ob::set_translation(m, at);
  return m;
}

}  // namespace

TEST_CASE("unit.g4c_swim_tables", "[unit]") {
  // cases: level 0 = 0.3 / 0.15 / 0.78, level 10 = 2.1 / 1.6 / 3.38.
  CHECK(ob::swim_level(0).ax == 0.3f);
  CHECK(ob::swim_level(0).az == 0.15f);
  CHECK(ob::swim_level(0).base == 0.78f);
  CHECK(ob::swim_level(2).ax == 0.5f);
  CHECK(ob::swim_level(7).az == 0.9f);
  CHECK(ob::swim_level(10).ax == 2.1f);
  CHECK(ob::swim_level(10).base == 3.38f);
  // 5 / 6 / 7 / 7.1 / 7.2; 0.62 / 0.75 / 1.0.
  CHECK(ob::swim_period_base(1) == 5.0f);
  CHECK(ob::swim_period_base(5) == 7.2f);
  CHECK(ob::swim_ring_size(1) == 0.62f);
  CHECK(ob::swim_ring_size(2) == 0.75f);
  CHECK(ob::swim_ring_size(4) == 1.0f);
  // special fish, else level - 1.
  CHECK(ob::swim_ptc_index(0x43, 5) == 10);
  CHECK(ob::swim_ptc_index(0x30, 5) == 11);
  CHECK(ob::swim_ptc_index(0x4C, 5) == 11);
  CHECK(ob::swim_ptc_index(0x44, 5) == 12);
  CHECK(ob::swim_ptc_index(0x5E, 5) == 13);
  CHECK(ob::swim_ptc_index(4, 3) == 2);
}

TEST_CASE("unit.g4c_swim_frame", "[unit]") {
  // rotation from +Z to the avatar's forward -(row 2), sign of its x; at the cast point.
  const ob::Vec3 cast{77.8f, -0.2f, 90.6f};
  for (float yaw : {0.0f, 0.4f, -0.9f, 2.5f}) {
    const fc::render::Matrix w = turned(yaw, {70.0f, 1.0f, 80.0f});
    const fc::render::Matrix f = ob::swim_frame(w, cast);
    CHECK(f.m[3][0] == cast.x);
    CHECK(f.m[3][1] == cast.y);
    CHECK(f.m[3][2] == cast.z);
    // expected: identity turned by +-acos(dot(d, +Z)) through
    const ob::Vec3 d = ob::forward_of(w);
    fc::render::Matrix e;
    const float a = std::acos(d.z);
    if (d.x > 0.0f) ob::MyAvatar::rotate_about_up(e, a);
    else if (d.x != 0.0f) ob::MyAvatar::rotate_about_up(e, -a);
    for (int r = 0; r < 3; ++r) {
      for (int c = 0; c < 3; ++c) CHECK_THAT(f.m[r][c], WithinAbs(e.m[r][c], 1e-6));
    }
    // it is a rotation about +Y only (the swim stays horizontal)
    CHECK_THAT(f.m[1][1], WithinAbs(1.0, 1e-5));
    CHECK_THAT(f.m[0][1], WithinAbs(0.0, 1e-5));
    CHECK_THAT(f.m[2][1], WithinAbs(0.0, 1e-5));
  }
}

TEST_CASE("unit.g4c_swim_enter_and_first_alarm", "[unit]") {
  ob::FishSwim s;
  s.set_ptc_def(4, fight_def());  // level 5 -> FIGHTPTC004
  s.set_ptc_def(2, fight_def());  // level 3 -> FIGHTPTC002
  const fc::render::Matrix frame = turned(0.7f, {10.0f, -0.2f, 20.0f});
  s.set_frame(frame);
  const ob::SwimFish fish{4, 3, 5, 0};  // Perch-like id, group 3, rank 5, sway
  const std::uint32_t wall = 1234;
  s.enter(fish, wall);
  REQUIRE(s.active());
  // level 0, last -1, period 1.0, transition to the frame origin, t 0.
  CHECK(s.level() == 0);
  CHECK(s.last_level() == -1);
  CHECK(s.period() == 1.0f);
  CHECK(s.transition());
  CHECK(s.t() == 0.0f);
  // The level roll of the enter: srand(time), rand() & 1, two frequency rolls.
  fc::MsvcRand r(wall);
  const int bit = r.rand() & 1;
  const int lv = bit ? 3 : 5;
  CHECK(s.amp_x() == ob::swim_level(lv).ax);
  CHECK(s.amp_z() == ob::swim_level(lv).az);
  CHECK(s.freq_x() == static_cast<float>(r.rand() % 40 - 20) * 0.01f + ob::swim_level(lv).base);
  CHECK(s.freq_z() == static_cast<float>(r.rand() % 40 - 20) * 0.01f + ob::swim_level(lv).base);

  // The first second: the fish moves from the start to the target = the frame origin.
  ob::Vec3 pos{10.0f, -0.4f, 20.0f};
  int frames = 0;
  while (frames < 59) {
    s.update(kDt, wall, pos);
    ++frames;
    CHECK_THAT(pos.x, WithinAbs(10.0, 1e-5));
    CHECK_THAT(pos.z, WithinAbs(20.0, 1e-5));
    CHECK(pos.y == -0.4f);  // y is never touched
  }
  CHECK(s.bursts() == 0);
  // The alarm (period 1.0 s, LeCAlarm one shot) fires within a few frames: a new level roll
  // (rank 5 -> 5 or 3, both != 0 and != the last 0) -> starts the burst and rolls the
  // period from the size group (7 +- 1).
  for (int i = 0; i < 5; ++i) s.update(kDt, wall + 1, pos);
  CHECK(s.last_level() == 0);
  CHECK((s.level() == 5 || s.level() == 3));
  CHECK(s.bursts() == 1);
  CHECK(s.burst());
  CHECK(s.period() >= 6.0f);
  CHECK(s.period() <= 8.0f);
  REQUIRE(s.particles() != nullptr);
  CHECK(s.particles()->count() == 50);
  CHECK(s.rings_started() == 1);  // the first ring right away
}

TEST_CASE("unit.g4c_swim_sway_and_rings", "[unit]") {
  ob::FishSwim s;
  for (int i = 0; i < ob::kFightPtcCount; ++i) s.set_ptc_def(i, fight_def());
  const fc::render::Matrix frame = turned(-0.3f, {5.0f, -0.2f, -8.0f});
  s.set_frame(frame);
  s.enter({4, 2, 10, 0}, 99);  // rank 10: level 10 or 8 -> large sway
  ob::Vec3 pos{5.0f, -0.4f, -8.0f};
  float max_off = 0.0f;
  int ring_frames = 0;
  std::size_t max_rings = 0;
  for (int i = 0; i < 60 * 12; ++i) {
    s.update(kDt, 99 + static_cast<std::uint32_t>(i / 60), pos);
    const float off = std::hypot(pos.x - 5.0f, pos.z + 8.0f);
    max_off = std::max(max_off, off);
    // The sway stays inside the level's amplitudes (the frame turns it, the length is kept).
    CHECK(off <= std::hypot(2.1f, 1.6f) + 1e-4f);
    CHECK(pos.y == -0.4f);
    if (!s.rings().empty()) ++ring_frames;
    max_rings = std::max(max_rings, s.rings().size());
    if (!s.transition() && s.t() > 0.0f) {
      // offset = (sin(fx t) ax, 0, sin(fz t) az) through the frame.
      const ob::Vec3 e = ob::transform_coord(
          {std::sin(s.freq_x() * s.t()) * s.amp_x(), 0.0f, std::sin(s.freq_z() * s.t()) * s.amp_z()}, frame);
      CHECK_THAT(pos.x, WithinAbs(e.x, 1e-4));
      CHECK_THAT(pos.z, WithinAbs(e.z, 1e-4));
    }
  }
  CHECK(max_off > 0.5f);  // it really swims (level 8 / 10: amplitude 1.6..2.1)
  // The burst never ends with a looping FIGHTPTC (duration 0): rings every 0.3 s, each lives
  // 10 frames at 10 fps (1 s) -> 3..4 at a time.
  CHECK(s.burst());
  CHECK(s.rings_started() >= 30);
  CHECK(max_rings >= 3);
  CHECK(max_rings <= 5);
  for (const ob::CkWave& w : s.rings()) CHECK(w.size == 0.75f);  // group 2
  // everything stops.
  s.exit();
  CHECK_FALSE(s.active());
  CHECK(s.rings().empty());
  CHECK(s.particles() == nullptr);
  const ob::Vec3 before = pos;
  s.update(kDt, 200, pos);
  CHECK(pos.x == before.x);
  CHECK(pos.z == before.z);
}

TEST_CASE("unit.g4c_swim_no_burst_at_level_0", "[unit]") {
  // Rank 1: the level is 1 or 0 (clamped -1); 0 never starts a burst, and without a running
  // burst every alarm rolls a new period.
  ob::FishSwim s;
  for (int i = 0; i < ob::kFightPtcCount; ++i) s.set_ptc_def(i, fight_def());
  s.set_frame(turned(0.0f, {0.0f, -0.2f, 0.0f}));
  s.enter({4, 1, 1, 0}, 7);
  ob::Vec3 pos{0.0f, -0.4f, 0.0f};
  for (int i = 0; i < 60 * 30 && s.bursts() == 0; ++i) {
    s.update(kDt, 7 + static_cast<std::uint32_t>(i / 60), pos);
    if (s.level() == 0) CHECK_FALSE(s.burst());
  }
  if (s.bursts() == 0) {
    CHECK(s.period() >= 4.0f);
    CHECK(s.period() <= 6.0f);
  }
  // A missing FIGHTPTC record fails the burst without rings.
  ob::FishSwim t;
  t.set_frame(turned(0.0f, {0.0f, -0.2f, 0.0f}));
  t.enter({4, 3, 6, 0}, 3);
  ob::Vec3 p{0.0f, -0.4f, 0.0f};
  for (int i = 0; i < 90; ++i) t.update(kDt, 3, p);
  CHECK_FALSE(t.burst());
  CHECK(t.bursts() == 0);
  CHECK(t.rings_started() == 0);
}

TEST_CASE("unit.g4c_cork_window_water_plane", "[unit]") {
  // (cork x -+ 0.27, -0.2, cork z -+ 0.2) - cork, turned rotation,
  // + cork; uv (0, 1) (0, 0) (0.4, 1) (0.4, 0); the backdrop colour as diffuse.
  const ob::Vec3 cork{80.0f, -0.15f, 90.0f};
  const auto id = ob::cork_window_water_plane(fc::render::Matrix{}, cork, 0xFF808080u);
  CHECK_THAT(id[0].x, WithinAbs(79.73, 1e-4));
  CHECK_THAT(id[0].z, WithinAbs(89.8, 1e-4));
  CHECK_THAT(id[1].z, WithinAbs(90.2, 1e-4));
  CHECK_THAT(id[2].x, WithinAbs(80.27, 1e-4));
  CHECK_THAT(id[3].z, WithinAbs(90.2, 1e-4));
  for (const auto& v : id) {
    CHECK_THAT(v.y, WithinAbs(-0.2, 1e-6));  // the water line
    CHECK(v.diffuse == 0xFF808080u);
  }
  CHECK(id[0].u == 0.0f);
  CHECK(id[0].v == 1.0f);
  CHECK(id[1].v == 0.0f);
  CHECK(id[2].u == 0.4f);
  CHECK(id[3].v == 0.0f);
  // A turned cast world turns the quad about the cork (the translation is not used).
  const fc::render::Matrix cw = turned(0.6f, {70.0f, 0.5f, 75.0f});
  const auto q = ob::cork_window_water_plane(cw, cork, 0xFFFFFFFFu);
  for (int i = 0; i < 4; ++i) {
    const float dx = (i < 2 ? -0.27f : 0.27f), dz = (i % 2 == 0 ? -0.2f : 0.2f);
    const ob::Vec3 e{dx * cw.m[0][0] + dz * cw.m[2][0] + cork.x, -0.2f, dx * cw.m[0][2] + dz * cw.m[2][2] + cork.z};
    CHECK_THAT(q[static_cast<std::size_t>(i)].x, WithinAbs(e.x, 1e-4));
    CHECK_THAT(q[static_cast<std::size_t>(i)].y, WithinAbs(e.y, 1e-5));
    CHECK_THAT(q[static_cast<std::size_t>(i)].z, WithinAbs(e.z, 1e-4));
  }
}
