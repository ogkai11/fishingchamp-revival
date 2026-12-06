// G4b (join with G4a): FLCorkWindow's camera, projection, colour and rectangles
// (fl_objects/cork_window.*).
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <string>

#include "engine/assets/vfs.h"
#include "fl_objects/cork_window.h"

using Catch::Matchers::WithinAbs;
namespace ob = fc::objects;

TEST_CASE("unit.g4b_cork_window_camera", "[unit]") {
  // Identity cast world: row 2 = +Z (the side away from the avatar's front, -Z).
  const fc::render::Matrix cast;
  const ob::CorkWindowCamera c = ob::cork_window_camera(cast, {10.0f, -0.2f, 20.0f}, 0.5f);
  // target = (cork x, h * 0.7 - 0.2, cork z).
  CHECK_THAT(c.target.x, WithinAbs(10.0, 1e-6));
  CHECK_THAT(c.target.y, WithinAbs(0.15, 1e-6));
  CHECK_THAT(c.target.z, WithinAbs(20.0, 1e-6));
  // eye = target + (RotX(-40 deg) x M).row2 = target + (0, sin 40, cos 40).
  CHECK_THAT(c.eye.x, WithinAbs(10.0, 1e-5));
  CHECK_THAT(c.eye.y, WithinAbs(0.15 + std::sin(40.0 * 3.14159265358979 / 180.0), 1e-5));
  CHECK_THAT(c.eye.z, WithinAbs(20.0 + std::cos(40.0 * 3.14159265358979 / 180.0), 1e-5));
  // The view maps the target onto the view axis (x = y = 0), 1 unit ahead.
  const auto& v = c.view.m;
  const float tx = c.target.x * v[0][0] + c.target.y * v[1][0] + c.target.z * v[2][0] + v[3][0];
  const float ty = c.target.x * v[0][1] + c.target.y * v[1][1] + c.target.z * v[2][1] + v[3][1];
  const float tz = c.target.x * v[0][2] + c.target.y * v[1][2] + c.target.z * v[2][2] + v[3][2];
  CHECK_THAT(tx, WithinAbs(0.0, 1e-5));
  CHECK_THAT(ty, WithinAbs(0.0, 1e-5));
  CHECK_THAT(tz, WithinAbs(1.0, 1e-5));
}

TEST_CASE("unit.g4b_cork_window_projection", "[unit]") {
  // m00 = cot(fov/2) * aspect, m11 = cot.
  const fc::render::Matrix p = ob::cork_window_projection();
  const double cot = 1.0 / std::tan(0.7853982 / 2.0);
  CHECK_THAT(p.m[1][1], WithinAbs(cot, 1e-4));
  CHECK_THAT(p.m[0][0], WithinAbs(cot * 2.076, 1e-3));
  CHECK_THAT(p.m[2][2], WithinAbs(10.0 / (10.0 - 0.1), 1e-5));
  CHECK_THAT(p.m[3][2], WithinAbs(-0.1 * 10.0 / (10.0 - 0.1), 1e-5));
  CHECK(p.m[2][3] == 1.0f);
}

TEST_CASE("unit.g4b_cork_window_colour", "[unit]") {
  const ob::Rgb amb{0.2f, 0.4f, 0.6f};
  CHECK(ob::cork_window_colour(12.0f, false, amb) == 0xFFFFFFFFu);   // 6.99 < t < 19.51
  CHECK(ob::cork_window_colour(6.99f, false, amb) == 0xFF336699u);   // the borders are night
  CHECK(ob::cork_window_colour(19.51f, false, amb) == 0xFF336699u);
  CHECK(ob::cork_window_colour(22.0f, true, amb) == 0xFFFFFFFFu);    // game state 6
}

TEST_CASE("unit.g4b_cork_window_rects", "[unit]") {
  ob::CorkWindow w;
  fc::assets::Vfs vfs;
  std::string err;
  REQUIRE(w.create(nullptr, vfs, err));  // logic only: no device, no texture
  CHECK_FALSE(w.visible());
  // with /64 = (0x2E0, 0x70): viewport (X + 2, Y + 10, 77, 161).
  CHECK(w.viewport().x == 0x2E2u);
  CHECK(w.viewport().y == 0x7Au);
  CHECK(w.viewport().width == 77u);
  CHECK(w.viewport().height == 161u);
  // the sprite at (X + 1, Y + 9), 78 x 162; quad (x, y+h) (x, y) (x+w, y) (x+w, y+h).
  const auto& s = w.sprite();
  CHECK(s[1].x == 0x2E1);
  CHECK(s[1].y == 0x79);
  CHECK(s[3].x == 0x2E1 + 78);
  CHECK(s[3].y == 0x79 + 162);
  CHECK(s[0].v == 1.0f);
  CHECK(s[2].u == 1.0f);
  w.set_frame_pos(100, 50);
  CHECK(w.viewport().x == 102u);
  CHECK(w.viewport().y == 60u);
  w.set_visible(true);
  CHECK(w.visible());
  ob::CorkWindow::Input in;  // no cork model: nothing to draw
  w.update(in);
  CHECK_FALSE(w.has_cork());
}
