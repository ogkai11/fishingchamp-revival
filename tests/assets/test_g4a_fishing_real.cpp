// G4a on the REAL install (label "assets"): the fishing visuals' evidence and GCORE driven by the
// real clip ranges instead of the A-GC-02 stand-ins.
//   * g4a.cast_frame: in the clips played after the cork landed (PB001, PA001..PA005) the FL rod's
//     Dum_cork x the body's Dum_Bag and the rod root x Dum_Rod do not move: those clips are authored
//     in the cast frame, the cork 8 units ahead (the cast distance).
//   * g4a.real_clip_fsm: FishingCore with an AnimationPort over the real C01 body clips
//     (C01_0001.i3d via the name table) and the real cork clips (Cork_Ani_000.i3d):
//     ready -> cast (style 2, PC002) -> landing at frame 190 -> PB001 float -> bite ->
//     strike in the cork window -> S5 -> S6, with run 5's message order and its 1.13 s hook delay.
//   * g4a.helpers: aim frame / cursor point / turn-to-cork / CKWAVE (O1 run 5 numbers).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <variant>
#include <vector>

#include "engine/assets/i3d.h"
#include "engine/assets/i3d_anim.h"
#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "fl_data/game_data.h"
#include "fl_objects/avatar_model_mng.h"
#include "fl_objects/fishing/anim_port.h"
#include "fl_objects/fishing/fishing_core.h"
#include "fl_objects/fishing/fishing_tables.h"
#include "fl_objects/fishing_visuals.h"
#include "../unit/fishing_harness.h"

using namespace fc;
using Catch::Approx;

namespace {

struct Data {
  assets::Vfs vfs;
  data::GameData game;
};

const Data& g4a_data() {
  static Data d;
  static bool loaded = false;
  if (!loaded) {
    std::string error;
    REQUIRE(d.vfs.mount(config::resolve_game_dir(std::nullopt, paths::exe_dir()).path, error));
    data::LoadLog log;
    REQUIRE(data::load_game_data(d.vfs, d.game, log));
    loaded = true;
  }
  return d;
}

assets::i3d::Model load_model(const std::string& rel) {
  std::vector<std::uint8_t> bytes;
  std::string error;
  REQUIRE(g4a_data().vfs.read_loose(rel, bytes, error));
  assets::i3d::Model m;
  REQUIRE(assets::i3d::parse_i3d(bytes, m, error));
  return m;
}

const assets::i3d::Clip* find_clip(const assets::i3d::Model& m, const std::string& name) {
  for (const auto& c : m.clips) {
    if (c.name == name) return &c;
  }
  return nullptr;
}

int node_id(const assets::i3d::Model& m, const std::string& name) {
  for (const auto& n : m.nodes) {
    if (n.name == name) return static_cast<int>(n.id);
  }
  return -1;
}

struct P3 {
  float x = 0, y = 0, z = 0;
};
P3 pos(const assets::Mat4& m) { return {m.m[3][0], m.m[3][1], m.m[3][2]}; }

// An AnimationPort over real clips (frame time = advance_clip).
class RealClips final : public fishing::AnimationPort {
 public:
  RealClips(const assets::i3d::Model& body, const assets::i3d::Model& cork) : body_(body), cork_m_(cork) {}
  void advance(float dt) {
    const float f = dt * assets::i3d::kFramesPerSecond;
    if (a_) at_ = assets::i3d::advance_clip(*a_, at_, f, a_loop_);
    if (c_) ct_ = assets::i3d::advance_clip(*c_, ct_, f, c_loop_);
  }
  void play_avatar(int id, bool loop) override {
    a_ = find_clip(body_, objects::kAnimationNames.at(static_cast<std::size_t>(id)));
    a_loop_ = loop;
    if (a_) at_ = assets::i3d::start_clip(*a_);
    else at_ = {};
  }
  bool avatar_playing() const override { return a_ && at_.playing; }
  float avatar_frame() const override { return at_.frame; }
  bool play_cork(const std::string& clip, bool loop) override {
    c_ = nullptr;
    for (const auto& c : cork_m_.clips) {
      if (_stricmp(c.name.c_str(), clip.c_str()) == 0) c_ = &c;
    }
    c_loop_ = loop;
    if (c_) ct_ = assets::i3d::start_clip(*c_);
    return c_ != nullptr;
  }
  bool cork_has_clip() const override { return c_ != nullptr; }
  bool cork_playing() const override { return c_ && ct_.playing; }
  float cork_frame() const override { return ct_.frame; }

 private:
  const assets::i3d::Model& body_;
  const assets::i3d::Model& cork_m_;
  const assets::i3d::Clip* a_ = nullptr;
  const assets::i3d::Clip* c_ = nullptr;
  assets::i3d::ClipTime at_, ct_;
  bool a_loop_ = false, c_loop_ = false;
};

}  // namespace

TEST_CASE("g4a.cast_frame: the post-landing clips are authored in the cast frame", "[assets][g4a]") {
  for (int c = 1; c <= 4; ++c) {
    const std::string code = "C0" + std::to_string(c);
    const auto body = load_model("Models/Character/" + code + "/" + code + "_0001.i3d");
    const auto rod = load_model("Models/Item/FishingRod/" + code + "_FB000.i3d");
    const int bag = node_id(body, "Dum_Bag"), drod = node_id(body, "Dum_Rod");
    const int cork = node_id(rod, "Dum_cork"), root = node_id(rod, "Dum_Rod02");
    REQUIRE(bag >= 0);
    REQUIRE(drod >= 0);
    REQUIRE(cork >= 0);
    REQUIRE(root >= 0);
    int checked = 0;
    for (const char* name : {"PB001", "PA001", "PA002", "PA003", "PA004"}) {
      INFO(code << " " << name);
      const auto* bc = find_clip(body, name);
      const auto* rc = find_clip(rod, name);
      if (!bc || !rc) continue;  // C03 has no PA004
      ++checked;
      std::vector<assets::Mat4> bn, rn;
      P3 first_cork{}, first_root{};
      for (int k = 0; k <= 8; ++k) {
        const float f = bc->start_frame + (bc->end_frame - bc->start_frame) * static_cast<float>(k) / 8.0f;
        assets::i3d::sample_clip(body, *bc, f, bn);
        assets::i3d::sample_clip(rod, *rc, f, rn);
        const P3 ck = pos(assets::i3d::mul(rn[static_cast<std::size_t>(cork)], bn[static_cast<std::size_t>(bag)]));
        const P3 rt = pos(assets::i3d::mul(rn[static_cast<std::size_t>(root)], bn[static_cast<std::size_t>(drod)]));
        if (k == 0) {
          first_cork = ck;
          first_root = rt;
          // 8 units straight ahead (-Z) of the cast frame, under the seat height.
          CHECK(std::fabs(ck.x) < 0.1f);
          CHECK(ck.z == Approx(-8.08f).margin(0.1f));
          CHECK(ck.y < 0.0f);
        }
        // The cork bobs by a few cm (the clips' float motion), the rod root rests: both stay put
        // while the body moves (Dum_Bag / Dum_Rod travel tens of cm in these clips).
        CHECK(std::fabs(ck.x - first_cork.x) + std::fabs(ck.y - first_cork.y) + std::fabs(ck.z - first_cork.z) < 0.25f);
        CHECK(std::fabs(rt.x - first_root.x) + std::fabs(rt.y - first_root.y) + std::fabs(rt.z - first_root.z) < 0.25f);
      }
    }
    CHECK(checked >= 4);
  }
}

TEST_CASE("g4a.real_clip_fsm: cast, land, float, bite, strike and S6 on the real clip ranges", "[assets][g4a]") {
  const auto body = load_model("Models/Character/C01/C01_0001.i3d");
  const auto cork = load_model("Models/Item/Cork/Cork_Ani_000.i3d");
  RealClips anim(body, cork);
  fishing::FishingConfig cfg;
  cfg.fish = &g4a_data().game.items.fish;
  cfg.cork = &g4a_data().game.items.cork;
  cfg.fighting = g4a_data().game.fighting;
  cfg.object_id = 1001;
  cfg.char_type = 0;
  cfg.cork_index = 1;
  fishing::FishingCore core(cfg, anim, 1);
  core.player().level = 1;
  std::vector<std::string> sent;
  std::vector<int> motions;
  float t = 0.0f;
  const float dt = 1.0f / 60.0f;
  fishing::FrameInput in;
  in.dt = dt;
  in.cursor_x = 500;
  in.cursor_y = 300;
  fishing::Events ev;
  auto drain = [&] {
    for (const auto& m : ev.messages) {
      sent.push_back(fishing::out_msg_name(m));
      if (const auto* mt = std::get_if<fishing::MsgFightingMotionTrade>(&m)) motions.push_back(mt->motion);
    }
    ev.clear();
  };
  auto frame = [&] {
    core.update(in, ev);
    anim.advance(dt);
    drain();
    in.lbutton_up = false;
    in.key_pressed.reset();
    t += dt;
  };
  auto run_until = [&](auto pred, float limit) {
    const float end = t + limit;
    while (!pred() && t < end) frame();
    return pred();
  };
  core.enter_seated(ev);
  drain();
  REQUIRE(run_until([&] { return core.anim() == fishing::tables::anim::kReady; }, 3.0f));
  // The sit clip CA001 runs frames 10..45: 35 frames = 1.17 s.
  CHECK(t == Approx(35.0f / 30.0f).margin(0.05f));
  in.cursor_x += 87;  // 87 px * 0.00305 = 0.265 rad (O1 run 5 frames2: style 2)
  frame();
  CHECK(core.aim_angle() == Approx(87 * 0.00305f).margin(1e-4f));
  in.lbutton_up = true;
  frame();
  REQUIRE(sent.back() == "ThrowCorkReq");
  core.on_throw_cork_reply(1, 12.0f, false, ev);
  drain();
  REQUIRE(run_until([&] { return core.cork_landed(); }, 10.0f));
  // Style 2 of character 0 lands at frame 190 of PC002 (10..300): (190 - 10) / 30 = 6 s.
  CHECK(anim.avatar_frame() >= 190.0f);
  CHECK(anim.avatar_frame() < 191.0f);
  REQUIRE(run_until([&] { return core.anim() == fishing::tables::anim::kCorkFloat; }, 10.0f));
  CHECK(core.state() == fishing::kCast);
  // The bite (fish 4, raw size 28.63 of O1 frames2 #42).
  core.on_bite(1001, 0, 4, 28.63f, ev);
  drain();
  REQUIRE(run_until([&] { return core.anim() == fishing::tables::anim::kBiteWait; }, 5.0f));
  // Press Space while the cork clip is inside its strike window (the scenario's /avatar/cork_window).
  REQUIRE(run_until(
      [&] {
        const auto& c = core.cork();
        const float f = anim.cork_frame();
        return c.a != 0 && c.win_min < f && f < c.win_max;
      },
      20.0f));
  in.key_pressed.set(fishing::dik::kSpace);
  frame();
  REQUIRE(sent.back() == "StrikeFishTrade");
  const float struck = t;
  REQUIRE(run_until([&] { return !sent.empty() && sent.back() == "FightingStartTrade"; }, 5.0f));
  // PA006 (strike, 518..552) = 34 frames = 1.13 s, as in O1 run 5 (StrikeFishTrade -> FightingStartTrade).
  CHECK(t - struck == Approx(34.0f / 30.0f).margin(0.05f));
  REQUIRE(run_until([&] { return core.state() == fishing::kFight; }, 3.0f));
  const std::vector<std::string> want = {"FishingReadyReq", "ThrowCorkReq", "FightingMotionTrade", "StrikeFishTrade",
                                         "FightingStartTrade"};
  std::vector<std::string> got;
  for (const auto& s : sent) {
    if (s != "FightingMotionTrade" || got.size() == 2) got.push_back(s);  // later motions are 0xD (impatience)
  }
  CHECK(got == want);
  REQUIRE(!motions.empty());
  CHECK(motions.front() == 9);  // PC002 (style 2)
}

TEST_CASE("g4a.helpers: aim frame, cursor, turn to the cork, CKWAVE", "[assets][g4a]") {
  using objects::Vec3;
  // O1 run 5: seat 0 of Pangaea at (83.79, 95.90), forward (-0.5446, -0.8387) (our G3 seat).
  render::Matrix seated;
  const float fx = -0.5446406f, fz = -0.83867f;
  seated.m[2][0] = -fx;
  seated.m[2][2] = -fz;
  seated.m[0][0] = -fz;  // row 0 = right-handed partner of row 2 (y up)
  seated.m[0][2] = fx;
  seated.m[3][0] = 83.79352f;
  seated.m[3][1] = 0.10068f;
  seated.m[3][2] = 95.89784f;
  render::Matrix f = objects::aim_frame_seated(seated);
  const Vec3 p0 = objects::aim_cursor_point(seated, f);
  CHECK(p0.x == Approx(79.436f).margin(0.01f));  // the cursor 8 ahead
  CHECK(p0.z == Approx(89.188f).margin(0.01f));
  objects::aim_frame_rotate(f, 87 * 0.00305f);
  const Vec3 p = objects::aim_cursor_point(seated, f);
  // = O1 run 5 frames2 #38 ThrowCorkReq (77.81, 90.58) within the seat's float precision.
  CHECK(p.x == Approx(77.81f).margin(0.05f));
  CHECK(p.z == Approx(90.58f).margin(0.05f));
  // Clamp: puts the cursor on the other side.
  const render::Matrix fc = objects::aim_frame_clamped(seated, -0.61f);
  const Vec3 pl = objects::aim_cursor_point(seated, fc);
  CHECK(std::hypot(pl.x - 83.79352f, pl.z - 95.89784f) == Approx(8.0f).margin(0.01f));
  // Turn to the cork: afterwards the forward points at the cast point.
  render::Matrix w = seated;
  objects::turn_to_point(w, {p.x, -0.2f, p.z});
  const Vec3 fw = objects::forward_of(w);
  const float dx = p.x - 83.79352f, dz = p.z - 95.89784f, len = std::hypot(dx, dz);
  CHECK(fw.x == Approx(dx / len).margin(1e-3f));
  CHECK(fw.z == Approx(dz / len).margin(1e-3f));
  // turns it back at 0.26 rad/s.
  float left = 87 * 0.00305f;
  for (int i = 0; i < 120; ++i) objects::turn_back_step(w, seated, 1.0f / 60.0f);
  const Vec3 fb = objects::forward_of(w);
  left -= 2.0f * 0.26f;
  CHECK(left < 0.0f);
  CHECK(fb.x == Approx(fx).margin(1e-3f));
  // CKWAVE: 10 frames at 10 fps, then done, quad at y -0.197, half size 0.37.
  objects::CkWave wave;
  wave.begin(objects::kWaveSize);
  wave.place(77.81f, 90.58f);
  CHECK(wave.quad[0].y == Approx(-0.197f));
  CHECK(wave.quad[3].x == Approx(77.81f + 0.37f));
  int ticks = 0;
  while (wave.tick(1.0f / 60.0f)) ++ticks;
  CHECK(ticks >= 59);  // frame = ftol(t * 10) reaches 10 at t = 1.0 s (float sum: 59 or 60 ticks)
  CHECK(ticks <= 60);
  CHECK(wave.done);
  CHECK(!wave.visible());
  CHECK(objects::night_hour(22.0f));
  CHECK(!objects::night_hour(12.0f));
  CHECK(objects::night_hour(5.0f));
  CHECK(!objects::night_hour(5.25f));
}
