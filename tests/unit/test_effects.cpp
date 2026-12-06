// A6 unit tests: the PTC / I2E / AQU / REF readers on hand-built files, and the ported
// LeParticle / LeParticleSys update math (fl_sfx/core). No game files needed.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "engine/assets/aqu.h"
#include "engine/assets/i2e.h"
#include "engine/assets/ptc.h"
#include "engine/assets/ref.h"
#include "engine/core/msvc_rand.h"
#include "fl_sfx/core/particle_system.h"

using namespace fc::assets;
using fc::sfx::EmitterKind;
using fc::sfx::Particle;
using fc::sfx::ParticleSystem;
using Catch::Approx;

namespace {

struct Writer {
  std::vector<std::uint8_t> b;
  template <class T>
  Writer& put(T v) {
    const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
    b.insert(b.end(), p, p + sizeof(T));
    return *this;
  }
  Writer& name(const std::string& s, std::size_t n) {
    std::vector<std::uint8_t> raw(n, 0xCC);  // the shipped files carry 0xCC stack fill after NUL
    std::memcpy(raw.data(), s.data(), s.size());
    raw[s.size()] = 0;
    b.insert(b.end(), raw.begin(), raw.end());
    return *this;
  }
};

// A kExe PTC with every field distinct, in the reader's order.
Writer make_ptc(bool legacy, std::int32_t colors) {
  Writer w;
  w.put<std::uint32_t>(3);                                        // type
  if (!legacy) {
    for (float f : {-1.f, -2.f, -3.f, 1.f, 2.f, 3.f}) w.put(f);   // bounds
  }
  w.put<std::int32_t>(40).put<std::int32_t>(30);                  // count, spread
  for (float f : {-2.5f, 1.0f, 0.5f, 2.0f, 0.25f, 0.1f, 5.0f, 9.0f}) w.put(f);
  for (float f : {0.f, 0.5f, 0.f}) w.put(f);                      // base velocity
  w.put<std::int32_t>(1).put<std::int32_t>(2).put<std::int32_t>(3);  // wobble, freq
  for (float f : {0.3f, 0.2f, 0.4f, 0.6f, 0.7f, 0.8f}) w.put(f);   // amp, fade, spread xz
  w.put<std::int32_t>(colors);
  for (std::int32_t i = 0; i < colors; ++i) {
    w.put<std::uint8_t>(static_cast<std::uint8_t>(10 * i)).put<std::uint8_t>(20).put<std::uint8_t>(30);
  }
  w.put<std::int32_t>(1);                                         // loop
  w.name("FightPtc_8.bmp", 256);
  return w;
}

PtcDef simple_def(std::int32_t count) {
  PtcDef d;
  d.count = count;
  d.spread_deg = 45;
  d.gravity = -1.0f;
  d.life_min = 1.0f;
  d.life_range = 0.5f;
  d.speed_min = 2.0f;
  d.speed_range = 1.0f;
  d.spread_x = 0.5f;
  d.spread_z = 0.25f;
  d.loop = 1;
  return d;
}

}  // namespace

TEST_CASE("ptc: exe layout, every field in reader order", "[unit][a6]") {
  for (std::int32_t colors : {0, 1, 5}) {
    const auto w = make_ptc(false, colors);
    REQUIRE(w.b.size() == ptc_file_size(PtcLayout::kExe, colors));
    PtcDef d;
    std::string err;
    REQUIRE(parse_ptc(w.b, d, err));
    CHECK(d.layout == PtcLayout::kExe);
    CHECK(d.bytes_consumed == w.b.size());
    CHECK(d.type == 3);
    CHECK(d.bounds_min.y == -2.f);
    CHECK(d.bounds_max.z == 3.f);
    CHECK(d.count == 40);
    CHECK(d.spread_deg == 30);
    CHECK(d.gravity == -2.5f);
    CHECK(d.life_min == 1.0f);
    CHECK(d.life_range == 0.5f);
    CHECK(d.speed_min == 2.0f);
    CHECK(d.speed_range == 0.25f);
    CHECK(d.point_size == 0.1f);
    CHECK(d.duration == 5.0f);
    CHECK(d.unused_48 == 9.0f);
    CHECK(d.base_velocity.y == 0.5f);
    CHECK(d.wobble == 1);
    CHECK(d.wobble_freq_min == 2);
    CHECK(d.wobble_freq_range == 3);
    CHECK(d.wobble_amp_min == 0.3f);
    CHECK(d.wobble_amp_range == 0.2f);
    CHECK(d.fade_min == 0.4f);
    CHECK(d.fade_range == 0.6f);
    CHECK(d.spread_x == 0.7f);
    CHECK(d.spread_z == 0.8f);
    CHECK(d.color_count == colors);
    if (colors == 5) CHECK(d.colors[4].packed() == (40u | (20u << 8) | (30u << 16)));
    CHECK(d.loop == 1);
    CHECK(d.texture == "FightPtc_8.bmp");
    CHECK(d.texture_raw[20] == 0xCC);
  }
}

TEST_CASE("ptc: legacy layout (no bounds) and rejects", "[unit][a6]") {
  const auto w = make_ptc(true, 3);
  REQUIRE(w.b.size() == ptc_file_size(PtcLayout::kLegacy, 3));
  PtcDef d;
  std::string err;
  REQUIRE(parse_ptc(w.b, d, err));
  CHECK(d.layout == PtcLayout::kLegacy);
  CHECK(d.count == 40);
  CHECK(d.bounds_max.x == 0.f);
  CHECK(d.fade_range == 0.6f);
  CHECK(d.bytes_consumed == w.b.size());

  auto cut = make_ptc(false, 2).b;
  cut.pop_back();
  CHECK_FALSE(parse_ptc(cut, d, err));
  auto six = make_ptc(false, 5).b;
  std::int32_t n = 6;
  std::memcpy(six.data() + 0x74, &n, 4);
  six.insert(six.begin() + 0x78, {1, 2, 3});
  CHECK_FALSE(parse_ptc(six, d, err));  // the client has 5 key slots
  CHECK(fight_ptc_reads_texture(0));
  CHECK_FALSE(fight_ptc_reads_texture(9));
  CHECK(fight_ptc_reads_texture(13));
}

TEST_CASE("i2e: header, frames, trailer", "[unit][a6]") {
  Writer w;
  w.put(kI2eMagic).name("B0001.tga", 256);
  for (std::int32_t v : {128, 64, 512, 256, 2, 4, 4}) w.put(v);
  for (int f = 0; f < 2; ++f) {
    for (int c = 0; c < 12; ++c) w.put(static_cast<float>(c + f));
    w.put<std::int32_t>(50 + f).put(128.f).put(64.f);
    for (float u : {0.f, .25f, 0.f, .25f}) w.put(u);
    for (float v : {0.f, 0.f, .25f, .25f}) w.put(v);
    w.put<std::int32_t>(1).put<std::int32_t>(100 + f);
  }
  w.put<std::int32_t>(1).put<std::int32_t>(0);
  REQUIRE(w.b.size() == 296 + 2 * 100);
  I2eFile e;
  std::string err;
  REQUIRE(parse_i2e(w.b, e, err));
  CHECK(e.bytes_consumed == w.b.size());
  CHECK(e.texture == "B0001.tga");
  CHECK(e.frame_count == 2);
  CHECK(e.columns == 4);
  CHECK(e.rows == 4);
  CHECK(e.frames[1].corners[3].z == 12.f);
  CHECK(e.frames[1].duration_ms == 51);
  CHECK(e.frames[0].u[1] == .25f);
  CHECK(e.frames[0].v[2] == .25f);
  CHECK(e.frames[1].alpha == 101);
  CHECK(e.screen_space == 1);
  CHECK(e.loop == 0);

  auto bad = w.b;
  bad[0] = 2;
  CHECK_FALSE(parse_i2e(bad, e, err));  // the client's magic check (line 0x65)
  auto big = w.b;
  std::int32_t n = 1000;
  std::memcpy(big.data() + 4 + 256 + 16, &n, 4);
  CHECK_FALSE(parse_i2e(big, e, err));
  auto shorter = w.b;
  shorter.resize(shorter.size() - 4);
  CHECK_FALSE(parse_i2e(shorter, e, err));
}

TEST_CASE("aqu: every block in reader order", "[unit][a6]") {
  Writer w;
  w.put<std::uint32_t>(1);
  for (int i = 0; i < 9; ++i) w.put(static_cast<float>(i));
  for (float f : {1.0f, 0.4f, 0.2f, 0.01f, 0.18f}) w.put(f);
  w.put<std::int32_t>(1).put<std::int32_t>(0);                    // walls 1 -> 2 names
  for (float f : {.8f, .8f, .8f, 0.f, -1.f, 0.f}) w.put(f);
  w.name("Swater_01.itf", 256).put<std::uint32_t>(110).name("Wreflect.itf", 256).put<std::uint32_t>(130);
  w.name("AQ_ST01.tga", 256).name("AQ_ST02.tga", 256);
  w.put<std::uint32_t>(1).name("Natural\\plant.i3d", 256);
  for (int i = 0; i < 16; ++i) w.put(i % 5 == 0 ? 1.f : 0.f);
  w.put<std::uint32_t>(1).put<std::uint32_t>(38);
  w.put<std::uint32_t>(2).put<std::uint32_t>(7).put<std::uint32_t>(8);
  w.put<std::uint32_t>(1).put<std::uint32_t>(0).put<std::uint32_t>(2).put<std::uint32_t>(3);
  w.put<std::uint32_t>(1).name("AQ_A01_05_c.PTC", 256).put(1.f).put(2.f).put(3.f);
  w.put<std::uint32_t>(1).put(4.f).put(5.f).put(6.f).put<std::uint32_t>(0x40000000).name("Bulb.tga", 256);
  AquFile a;
  std::string err;
  REQUIRE(parse_aqu(w.b, a, err));
  CHECK(a.bytes_consumed == w.b.size());
  CHECK(a.views.size() == 1);
  CHECK(a.views[0].c.z == 8.f);
  CHECK(a.water_height == 0.18f);
  CHECK(a.wall_textures.size() == 2);
  CHECK(a.wall_textures[1] == "AQ_ST02.tga");
  CHECK(a.objects[0].model == "Natural\\plant.i3d");
  CHECK(a.objects[0].matrix_tag == 1);
  CHECK(a.objects[0].flags == 38);
  CHECK(a.pairs.size() == 2);
  CHECK(a.pairs[1][1] == 3);
  CHECK(a.particles[0].ptc == "AQ_A01_05_c.PTC");
  CHECK(a.particles[0].position.z == 3.f);
  CHECK(a.sprites[0].texture == "Bulb.tga");
  CHECK(a.sprites[0].size_bits == 0x40000000u);

  for (std::size_t cut : {std::size_t{3}, std::size_t{200}, w.b.size() - 1}) {
    auto s = w.b;
    s.resize(cut);
    CHECK_FALSE(parse_aqu(s, a, err));
  }
}

TEST_CASE("ref: two points, three clips, the client's count checks", "[unit][a6]") {
  Writer w;
  w.put<std::uint32_t>(2);
  w.put<std::uint32_t>(0).put<std::uint32_t>(0x6B).name("FishingRod_L", 260);
  w.put<std::uint32_t>(0).put<std::uint32_t>(0x3B).name("FishingRod_L", 260);
  w.put<std::uint32_t>(3);
  w.put<std::uint32_t>(0x44).put<std::uint32_t>(0x4C).name("PC001", 260);
  w.put<std::uint32_t>(62).put<std::uint32_t>(71).name("PC002", 260);
  w.put<std::uint32_t>(40).put<std::uint32_t>(50).name("PC003", 260);
  REQUIRE(w.b.size() == kRefFileBytes);
  RefFile r;
  std::string err;
  REQUIRE(parse_ref(w.b, r, err));
  CHECK(r.bytes_consumed == 1348);
  CHECK(r.points[1].vertex == 0x3B);
  CHECK(r.points[0].node == "FishingRod_L");
  CHECK(r.clips[0].frame_start == 68);
  CHECK(r.clips[2].clip == "PC003");
  auto bad = w.b;
  bad[0] = 3;
  CHECK_FALSE(parse_ref(bad, r, err));
  bad = w.b;
  bad[4 + 0x218] = 2;
  CHECK_FALSE(parse_ref(bad, r, err));
}

TEST_CASE("sfx: orig_ftol truncates, out of range gives 0x80000000", "[unit][a6]") {
  CHECK(fc::sfx::orig_ftol(2.9f) == 2);
  CHECK(fc::sfx::orig_ftol(-2.9f) == -2);
  CHECK(fc::sfx::orig_ftol(NAN) == INT_MIN);
  CHECK(fc::sfx::orig_ftol(3e9f) == INT_MIN);
}

TEST_CASE("sfx: LeParticle::Update life, fade, motion, wobble (0x57FF60)", "[unit][a6]") {
  Particle p;
  p.alive = 1;
  p.life = 0.1f;
  p.gravity = -2.0f;
  p.velocity = {1.0f, 0.0f, 0.0f};
  REQUIRE(p.update(0.05f, true));
  CHECK(p.age == 0.05f);
  CHECK(p.position.x == Approx(0.05f));
  CHECK(p.position.y == Approx(-2.0f * 0.5f * 0.0025f));  // g/2 dt^2
  CHECK(p.velocity.y == Approx(-0.1f));                    // v += g dt (after the move)
  // age + dt >= life with no fade: dies, age reset
  p.age = 0.09f;
  CHECK_FALSE(p.update(0.05f, true));
  CHECK(p.alive == 0);
  CHECK(p.age == 0.0f);

  // fade: colour = grey ramp with alpha 0xFF; below 10 the fade is cleared, next step dies
  Particle f;
  f.life = 0.0f;
  f.fade = 1.0f;
  REQUIRE(f.update(0.5f, false));
  CHECK(f.fade_timer == 0.5f);
  CHECK(f.color == 0xFF7F7F7Fu);  // ftol((1 - 0.5) * 255) = 127
  REQUIRE(f.update(0.49f, false));
  CHECK(f.color == 0xFF020202u);  // 255 * 0.01 = 2.55 -> 2 < 10
  CHECK(f.fade == 0.0f);
  CHECK_FALSE(f.update(0.01f, false));

  // wobble: x moves period*dt*amp, sign flips once the timer passes the period
  Particle w;
  w.life = 10.0f;
  w.wobble = 1;
  w.wobble_period = 0.1f;
  w.wobble_amp = 2.0f;
  REQUIRE(w.update(0.06f, true));
  CHECK(w.position.x == Approx(0.1f * 0.06f * 2.0f));
  REQUIRE(w.update(0.06f, true));
  CHECK(w.wobble_amp == -2.0f);
  CHECK(w.wobble_timer == 0.0f);
  // move == false (type 3): position untouched
  Particle s;
  s.life = 1.0f;
  s.velocity = {1, 1, 1};
  REQUIRE(s.update(0.5f, false));
  CHECK(s.position.x == 0.0f);
}

TEST_CASE("sfx: colour keys (0x575770 + 0x5800A0)", "[unit][a6]") {
  PtcDef d = simple_def(1);
  d.color_count = 3;
  d.colors[0] = {0, 0, 0};
  d.colors[1] = {200, 100, 50};
  d.colors[2] = {10, 20, 30};
  ParticleSystem ps(EmitterKind::kExtended);
  ps.load(d);
  ps.set_color_times(2.0f);
  CHECK(ps.color_times()[1] == 1.0f);
  CHECK(ps.color_times()[2] == 2.0f);
  Particle p;
  p.age = 0.5f;
  p.update_color(3, ps.color_times().data(), d.colors.data());
  CHECK(p.color == (100u | (50u << 8) | (25u << 16)));
  p.age = 1.5f;  // passes key 1: index 1, halfway to key 2
  p.update_color(3, ps.color_times().data(), d.colors.data());
  CHECK(p.color_index == 1);
  CHECK(p.color == (105u | (60u << 8) | (40u << 16)));
  p.age = 2.5f;  // past the last key: hold it
  p.update_color(3, ps.color_times().data(), d.colors.data());
  CHECK(p.color == d.colors[2].packed());
  CHECK(p.color_index == 1);
}

TEST_CASE("sfx: SetCount limits and the fresh particle (0x575600, 0x57FEE0)", "[unit][a6]") {
  ParticleSystem ps;
  ps.load(simple_def(5));
  CHECK(ps.count() == 5);
  CHECK(ps.particles().empty());
  CHECK_FALSE(ps.set_count(0));
  CHECK_FALSE(ps.set_count(0x201));
  REQUIRE(ps.create());
  REQUIRE(ps.particles().size() == 5);
  CHECK(ps.particles()[0].color == 0xFFFFFFFFu);
  CHECK(ps.particles()[0].alive == 0);
  REQUIRE(ps.set_count(0x200));
  CHECK(ps.count() == 0x200);
}

TEST_CASE("sfx: basic spawn stays inside the cone, speed and box (0x50F850)", "[unit][a6]") {
  ParticleSystem ps(EmitterKind::kBasic);
  ps.load(simple_def(200));
  ps.create();
  ps.set_position({1.0f, 2.0f, 3.0f});
  fc::MsvcRand rnd(7);
  ps.init_all(rnd);
  for (const auto& p : ps.particles()) {
    CHECK(p.alive == 1);
    CHECK(p.life >= 1.0f);
    CHECK(p.life <= 1.5f);
    CHECK(p.gravity == -1.0f);
    const float speed = std::sqrt(p.velocity.x * p.velocity.x + p.velocity.y * p.velocity.y +
                                  p.velocity.z * p.velocity.z);
    CHECK(speed >= 2.0f - 1e-4f);
    CHECK(speed <= 3.0f + 1e-4f);
    CHECK(p.velocity.y / speed >= std::cos(45.0f * 0.017453292f) - 1e-4f);
    CHECK(p.position.y == 2.0f);
    CHECK(std::fabs(p.position.x - 1.0f) <= 0.5f);
    CHECK(std::fabs(p.position.z - 3.0f) <= 0.25f);
  }
  // six rand() calls per particle (life, yaw, pitch, speed, x, z)
  fc::MsvcRand ref(7);
  for (int i = 0; i < 200 * 6; ++i) ref.rand();
  CHECK(rnd.state() == ref.state());
}

TEST_CASE("sfx: extended spawn draws fade + wobble, type 3, colour key 0 (0x510C10)",
          "[unit][a6]") {
  PtcDef d = simple_def(10);
  d.type = 3;
  d.fade_min = 0.5f;
  d.wobble = 1;
  d.wobble_freq_min = 2;
  d.wobble_amp_min = 0.3f;
  d.color_count = 2;
  d.colors[0] = {1, 2, 3};
  ParticleSystem ps(EmitterKind::kExtended);
  ps.load(d);
  ps.create();
  fc::MsvcRand rnd(3);
  ps.init_all(rnd);
  for (const auto& p : ps.particles()) {
    CHECK(p.fade >= 0.5f);
    CHECK(p.wobble == 1);
    CHECK(p.wobble_period == Approx(0.25f));  // 1 / (2 * 2)
    CHECK(p.wobble_amp == 0.3f);
    CHECK(p.color == d.colors[0].packed());
    CHECK(p.position.y == Approx(p.velocity.y));  // type 3: pos += vel once
  }
  fc::MsvcRand ref(3);
  for (int i = 0; i < 10 * 9; ++i) ref.rand();  // + fade + 2 wobble draws
  CHECK(rnd.state() == ref.state());
}

TEST_CASE("sfx: removal skips the shifted particle like the original loop", "[unit][a6]") {
  PtcDef d = simple_def(3);
  d.loop = 0;
  ParticleSystem ps(EmitterKind::kBasic);
  ps.load(d);
  ps.create();
  fc::MsvcRand rnd(1);
  ps.init_all(rnd);
  auto parts = ps.particles_mut();
  parts[0].life = 0.01f;
  parts[1].life = 0.01f;
  parts[2].life = 100.0f;
  ps.update(0.02f, rnd);
  // 0 dies and is removed; old 1 moves into slot 0 but i is now 1 (old 2): old 1 survives
  // this frame although its life is over, exactly like.
  CHECK(ps.count() == 2);
  CHECK(ps.particles()[0].life == 0.01f);
  ps.update(0.02f, rnd);
  CHECK(ps.count() == 1);
  CHECK(ps.particles()[0].life == 100.0f);
}

TEST_CASE("sfx: looping systems respawn, duration ends them (0x50F180)", "[unit][a6]") {
  PtcDef d = simple_def(20);
  d.duration = 1.0f;
  ParticleSystem ps(EmitterKind::kBasic);
  ps.load(d);
  ps.create();
  fc::MsvcRand rnd(5);
  ps.init_all(rnd);
  int steps = 0;
  for (;;) {
    ps.update(1.0f / 60.0f, rnd);
    if (ps.elapsed() > 1.0f) break;
    ++steps;
    REQUIRE(ps.count() == 20);  // inside the duration every dead particle respawns
  }
  for (int i = 0; i < 600; ++i) ps.update(1.0f / 60.0f, rnd);
  CHECK(ps.count() == 0);
  CHECK(steps > 55);
}

TEST_CASE("sfx: kill height (0x510E90) and the snow floor (0x511CE0)", "[unit][a6]") {
  PtcDef d = simple_def(4);
  d.spread_deg = 0;  // straight up
  d.gravity = 0;
  ParticleSystem up(EmitterKind::kExtended);
  up.load(d);
  up.create();
  up.set_kill_height(0.5f);
  fc::MsvcRand rnd(9);
  up.init_all(rnd);
  float max_y = 0;
  for (int i = 0; i < 200; ++i) {
    up.update(1.0f / 60.0f, rnd);
    for (const auto& p : up.particles()) max_y = std::max(max_y, p.position.y);
  }
  CHECK(up.count() == 4);
  CHECK(max_y < 0.5f + 3.0f / 60.0f * 2.0f);  // one step above the line at most (speed <= 3)

  PtcDef s = simple_def(4);
  s.spread_deg = 0;
  s.speed_min = -1.0f;  // falling
  s.speed_range = 0.0f;
  s.gravity = 0;
  s.life_min = 100.0f;
  ParticleSystem snow(EmitterKind::kSnow);
  snow.load(s);
  snow.create();
  snow.init_all(rnd);
  for (int i = 0; i < 30; ++i) snow.update(1.0f / 60.0f, rnd);  // y = -0.5 after 30 steps
  for (const auto& p : snow.particles()) CHECK(p.position.y >= -0.2f - 1.0f / 60.0f);
  CHECK(snow.count() == 4);
}

TEST_CASE("sfx: emitter kind by file name", "[unit][a6]") {
  CHECK(fc::sfx::emitter_kind_for("FIGHTPTC003.PTC") == EmitterKind::kBasic);
  CHECK(fc::sfx::emitter_kind_for("cooker001.ptc") == EmitterKind::kBasic);
  CHECK(fc::sfx::emitter_kind_for("SNOW.PTC") == EmitterKind::kSnow);
  CHECK(fc::sfx::emitter_kind_for("MONSTER000.PTC") == EmitterKind::kExtended);
  CHECK(fc::sfx::emitter_kind_for("AQ_A03_01_a.PTC") == EmitterKind::kExtended);
}
