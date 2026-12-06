// G3: picking (screen ray, the sphere-list and terrain picks) and FLMyAvatar S0/S1 + the sit
// flow, headless (fake network, fake model, flat ground). The real maps and the real message flow
// are checked by the g3_walk_sit scenarios.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>
#include <vector>

#include "fl_objects/camera.h"
#include "fl_objects/fishing/fishing_core.h"
#include "fl_objects/my_avatar.h"
#include "fl_objects/picking.h"

using Catch::Approx;
namespace ob = fc::objects;

namespace {

struct FakeNet final : ob::MyAvatarNet {
  struct Sent {
    std::string what;
    ob::Vec3 a, b;
    int value = 0;
  };
  std::vector<Sent> sent;
  bool move(const ob::Vec3& from, const ob::Vec3& to, int mode) override {
    if (!(0.0f <= from.x && 0.0f <= from.z && 0.0f <= to.x && 0.0f <= to.z)) return false;
    sent.push_back({"MoveReq", from, to, mode});
    return true;
  }
  bool move_complete(const ob::Vec3& pos, bool flag) override {
    sent.push_back({"MoveCompleteReq", pos, {}, flag ? 3 : 0});
    return true;
  }
  void take_chair(int seat) override { sent.push_back({"TakeChairReq", {}, {}, seat}); }
  int count(const std::string& w) const {
    int n = 0;
    for (const auto& s : sent) n += s.what == w ? 1 : 0;
    return n;
  }
};

struct FakeBody final : ob::MyAvatarBody {
  int anim = -1;
  bool loop = false;
  float left = 0;  // seconds of the current clip left (non-looping clips stop)
  bool fishing = false;
  void set_animation(int id, bool l) override {
    anim = id;
    loop = l;
    left = 1.0f;
  }
  bool playing() const override { return loop || left > 0; }
  float frame() const override { return 0; }
  void set_fishing_mode(bool on) override { fishing = on; }
  void advance(float dt) { left -= dt; }
};

ob::GroundFn flat_ground(float y = 0, std::vector<std::pair<float, float>> blocked_from_x = {}) {
  return [y, blocked_from_x](float x, float, float z) {
    ob::GroundInfo g;
    g.tile = 0;
    g.y = y;
    for (auto [bx, bz] : blocked_from_x) {
      if (x >= bx && z >= bz) g.blocked = true;
    }
    return g;
  };
}

constexpr float kDt = 1.0f / 60.0f;

// Runs frames until `done` or `max` frames.
template <class F>
int run(ob::MyAvatar& a, FakeBody& body, fc::fishing::Events& ev, F done, int max = 2000) {
  fc::fishing::FrameInput in;
  in.dt = kDt;
  for (int i = 0; i < max; ++i) {
    a.update(kDt, in, ev);
    body.advance(kDt);
    if (done()) return i + 1;
  }
  return -1;
}

fc::render::Matrix yaw_matrix(float yaw, const ob::Vec3& pos) {
  fc::render::Matrix m = ob::rotation_y(yaw);
  ob::set_translation(m, pos);
  return m;
}

}  // namespace

TEST_CASE("g3: the screen ray of the screen centre runs along the camera direction (0x575D90)", "[g3]") {
  ob::FLCamera cam;
  cam.update({50, 0, 50}, {0, 0, -1});
  const ob::Ray r = ob::screen_ray(512, 384, cam);
  CHECK(r.origin.x == Approx(cam.eye().x).margin(1e-3));
  CHECK(r.origin.y == Approx(cam.eye().y).margin(1e-3));
  CHECK(r.origin.z == Approx(cam.eye().z).margin(1e-3));
  const ob::Vec3 d = ob::normalize(r.dir);
  CHECK(ob::dot(d, cam.dir()) == Approx(1.0f).margin(1e-5));
  // A point lower on the screen looks further down (pitch 0.75 looks down already).
  const ob::Ray low = ob::screen_ray(512, 700, cam);
  CHECK(ob::normalize(low.dir).y < d.y);
  // The camera target (avatar + 1.75) projects near the centre: its ray passes it closely.
  CHECK(ob::ray_sphere_test({50, 1.75f, 50}, 0.01f, r) >= 0.0f);
}

TEST_CASE("g3: sphere picks keep 0x575F10's quirks (radius vs squared distance, list order)", "[g3]") {
  ob::Ray r{{0, 0, 0}, {0, 0, 1}};
  // Distance 0.6 from the line: 0.36 <= radius 0.5 -> a hit, though the sphere misses the ray.
  CHECK(ob::ray_sphere_test({0.6f, 0, 10}, 0.5f, r) == Approx(0.36f));
  CHECK(ob::ray_sphere_test({0.8f, 0, 10}, 0.5f, r) == -1.0f);
  // Behind the eye counts too (the line, not the ray).
  CHECK(ob::ray_sphere_test({0, 0, -5}, 0.5f, r) >= 0.0f);
  // The first sphere of the list wins, not the nearest.
  std::vector<ob::PickSphere> list{{7, {0, 0, 20}, 1.0f}, {3, {0, 0, 5}, 1.0f}};
  CHECK(ob::pick_first_sphere(list, r) == 7);
  list[0].centre = {5, 0, 20};
  CHECK(ob::pick_first_sphere(list, r) == 3);
}

TEST_CASE("g3: terrain pick on the y = 0 plane and the ring search over raised tiles (0x4093A0)", "[g3]") {
  fc::assets::FlmTerrain t;
  t.grid_x = 8;
  t.grid_z = 8;
  t.scale = 1;
  // Tiles: vertices (x,z) (x,z+1) (x+1,z) (x+1,z+1); tile (2..5, 2..5) raised to y = 2.
  for (int z = 0; z < 8; ++z) {
    for (int x = 0; x < 8; ++x) {
      const float y = (x >= 2 && x <= 5 && z >= 2 && z <= 5) ? 2.0f : 0.0f;
      const float c[4][2] = {{0, 0}, {0, 1}, {1, 0}, {1, 1}};
      for (auto& k : c) {
        fc::assets::FlmVertex v{};
        v.pos[0] = static_cast<float>(x) + k[0];
        v.pos[1] = y;
        v.pos[2] = static_cast<float>(z) + k[1];
        t.vertices.push_back(v);
      }
      t.tiles.emplace_back();
    }
  }
  ob::Vec3 hit;
  // Straight down onto flat ground.
  CHECK(ob::pick_terrain(t, {{1.5f, 10, 1.5f}, {0, -1, 0}}, nullptr, hit) == 1 * 8 + 1);
  CHECK(hit.x == Approx(1.5f));
  CHECK(hit.y == 0.0f);
  // Straight down onto the raised block: the plane point's tile is raised -> hits it.
  int tile = ob::pick_terrain(t, {{3.5f, 10, 3.5f}, {0, -1, 0}}, nullptr, hit);
  CHECK(tile == 3 * 8 + 3);
  CHECK(hit.y == Approx(2.0f));
  // Slanted: the y = 0 point (z 3.2) is on a raised tile the ray does not touch; the ring search
  // (top row first) finds the block's top where the ray meets it (z 2.2).
  tile = ob::pick_terrain(t, {{3.5f, 4, 1.2f}, {0, -1, 0.5f}}, nullptr, hit);
  CHECK(tile == 2 * 8 + 3);
  CHECK(hit.y == Approx(2.0f));
  CHECK(hit.z == Approx(2.2f));
  // The original's quirk: when the y = 0 point is on flat ground, that point is taken even if
  // the ray crossed the block before (no refinement).
  tile = ob::pick_terrain(t, {{3.5f, 4, 2.5f}, {0, -1, 1}}, nullptr, hit);
  CHECK(tile == 6 * 8 + 3);
  CHECK(hit.y == 0.0f);
  CHECK(hit.z == Approx(6.5f));
  // Looking up: no ground.
  CHECK(ob::pick_terrain(t, {{3, 1, 3}, {0, 1, 0}}, nullptr, hit) == -1);
}

TEST_CASE("g3: the turn of 0x425950 + 0x568DA0 ends facing the target, both ways", "[g3]") {
  for (int i = 0; i < 16; ++i) {
    const float a = static_cast<float>(i) * 0.3927f;  // 22.5 degree steps
    FakeNet net;
    FakeBody body;
    ob::MyAvatar::Config c;
    c.ground = flat_ground();
    c.net = &net;
    c.body = &body;
    ob::MyAvatar av(c);
    av.spawn({50, 0, 50});
    fc::fishing::Events ev;
    run(av, body, ev, [] { return true; }, 1);  // S0 begin
    const ob::Vec3 dir{std::sin(a), 0, std::cos(a)};
    av.set_ground_target(ob::Vec3{50, 0, 50} + dir * 3.0f);
    av.start_move();
    REQUIRE(net.count("MoveReq") == 1);
    // Turn first (sub 2), then walk (sub 1).
    run(av, body, ev, [&] { return av.sub() == ob::MyAvatar::kMoving; }, 200);
    INFO("angle " << a);
    CHECK(ob::dot(av.forward(), dir) == Approx(1.0f).margin(1e-3));
  }
}

TEST_CASE("g3: click to walk - MoveReq, S1 at 3.191/s, arrival, MoveCompleteReq, S0 (0x42BB10, 0x42E4B0)", "[g3]") {
  FakeNet net;
  FakeBody body;
  ob::FLCamera cam;
  ob::MyAvatar::Config c;
  c.ground = flat_ground(0.25f);
  c.net = &net;
  c.body = &body;
  c.camera = &cam;
  ob::MyAvatar av(c);
  av.spawn({10, 0, 10});
  fc::fishing::Events ev;
  run(av, body, ev, [] { return true; }, 1);
  CHECK(av.state() == 0);
  CHECK(body.anim == 0);  // FB000

  // Closer than 0.3: nothing happens.
  av.set_ground_target({10.2f, 0, 10.1f});
  av.start_move();
  CHECK(net.sent.empty());

  av.set_ground_target({14, 0, 10});
  av.start_move();
  REQUIRE(net.count("MoveReq") == 1);
  CHECK(net.sent[0].a.x == 10.0f);  // from = the position
  CHECK(net.sent[0].b.x == 14.0f);  // to = the target
  CHECK(net.sent[0].value == 1);    // walking: mode 1
  const int frames = run(av, body, ev, [&] { return av.state() == 0; });
  REQUIRE(frames > 0);
  CHECK(body.anim == 0);  // back to FB000 (S0 begin)
  CHECK(net.count("MoveCompleteReq") == 1);
  const ob::Vec3 p = av.position();
  CHECK(std::hypot(p.x - 14.0f, p.z - 10.0f) < 0.3f);
  CHECK(p.y == Approx(0.25f));  // the ground height
  // ~4 units at 3.191 units/s plus a quarter turn at 9.42 rad/s.
  CHECK(frames * kDt == Approx(3.7f / 3.191f + 1.5708f / 9.42f).margin(0.15f));
  // The camera followed: its target is the avatar.
  CHECK(cam.target().x == Approx(p.x));

  // Running (Ctrl): mode 2 and 5.176/s.
  av.toggle_run();
  av.set_ground_target({14, 0, 20});
  av.start_move();
  CHECK(net.sent.back().value == 2);
}

TEST_CASE("g3: a blocked tile stops the walk (attribute 1 / 400, 0x42E7E5)", "[g3]") {
  FakeNet net;
  FakeBody body;
  ob::MyAvatar::Config c;
  c.ground = flat_ground(0, {{12.0f, 0.0f}});
  c.net = &net;
  c.body = &body;
  ob::MyAvatar av(c);
  av.spawn({10, 0, 10});
  fc::fishing::Events ev;
  run(av, body, ev, [] { return true; }, 1);
  av.set_ground_target({15, 0, 10});
  av.start_move();
  REQUIRE(run(av, body, ev, [&] { return av.state() == 0; }) > 0);
  CHECK(av.position().x < 12.0f);
  CHECK(av.position().x > 11.9f);
  CHECK(net.count("MoveCompleteReq") == 1);
}

TEST_CASE("g3: sit - walk to the chair, TakeChairReq, reply 1, turn to the chair's +Z, S2 + FishingReadyReq; rise", "[g3]") {
  FakeNet net;
  FakeBody body;
  ob::FLCamera cam;
  fc::fishing::FishingConfig fcfg;
  fcfg.object_id = 1001;
  ob::MyAvatarAnimPort port(&body);
  fc::fishing::FishingCore core(fcfg, port, 1);
  ob::MyAvatar::Config c;
  c.ground = flat_ground();
  c.net = &net;
  c.body = &body;
  c.camera = &cam;
  c.core = &core;
  ob::MyAvatar av(c);
  av.spawn({20, 0, 20});
  fc::fishing::Events ev;
  run(av, body, ev, [] { return true; }, 1);

  ob::ChairTarget chair;
  chair.seat = 7;
  chair.object = 42;
  chair.world = yaw_matrix(0.6f, {23, 0, 24});  // chair +Z = (sin .6, 0, cos .6)
  av.set_chair_target(chair);
  av.start_move();
  CHECK(net.count("MoveReq") == 1);
  REQUIRE(run(av, body, ev, [&] { return net.count("TakeChairReq") == 1; }) > 0);
  CHECK(net.sent.back().value == 7);
  CHECK(av.position().x == 23.0f);  // set onto the chair
  CHECK(av.position().z == 24.0f);
  CHECK_FALSE(av.can_click_move());  // waiting for the reply

  av.on_take_chair_reply(1);
  CHECK(av.can_click_move());
  REQUIRE(run(av, body, ev, [&] { return av.state() == 2; }, 200) > 0);
  CHECK(av.seated());
  CHECK(av.seat() == 7);
  CHECK(cam.mode() == 1);
  CHECK(body.fishing);
  // The avatar looks along the chair's +Z: its matrix is the chair's turned by 180 degrees.
  CHECK(ob::dot(av.forward(), {std::sin(0.6f), 0, std::cos(0.6f)}) == Approx(1.0f).margin(1e-3));
  // GCORE S2 begin: FishingReadyReq; the sit clip 6 (CA001), then 7 (PB000) when it stops.
  fc::fishing::FrameInput in;
  in.dt = kDt;
  av.update(kDt, in, ev);
  bool ready_req = false;
  for (const auto& m : ev.messages) ready_req = ready_req || std::holds_alternative<fc::fishing::MsgFishingReadyReq>(m);
  CHECK(ready_req);
  CHECK(av.state() == 2);
  CHECK(body.anim == 6);
  REQUIRE(run(av, body, ev, [&] { return body.anim == 7; }, 200) > 0);
  CHECK(av.state() == 2);
  // No walking while seated (tests).
  bool picked = false;
  av.lbutton_down(100, 100, [&] { picked = true; return true; });
  CHECK_FALSE(picked);

  // RiseChairNotify for this seat.
  ev.clear();
  av.on_rise_chair(chair, ev);
  CHECK(av.state() == 0);
  CHECK_FALSE(av.seated());
  CHECK_FALSE(body.fishing);
  CHECK(av.position().x == Approx(23.0f));
  CHECK(ob::dot(av.forward(), {std::sin(0.6f), 0, std::cos(0.6f)}) == Approx(1.0f).margin(1e-3));
  CHECK(body.anim == 0);  // S0 begin of the core (FB000)
}

TEST_CASE("g3: a refused seat returns to S0 (0x42B910) and clicks work again", "[g3]") {
  FakeNet net;
  FakeBody body;
  ob::MyAvatar::Config c;
  c.ground = flat_ground();
  c.net = &net;
  c.body = &body;
  ob::MyAvatar av(c);
  av.spawn({20, 0, 20});
  fc::fishing::Events ev;
  run(av, body, ev, [] { return true; }, 1);
  ob::ChairTarget chair;
  chair.seat = 2;
  chair.world = yaw_matrix(0, {20.1f, 0, 20.1f});  // within 0.3: TakeChairReq at once
  av.set_chair_target(chair);
  av.start_move();
  CHECK(net.count("TakeChairReq") == 1);
  CHECK(net.count("MoveReq") == 0);
  av.on_take_chair_reply(0);
  run(av, body, ev, [&] { return av.state() == 0; }, 10);
  CHECK(av.state() == 0);
  CHECK_FALSE(av.seated());
  CHECK(av.can_click_move());
}
