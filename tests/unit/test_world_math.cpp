// R3 unit tests: FLCamera presets and view, the sun
// tables and clock, the Le3D helpers.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstring>
#include <vector>

#include "fl_objects/camera.h"
#include "fl_objects/le3d_math.h"
#include "fl_objects/sun_light.h"

using namespace fc::objects;
using Catch::Approx;

TEST_CASE("world.camera_mode0", "[unit]") {
  FLCamera cam;
  cam.set_aspect(0.75f);
  cam.set_mode(0);
  cam.update({10.0f, 0.0f, 20.0f});
  CHECK(cam.fov() == Approx(0.785f));
  CHECK(cam.znear() == Approx(0.1f));
  CHECK(cam.zfar() == Approx(100.0f));
  const float p = 0.75f;
  CHECK(cam.dir().x == Approx(0.0f).margin(1e-6));
  CHECK(cam.dir().y == Approx(-std::sin(p)));
  CHECK(cam.dir().z == Approx(std::cos(p)));
  CHECK(cam.eye().x == Approx(10.0f));
  CHECK(cam.eye().y == Approx(1.75f + 10.2f * std::sin(p)));
  CHECK(cam.eye().z == Approx(20.0f - 10.2f * std::cos(p)));
  // The aim point (target + 1.75 up) is on the view axis, in front of the eye at distance 10.2.
  const fc::render::Matrix v = cam.view();
  const Vec3 aim = transform_coord({10.0f, 1.75f, 20.0f}, v);
  CHECK(aim.x == Approx(0.0f).margin(1e-4));
  CHECK(aim.y == Approx(0.0f).margin(1e-4));
  CHECK(aim.z == Approx(10.2f).margin(1e-4));
  // Projection: D3DXMatrixPerspectiveFovLH with aspect = height / width.
  const fc::render::Matrix pr = cam.projection();
  const float cot = 1.0f / std::tan(0.785f / 2);
  CHECK(pr.m[1][1] == Approx(cot));
  CHECK(pr.m[0][0] == Approx(cot * 0.75f));
  CHECK(pr.m[2][3] == 1.0f);
  // Rotation turns the view about the target.
  cam.rotate(3.14159265f / 2);
  CHECK(cam.dir().x == Approx(std::cos(p)).margin(1e-5));
  CHECK(cam.eye().x == Approx(10.0f - 10.2f * std::cos(p)).margin(1e-4));
  // Zoom: 2 steps out narrow FOV and pitch.
  cam.zoom(true);
  CHECK(cam.fov() == Approx(0.785f - 2 * 0.009600001f));
  CHECK(cam.pitch() == Approx(0.75f - 2 * 0.0185f));
}

TEST_CASE("world.camera_modes_1_2", "[unit]") {
  FLCamera cam;
  cam.set_mode(1);
  cam.update({0, 0, 0}, {1.0f, 0.0f, 0.0f});
  CHECK(cam.target().x == Approx(5.3f));  // + aux * 5.3
  CHECK(cam.distance() == Approx(15.8f));
  CHECK(cam.pitch() == Approx(0.825f));
  CHECK(cam.yaw() == Approx(3.14159265f / 2));  // looking along +X (acos(0), -x < 0)
  cam.set_mode(2);
  cam.update({0, 0, 0}, {0.0f, 0.0f, 1.0f});
  CHECK(cam.fov() == Approx(0.43f));
  CHECK(cam.distance() == Approx(20.0f));
  CHECK(cam.yaw() == Approx(3.14159265f));  // acos(1) + pi
  CHECK(cam.eye().y == Approx(0.85f + 20.0f * std::sin(0.619f)));
}

TEST_CASE("world.frustum", "[unit]") {
  FLCamera cam;
  cam.set_aspect(0.75f);
  cam.update({0, 0, 0});
  const auto f = cam.frustum();
  const Vec3 aim{0, 1.75f, 0};
  for (const Plane& p : f) CHECK(p.distance(aim) > 0);  // the aim point is inside
  const Vec3 behind = cam.eye() - cam.dir() * 5.0f;
  bool outside = false;
  for (const Plane& p : f) outside = outside || p.distance(behind) < 0;
  CHECK(outside);
}

TEST_CASE("world.sun_tables", "[unit]") {
  std::vector<std::uint8_t> bytes(0x480);
  float diff[144], amb[144];
  for (int i = 0; i < 48; ++i)
    for (int c = 0; c < 3; ++c) {
      diff[i * 3 + c] = static_cast<float>(i) / 47.0f;
      amb[i * 3 + c] = 0.5f;
    }
  amb[0] = 0.55f;  // raised to min(0.7, 0.6) = 0.6
  std::memcpy(bytes.data(), diff, 0x240);
  std::memcpy(bytes.data() + 0x240, amb, 0x240);
  SunLight sun;
  std::string err;
  REQUIRE(sun.init_from_bytes(bytes.data(), bytes.size(), err));
  CHECK(sun.ambient_table()[0].r == Approx(0.6f));
  CHECK(sun.ambient_table()[12].g == Approx(0.6f));   // 0.5 + 0.15 -> 0.6
  CHECK(sun.ambient_table()[13].g == Approx(0.5f));   // untouched
  CHECK(sun.ambient_table()[42].b == Approx(0.6f));
  sun.set_time(clock_hours(12, 15));  // halfway between entries 24 and 25
  CHECK(sun.diffuse().r == Approx((24.5f) / 47.0f));
  // The axis is (0, 1, 0) turned -67 degrees about X; the sun direction is a unit vector
  // perpendicular to it.
  CHECK(length(sun.axis()) == Approx(1.0f));
  CHECK(std::abs(sun.axis().y) == Approx(std::cos(67.0 * 3.14159265358979 / 180)).margin(1e-5));
  CHECK(length(sun.direction()) == Approx(1.0f).margin(1e-5));
  CHECK(dot(sun.direction(), sun.axis()) == Approx(0.0f).margin(1e-5));
  // Noon and midnight are half a turn apart: opposite directions.
  sun.set_time(12.0f);
  const Vec3 noon = sun.direction();
  sun.set_time(0.0f);
  const Vec3 midnight = sun.direction();
  CHECK(dot(noon, midnight) == Approx(-1.0f).margin(1e-3));
  CHECK(noon.y < 0.0f);  // light comes from above at noon
}

TEST_CASE("world.le3d_math", "[unit]") {
  // with the quaternion: 90 degrees about Y.
  const fc::render::Matrix m = quat_matrix(quat_axis_degrees({0, 1, 0}, 90.0f));
  const Vec3 x = transform_coord({1, 0, 0}, m);
  CHECK(x.y == Approx(0.0f).margin(1e-6));
  CHECK(std::abs(x.z) == Approx(1.0f));
  CHECK(cross({1, 0, 0}, {0, 1, 0}).z == 1.0f);
  CHECK(ftol(-2.7) == -2);
  CHECK(clock_hours(22, 30) == Approx(22.5f));
}
