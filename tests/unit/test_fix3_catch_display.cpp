// FIX3 unit checks:
//   unit.fix3_catch_list_ops semantics
//   unit.fix3_fish_model_table: the scale and the clip of each lift group
//   unit.fix3_fish_hold_matrix: the hold matrix of each lift group
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>

#include "fl_network/handlers/catch_list.h"
#include "fl_objects/fish_model.h"

using Catch::Approx;
namespace net = fc::net;
namespace ob = fc::objects;

TEST_CASE("unit.fix3_catch_list_ops", "[unit]") {
  net::GameGlobals g;
  CHECK(net::catch_list_count(g) == 0);
  net::catch_list_add(g, 4, 0);
  net::catch_list_add(g, 8, 1);
  net::catch_list_add(g, 26, 2);
  net::catch_list_add(g, 4, 1);  // the same slot again (after a move out of the keep-net)
  REQUIRE(net::catch_list_count(g) == 4);
  CHECK(net::catch_list_at(g, 2).fish_id == 26);
  CHECK(net::catch_list_at(g, 2).slot == 2);
  CHECK(net::catch_list_at(g, -1).fish_id == 0);
  CHECK(net::catch_list_at(g, -1).slot == 0);
  CHECK(net::catch_list_at(g, 4).fish_id == -1);   // past the end (the original throws, A-FIX3-02)
  // erases the FIRST entry with that slot only, the rest moves down.
  net::catch_list_remove_slot(g, 1);
  REQUIRE(net::catch_list_count(g) == 3);
  CHECK(net::catch_list_at(g, 0).fish_id == 4);
  CHECK(net::catch_list_at(g, 1).fish_id == 26);
  CHECK(net::catch_list_at(g, 2).fish_id == 4);
  CHECK(net::catch_list_at(g, 2).slot == 1);
  net::catch_list_remove_slot(g, 7);  // no match: nothing
  CHECK(net::catch_list_count(g) == 3);
  net::catch_list_clear(g);
  CHECK(net::catch_list_count(g) == 0);
}

TEST_CASE("unit.fix3_fish_model_table", "[unit]") {
  CHECK(ob::fish_model_scale(4, 28.63f, true) == Approx(0.2863f));
  CHECK(ob::fish_model_scale(0x44, 10.0f, true) == Approx(0.4f));   // fish 0x44 in state 7: x 0.04
  CHECK(ob::fish_model_scale(0x44, 10.0f, false) == Approx(0.1f));
  CHECK(std::string(ob::fish_hold_clip(1, 4)) == "001");
  CHECK(std::string(ob::fish_hold_clip(2, 4)) == "002");
  CHECK(std::string(ob::fish_hold_clip(3, 4)) == "002");
  CHECK(std::string(ob::fish_hold_clip(4, 4)) == "003");
  CHECK(std::string(ob::fish_hold_clip(5, 4)) == "003");
  CHECK(std::string(ob::fish_hold_clip(4, 0x5E)) == "004");
  CHECK(ob::fish_hold_clip(0, 4) == nullptr);
  CHECK(ob::fish_hold_clip(6, 4) == nullptr);
}

namespace {
fc::aqua::Vec3 row(const fc::aqua::Mat4& m, int r) {
  return {m.m[static_cast<std::size_t>(r * 4)], m.m[static_cast<std::size_t>(r * 4 + 1)], m.m[static_cast<std::size_t>(r * 4 + 2)]};
}
float len(const fc::aqua::Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
}  // namespace

TEST_CASE("unit.fix3_fish_hold_matrix", "[unit]") {
  ob::FishHold h;
  h.dir = {0.0f, 0.0f, 1.0f};  // acos(1) = 0, s = 0: no yaw
  h.pos = {10.0f, 1.0f, 20.0f};
  h.scale = 0.5f;
  h.lift = 0.05f;
  h.dummy = {0.0f, 0.0f, -0.52f};

  SECTION("group 1: roll 3pi/2 about row 2, y + 0x7C") {
    h.group = 1;
    const fc::aqua::Mat4 m = ob::fish_hold_matrix(h);
    CHECK(m.m[12] == Approx(10.0f));
    CHECK(m.m[13] == Approx(1.05f));
    CHECK(m.m[14] == Approx(20.0f));
    CHECK(len(row(m, 0)) == Approx(0.5f));                // the scale on every axis
    CHECK(row(m, 2).z == Approx(0.5f).margin(1e-5));      // the forward stays +Z
    CHECK(std::abs(row(m, 0).y) == Approx(0.5f).margin(1e-5));  // right turned onto the y axis
  }
  SECTION("group 2/3: pitch pi/2 about row 0, y + dummy.z * scale") {
    for (int g : {2, 3}) {
      h.group = g;
      const fc::aqua::Mat4 m = ob::fish_hold_matrix(h);
      CHECK(m.m[13] == Approx(1.0f - 0.52f * 0.5f));  // (0, -(dummy.z * scale), 0)
      CHECK(std::abs(row(m, 2).y) == Approx(0.5f).margin(1e-5));  // the fish hangs: forward vertical
    }
  }
  SECTION("group 4: 0.9 back along -dir, y + 0x7C; group 5: 3 back, no lift") {
    h.group = 4;
    fc::aqua::Mat4 m = ob::fish_hold_matrix(h);
    CHECK(m.m[14] == Approx(20.0f - 0.9f));
    CHECK(m.m[13] == Approx(1.05f));
    h.group = 5;
    m = ob::fish_hold_matrix(h);
    CHECK(m.m[14] == Approx(20.0f - 3.0f));
    CHECK(m.m[13] == Approx(1.0f));
  }
  SECTION("the yaw follows the direction's x sign") {
    h.group = 1;
    h.dir = {1.0f, 0.0f, 0.0f};  // a = pi/2, s = 1 > 0
    const fc::aqua::Mat4 a = ob::fish_hold_matrix(h);
    h.dir = {-1.0f, 0.0f, 0.0f};  // s < 0: -a
    const fc::aqua::Mat4 b = ob::fish_hold_matrix(h);
    CHECK(row(a, 2).x == Approx(-row(b, 2).x).margin(1e-5));
    CHECK(std::abs(row(a, 2).x) == Approx(0.5f).margin(1e-5));
  }
  SECTION("an unknown group logs and keeps only the zero translation") {
    h.group = 7;
    bool bad = false;
    const fc::aqua::Mat4 m = ob::fish_hold_matrix(h, &bad);
    CHECK(bad);
    CHECK(m.m[12] == 0.0f);
    CHECK(m.m[14] == 0.0f);
  }
}
