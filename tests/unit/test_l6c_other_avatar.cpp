// L6c: FLOtherAvatar's per-frame FSM (fl_objects/other_avatar.*), headless: a fake model whose
// non-looping clips last 1 s, flat ground. The real models, maps and bots are checked by the
// l6c_bots scenario.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "fl_objects/other_avatar.h"

using Catch::Approx;
namespace ob = fc::objects;

namespace {

struct FakeBody final : ob::OtherAvatarBody {
  int anim = -1;
  bool loop = false;
  float left = 0;
  float frame_n = 0;
  bool fishing = false;
  bool bag = true, cork = false, bait = false, line = false;
  void set_animation(int id, bool l) override {
    anim = id;
    loop = l;
    left = 1.0f;
    frame_n = 0;
  }
  bool playing() const override { return loop || left > 0; }
  float frame() const override { return frame_n; }
  void set_fishing_mode(bool on) override { fishing = on; }
  void set_parts(bool b, bool c, bool t, bool l) override { bag = b, cork = c, bait = t, line = l; }
  void hide_cork_and_line() override { cork = line = false; }
  void advance(float dt) {
    left -= dt;
    frame_n += dt * 30.0f;
  }
};

struct Rig {
  FakeBody body;
  ob::OtherAvatar a;
  explicit Rig(int kind = 0) : a(make(kind)) { a.place({10.0f, 0.0f, 10.0f}); }
  ob::OtherAvatar::Config make(int kind) {
    ob::OtherAvatar::Config c;
    c.body = &body;
    c.kind = kind;
    c.ground = [](float, float, float) {
      ob::GroundInfo g;
      g.tile = 0;
      g.y = 0.25f;  // the terrain height under the walker
      return g;
    };
    return c;
  }
  void frames(int n, float dt = 1.0f / 60.0f) {
    for (int i = 0; i < n; ++i) {
      a.update(dt);
      body.advance(dt);
    }
  }
};

fc::render::Matrix chair_at(float x, float z) {
  fc::render::Matrix m;  // identity: the chair's +Z points to +Z
  m.m[3][0] = x;
  m.m[3][2] = z;
  return m;
}

}  // namespace

TEST_CASE("l6c: the other avatar starts standing (0x4356E0)", "[l6c]") {
  Rig r;
  r.frames(1);
  CHECK(r.a.state() == ob::OtherAvatar::kStand);
  CHECK(r.body.anim == 0);
  CHECK(r.a.line_mode() == 6);
  CHECK(r.body.bag);
}

TEST_CASE("l6c: MoveNotify turns, then walks 3.191 units/s on the ground and stops within 0.3", "[l6c]") {
  Rig r;
  r.frames(1);
  r.a.move_to({10.0f, 0.0f, 0.0f}, 1);  // straight ahead (-Z): no turn
  r.frames(1);
  CHECK(r.a.state() == ob::OtherAvatar::kMove);
  CHECK(r.body.anim == 1);  // FM001
  r.frames(60);
  // one frame starts the state, 60 frames walk 1 s
  CHECK(10.0f - r.a.position().z == Approx(3.191f).margin(0.06f));
  CHECK(r.a.position().y == Approx(0.25f));
  r.frames(400);
  CHECK(r.a.state() == ob::OtherAvatar::kStand);
  CHECK(r.a.position().z == Approx(0.0f).margin(0.3f));

  // Running (mode 2): 5.176 units/s, FM002; turning to +X first.
  r.a.move_to({30.0f, 0.0f, r.a.position().z}, 2);
  CHECK(r.a.sub() == ob::OtherAvatar::kTurning);
  r.frames(30);  // pi/2 at 9.42 rad/s = 10 frames, then walking
  CHECK(r.body.anim == 2);
  CHECK(r.a.forward().x == Approx(1.0f).margin(1e-3));
  const float x0 = r.a.position().x;
  r.frames(60);
  CHECK(r.a.position().x - x0 == Approx(5.176f).margin(0.1f));
}

TEST_CASE("l6c: MoveCompleteNotify snaps within 0.3 and walks on otherwise (0x4408D0)", "[l6c]") {
  Rig r;
  r.frames(1);
  r.a.move_complete({10.2f, 0.0f, 10.1f}, 0);
  CHECK(r.a.position().x == Approx(10.2f));
  r.a.move_complete({10.2f, 0.0f, 5.0f}, 0);
  r.frames(1);
  CHECK(r.a.state() == ob::OtherAvatar::kMove);
}

TEST_CASE("l6c: TakeChairNotify puts the avatar on the chair, turns it, then it sits (0x431690)", "[l6c]") {
  Rig r;
  r.frames(1);
  const auto chair = chair_at(12.0f, 14.0f);
  r.a.take_chair(chair);
  CHECK(r.a.position().x == Approx(12.0f));
  CHECK(r.a.chair_pending());
  r.frames(2);  // state 0 sees -> state 1 turning
  CHECK(r.a.state() == ob::OtherAvatar::kMove);
  r.frames(40);  // half a turn at 9.42 rad/s, then seated
  CHECK(r.a.state() == ob::OtherAvatar::kSeated);
  CHECK(r.a.seated());
  CHECK(r.body.fishing);
  // Seated looking along the chair's +Z (the chair matrix turned by pi).
  CHECK(r.a.forward().z == Approx(1.0f).margin(1e-3));
  CHECK(r.body.anim == 6);  // CA001 from the walk clip
  CHECK_FALSE(r.body.line);
  r.frames(70);  // CA001 ends -> PB000 loop with cork, bait and line
  CHECK(r.body.anim == 7);
  CHECK(r.body.line);
  CHECK(r.body.cork);
}

TEST_CASE("l6c: a fishing round by animation id: cast, bite, strike, fight, catch, ready", "[l6c]") {
  Rig r(2);
  r.frames(1);
  r.a.sit_on_chair(chair_at(12.0f, 14.0f));  // PCStateNotify 1
  r.a.set_step(6);
  r.a.ready();
  r.frames(80);
  REQUIRE(r.a.state() == ob::OtherAvatar::kSeated);
  REQUIRE(r.body.anim == 7);

  // ThrowCorkNotify + FightingMotionTrade 9: state 3 turned to the cork, clip 9.
  r.a.set_cork({12.0f, -0.2f, 24.0f});
  r.a.motion(9, 0);
  r.frames(1);
  CHECK(r.a.state() == ob::OtherAvatar::kCast);
  CHECK(r.body.anim == 9);
  CHECK(r.a.line_mode() == 1);
  CHECK(r.a.forward().z == Approx(1.0f).margin(1e-3));  // faces the cork
  // kind 2, style 1: the cork lands at clip frame 200; the clip ends after 1 s here
  // and PB001 (0xC) loops.
  r.frames(70);
  CHECK(r.body.anim == 0xC);

  // BiteFishNotify: state 4, PA002 (0xE) then PA003 (0xF) loop.
  r.a.bite();
  r.a.set_fish(17, 0.5f);
  r.frames(1);
  CHECK(r.a.state() == ob::OtherAvatar::kBite);
  CHECK(r.body.anim == 0xE);
  r.frames(70);
  CHECK(r.body.anim == 0xF);

  // StrikeFishTrade 1: clip 0x12, hooked -> state 5 (PF101 0x14) -> state 6.
  r.a.strike(1);
  CHECK(r.body.anim == 0x12);
  r.frames(70);
  CHECK(r.a.state() == ob::OtherAvatar::kHook);
  CHECK(r.body.anim == 0x14);
  CHECK(r.body.line);
  CHECK_FALSE(r.body.cork);
  r.frames(70);
  CHECK(r.a.state() == ob::OtherAvatar::kFight);
  CHECK(r.a.line_mode() == 4);
  r.frames(70);
  CHECK(r.body.anim == 0x15);  // PF102 (the reeling clip repeats)

  // FightingFinishNotify caught: state 8 shows the fish (0x1E / 0x1F).
  r.a.finish(true);
  r.frames(2);
  CHECK(r.a.state() == ob::OtherAvatar::kCaught);
  CHECK((r.body.anim == 0x1E || r.body.anim == 0x1F));
  // FishingReadyNotify: back to seated, CA001.
  r.a.ready();
  r.frames(1);
  CHECK(r.a.state() == ob::OtherAvatar::kSeated);
  CHECK(r.body.anim == 6);
}

TEST_CASE("l6c: a missed strike and a lost fight return to seated", "[l6c]") {
  Rig r;
  r.frames(1);
  r.a.sit_on_chair(chair_at(12.0f, 14.0f));
  r.a.set_step(6);
  r.a.ready();
  r.frames(80);
  r.a.set_cork({12.0f, -0.2f, 24.0f});
  r.a.motion(8, 0);
  r.frames(80);
  r.a.bite();
  r.frames(80);
  r.a.strike(0);
  r.frames(70);
  CHECK(r.body.anim == 0x13);  // missed
  CHECK_FALSE(r.body.line);
  r.frames(70);
  CHECK(r.a.state() == ob::OtherAvatar::kSeated);

  // Motion 0x11 (reeled in without a bite) in state 3: back to seated.
  r.a.motion(8, 0);
  r.frames(5);
  r.a.motion(0x11, 0);
  CHECK_FALSE(r.body.line);
  r.frames(2);
  CHECK(r.a.state() == ob::OtherAvatar::kSeated);

  // Lost fight: clip 0x1A, state 2, then CA001.
  r.a.motion(8, 0);
  r.frames(80);
  r.a.bite();
  r.frames(80);
  r.a.strike(1);
  r.frames(150);
  REQUIRE(r.a.state() == ob::OtherAvatar::kFight);
  r.a.finish(false);
  CHECK(r.body.anim == 0x1A);
  r.frames(2);
  CHECK(r.a.state() == ob::OtherAvatar::kSeated);
  r.frames(70);
  CHECK(r.body.anim == 6);
}

TEST_CASE("l6c: RiseChairNotify stands the avatar at the chair turned by pi (0x4412A0)", "[l6c]") {
  Rig r;
  r.frames(1);
  r.a.sit_on_chair(chair_at(12.0f, 14.0f));
  r.a.set_step(6);
  r.a.ready();
  r.frames(80);
  r.a.rise(chair_at(12.0f, 14.0f));
  r.frames(1);
  CHECK(r.a.state() == ob::OtherAvatar::kStand);
  CHECK_FALSE(r.a.seated());
  CHECK_FALSE(r.body.fishing);
  CHECK(r.body.bag);
  CHECK(r.a.position().x == Approx(12.0f));
  CHECK(r.a.forward().z == Approx(1.0f).margin(1e-3));
}

TEST_CASE("l6c: the cork landing frames of 0x7C36A4", "[l6c]") {
  CHECK(ob::OtherAvatar::landing_frame(0, 0) == 180.0f);
  CHECK(ob::OtherAvatar::landing_frame(1, 1) == 764.0f);
  CHECK(ob::OtherAvatar::landing_frame(2, 2) == 200.0f);
  CHECK(ob::OtherAvatar::landing_frame(3, 1) == 160.0f);
}
