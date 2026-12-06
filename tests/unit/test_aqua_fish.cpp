// L1a: the ported aquarium fish behaviour, headless (no game files). The tank below copies the
// numbers of AQ_A01_01.AQU (1.0 x 0.4 x 0.2, fish band 0.0102..0.18, floor 0.0384) and a fish
// box like F000100_A.i3d; the real files are exercised in tests/assets/test_aqua_real.cpp.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <bit>
#include <cmath>
#include <cstring>
#include <map>
#include <vector>

#include "fl_objects/aqua/aqua_fish_mng.h"

using namespace fc;
using namespace fc::aqua;
using Catch::Matchers::WithinAbs;

namespace {

AquTankFields small_tank_fields() {
  AquTankFields f;
  f.size_x = 1.0f;
  f.size_z = 0.4f;
  f.size_y = 0.2f;
  f.fish_y_min = 0.0101675978f;
  f.fish_y_max = 0.18f;
  f.wall_count = 4;
  f.wall_mode = 0;
  f.grid_w = 2;
  f.grid_h = 2;
  f.grid_count = 4;
  f.floor_heights = {0.0384f, 0.0384f, 0.0384f, 0.0384f};
  f.cell_words = {0, 0, 0, 0};
  return f;
}

AquaFish::Spec fish_spec(AquaFishType type, float length = 20.0f) {
  AquaFish::Spec s;
  s.fish_id = 0;
  s.length_cm = length;
  s.type = type;
  s.zone = 2;
  s.speeds = {0.1f, 0.3f, 0.5f, 0.0f};  // FISH of every row
  s.box_min = {-0.1318f, -0.1309f, -0.5279f};
  s.box_max = {0.1318f, 0.1433f, 0.4611f};
  return s;
}

struct World {
  AquaTank tank;
  MsvcRand rng;
  std::uint32_t ms = 1000;
  AquaEnv env;
  std::vector<std::string> log;
  explicit World(std::uint32_t seed, const AquTankFields& f = small_tank_fields()) : rng(seed) {
    REQUIRE(tank.init(f));
    env.tank = &tank;
    env.rng = &rng;
    env.time_ms = [this] { return ms; };
    env.log = [this](int line, const std::string& t) { log.push_back(std::to_string(line) + ": " + t); };
  }
};

void append_u32(std::vector<std::uint8_t>& b, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
void append_f32(std::vector<std::uint8_t>& b, float v) { append_u32(b, std::bit_cast<std::uint32_t>(v)); }
void append_zeros(std::vector<std::uint8_t>& b, std::size_t n) { b.insert(b.end(), n, 0); }

}  // namespace

// ---------------------------------------------------------------------------- engine math

TEST_CASE("unit.aqua.math_bezier_and_tangent", "[unit]") {
  const Vec3 p[4] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 2}};
  const Vec3 a = bezier_point(p, 0.0f, 3);
  CHECK(a.x == 0.0f);
  CHECK(a.y == 0.0f);
  const Vec3 b = bezier_point(p, 1.0f, 3);
  CHECK(b.z == 2.0f);
  // B(1/2) = (P0 + 3 P1 + 3 P2 + P3) / 8 (binomials 1 3 3 1).
  const Vec3 m = bezier_point(p, 0.5f, 3);
  CHECK_THAT(m.x, WithinAbs(0.75, 1e-6));
  CHECK_THAT(m.y, WithinAbs(0.5, 1e-6));
  CHECK_THAT(m.z, WithinAbs(0.25, 1e-6));
  // at t = 0: direction P1 - P0.
  const Vec3 t0 = bezier_tangent(p, 0.0f);
  CHECK_THAT(t0.x, WithinAbs(1.0, 1e-6));
  CHECK_THAT(length(t0), WithinAbs(1.0, 1e-6));
  // At t = 1: direction P3 - P2.
  const Vec3 t1 = bezier_tangent(p, 1.0f);
  CHECK_THAT(t1.z, WithinAbs(2.0 / std::sqrt(5.0), 1e-6));
}

TEST_CASE("unit.aqua.math_own_axis_rotation_and_quaternions", "[unit]") {
  // a positive angle about the own up axis turns forward towards +x (= D3DX RotY).
  Mat4 m = Mat4::identity();
  m.set_translation({1, 2, 3});
  m.rotate_about_own_axis(1, 0.5f);
  CHECK_THAT(m.forward().x, WithinAbs(std::sin(0.5), 1e-6));
  CHECK_THAT(m.forward().z, WithinAbs(std::cos(0.5), 1e-6));
  CHECK_THAT(m.right().x, WithinAbs(std::cos(0.5), 1e-6));
  CHECK_THAT(m.up().y, WithinAbs(1.0, 1e-6));
  CHECK(m.translation().y == 2.0f);
  // post_rotate_y matches it on the identity.
  Mat4 r = Mat4::identity();
  r.post_rotate_y(0.5f);
  CHECK_THAT(r.forward().x, WithinAbs(std::sin(0.5), 1e-6));
  // 0x4000 units = a quarter turn; the engine's matrix is the transpose of
  // D3DX, so a +90 degree quaternion about y maps +z onto -x.
  const Mat4 q = Mat4::from_quat(quat_axis_angle_u16({0, 1, 0}, 0x4000));
  const Vec3 z = transform_coord({0, 0, 1}, q);
  CHECK_THAT(z.x, WithinAbs(-1.0, 1e-6));
  CHECK_THAT(z.z, WithinAbs(0.0, 1e-6));
  // belly up: 180 degrees about x flips up.
  Mat4 b = Mat4::identity();
  b.post_rotate_x_degrees(180);
  CHECK_THAT(b.up().y, WithinAbs(-1.0, 1e-6));
}

TEST_CASE("unit.aqua.math_intersections", "[unit]") {
  Vec3 hit;
  float s = 0;
  // ray from the origin along +x against the segment x = 2, z in [-1, 1].
  REQUIRE(ray_segment_xz({0, 5, 0}, {1, 0, 0}, {2, 0, -1}, {2, 0, 1}, &hit, &s));
  CHECK(hit.x == 2.0f);
  CHECK(s == 0.5f);
  CHECK_FALSE(ray_segment_xz({0, 0, 0}, {-1, 0, 0}, {2, 0, -1}, {2, 0, 1}, &hit, &s));  // behind
  CHECK_FALSE(ray_segment_xz({0, 0, 0}, {0, 0, 1}, {2, 0, -1}, {2, 0, 1}, &hit, &s));   // parallel
  const Plane top{0, 1, 0, -0.18f};
  CHECK(ray_plane({0, 0, 0}, {0, 1, 0}, top, &hit, nullptr) == 1);
  CHECK_THAT(hit.y, WithinAbs(0.18, 1e-7));
  CHECK(ray_plane({0, 0, 0}, {0, -1, 0}, top, &hit, nullptr) == 0);
  CHECK(ray_plane({0, 0, 0}, {1, 0, 0}, top, &hit, nullptr) == -1);
  CHECK(side_of_ray_xz({0, 0, 0}, {0, 0, 1}, {1, 0, 1}) == 1);
  CHECK(side_of_ray_xz({0, 0, 0}, {0, 0, 1}, {-1, 0, 1}) == -1);
  CHECK(side_of_ray_xz({0, 0, 0}, {0, 0, 1}, {0, 0, 5}) == 0);
}

// ---------------------------------------------------------------------------- tank (FLAquaForm)

TEST_CASE("unit.aqua.tank_walls_point_out_and_floor_grid", "[unit]") {
  World w(1);
  const auto& c = w.tank.corners();
  REQUIRE(c.size() == 4);
  CHECK(c[0].x == -0.5f);  // (-hx, hz), (hx, hz), (hx, -hz), (-hx, -hz)
  CHECK(c[0].z == 0.2f);
  CHECK(c[2].z == -0.2f);
  const auto& p = w.tank.wall_planes();
  REQUIRE(p.size() == 4);
  // Wall i runs from corner (n-i)%n to corner n-1-i: -x, -z, +x, +z walls, normals out.
  CHECK(p[0].a == -1.0f);
  CHECK_THAT(p[0].d, WithinAbs(-0.5, 1e-7));
  CHECK(p[1].c == -1.0f);
  CHECK(p[2].a == 1.0f);
  CHECK(p[3].c == 1.0f);
  CHECK(w.tank.inside_walls({0.49f, 0.1f, 0.19f}));
  CHECK_FALSE(w.tank.inside_walls({0.51f, 0.1f, 0.0f}));
  // idx = (floor(z) + h/2) * w + floor(x) + w/2; outside -> -1.
  CHECK(w.tank.grid_index(-0.3f, -0.1f) == 0);
  CHECK(w.tank.grid_index(0.3f, 0.1f) == 3);
  CHECK(w.tank.floor_height_at({0.3f, 0, 0.1f}) == 0.0384f);
  CHECK(w.tank.floor_height_at({0.3f, 0, 1.5f}) == -1.0f);
  // Hexagon and the builders that are not ported.
  AquTankFields hex = small_tank_fields();
  hex.size_x = 25.0f;
  hex.size_z = 18.0f;
  hex.wall_count = 6;
  AquaTank t6;
  REQUIRE(t6.init(hex));
  CHECK(t6.corners()[1].x == 6.25f);
  CHECK(t6.corners()[3].z == -9.0f);
  for (const Plane& pl : t6.wall_planes()) CHECK(pl.distance({0, 1, 0}) < 0.0f);
  hex.wall_count = 5;
  std::string err;
  CHECK_FALSE(t6.init(hex, &err));
  hex.wall_count = 4;
  hex.size_y = 0.0f;
  CHECK_FALSE(t6.init(hex, &err));
  CHECK(err == "Uninitialized Aquarium Size!");
}

TEST_CASE("unit.aqua.aqu_reader_layout", "[unit]") {
  // A minimal scene in the read order.
  std::vector<std::uint8_t> b;
  append_u32(b, 1);
  append_zeros(b, 0x24);  // one light
  for (float v : {2.0f, 0.8f, 0.42f, -0.002f, 0.38f}) append_f32(b, v);
  append_u32(b, 4);  // walls
  append_u32(b, 0);  // mode
  append_zeros(b, 24 + 256 + 4 + 256 + 4 + 5 * 256);
  append_u32(b, 1);  // one object
  append_zeros(b, 256 + 0x44 + 4);
  append_u32(b, 4);  // grid count
  append_u32(b, 2);
  append_u32(b, 2);
  for (int i = 0; i < 4; ++i) {
    append_f32(b, 0.0873f);
    append_u32(b, 0);
  }
  append_u32(b, 0);  // particles
  append_u32(b, 0);  // lamps
  AquTankFields f;
  std::string err;
  REQUIRE(read_aqu_tank(b, f, &err));
  CHECK(f.size_x == 2.0f);
  CHECK(f.fish_y_max == 0.38f);
  CHECK(f.wall_count == 4);
  CHECK(f.floor_heights[3] == 0.0873f);
  CHECK(f.object_count == 1);
  b.push_back(0);
  CHECK_FALSE(read_aqu_tank(b, f, &err));
  CHECK(err == "1 trailing bytes");
}

// ---------------------------------------------------------------------------- fish

TEST_CASE("unit.aqua.motion_table_draw", "[unit]") {
  // motion i when bound[i] <= rand() % 23 < bound[i + 1]; type 0 draws motion 0 for
  // 0..15 and never 7 (bound 23..24 needs rand % 23 == 23).
  for (int type = 0; type < 8; ++type) {
    std::map<int, int> hits;
    for (int r = 0; r < 23; ++r) {
      int m = -1;
      for (int i = 0; i < 0xE; ++i) {
        const int lo = i == 0 ? 0 : kAquaMotionTable[type][i];
        if (lo <= r && r < kAquaMotionTable[type][i + 1]) {
          m = i;
          break;
        }
      }
      REQUIRE(m >= 0);
      REQUIRE(m <= 7);
      ++hits[m];
    }
    int total = 0;
    for (auto& [m, n] : hits) total += n;
    CHECK(total == 23);
  }
  CHECK(kAquaMotionTable[0][1] == 16);
  // Only type 3 keeps a drawn 3: every other type swims a curve instead.
  World w(7);
  AquaFishMng mng;
  AquaFish& f = mng.add_fish(fish_spec(AquaFishType::kC), w.env);
  for (int i = 0; i < 2000; ++i) {
    f.choose_next_motion(w.env);
    CHECK(f.motion != 3);
  }
}

TEST_CASE("unit.aqua.setup_places_fish_like_0x4437E0", "[unit]") {
  World w(1);
  AquaFishMng mng;
  AquaFish& f = mng.add_fish(fish_spec(AquaFishType::kH, 20.0f), w.env);
  CHECK_THAT(f.model.radius, WithinAbs(0.1, 1e-7));      // length * 0.005
  CHECK_THAT(f.scale_factor, WithinAbs(0.2, 1e-7));      // length * 0.01
  CHECK(f.motion == 3);
  CHECK(f.y_min == w.tank.fish_y_min());                 // zone 2
  CHECK(f.y_max == w.tank.fish_y_max());
  CHECK_THAT(f.height, WithinAbs((0.1433 + 0.1309) * 0.2, 1e-6));
  const Vec3 p = f.pose.translation();
  CHECK(std::abs(p.x) <= 0.5f - (0.4611f + 0.5279f) * 0.2f);
  CHECK(p.y >= 0.0384f + f.height * 0.5f - 1e-6f);
  CHECK(p.y <= f.y_max - f.height * 0.5f + 1e-6f);
  CHECK(f.model.anim_clip == 1);
  // Zones 0 and 1: upper and lower bands.
  AquaFish::Spec s = fish_spec(AquaFishType::kC);
  s.zone = 0;
  AquaFish& top = mng.add_fish(s, w.env);
  const double half = (0.18 - 0.0101675978) * 0.5;
  CHECK_THAT(top.y_min, WithinAbs(0.18 - half - half * 0.3, 1e-6));
  s.zone = 1;
  AquaFish& low = mng.add_fish(s, w.env);
  CHECK_THAT(low.y_max, WithinAbs(0.0101675978 + half + half * 0.3, 1e-6));
  CHECK(low.zone_flag == 1);
}

TEST_CASE("unit.aqua.fish_stay_in_tank_10000_seeded_steps", "[unit]") {
  for (std::uint32_t seed : {1u, 42u, 20070601u}) {
    World w(seed);
    AquaFishMng mng;
    for (int t = 0; t < 8; ++t) mng.add_fish(fish_spec(static_cast<AquaFishType>(t), 18.0f + t), w.env);
    float worst_wall = -1.0f, worst_top = -1.0f, lowest = 1.0f;
    std::map<int, int> motions_seen;
    for (int i = 0; i < 10000; ++i) {
      w.ms += 17;
      mng.update(1.0f / 60.0f, w.env);
      for (std::size_t k = 0; k < mng.size(); ++k) {
        const AquaFish& f = mng.fish(k);
        const Vec3 p = f.pose.translation();
        for (const Plane& pl : w.tank.wall_planes()) worst_wall = std::max(worst_wall, pl.distance(p));
        worst_top = std::max(worst_top, p.y - f.y_max);
        lowest = std::min(lowest, p.y - f.y_min);
        ++motions_seen[f.motion];
      }
    }
    WARN("seed " << seed << ": 8 fish x 10000 steps, max wall distance " << worst_wall << ", max above top "
                 << worst_top << ", min above bottom " << lowest << ", motions finished "
                 << mng.stats().motions_finished << ", wall hits " << mng.stats().wall_hits << ", floor hits "
                 << mng.stats().floor_hits << ", distinct motions " << motions_seen.size());
    CHECK(worst_wall <= 0.0f);  // every centre stays inside the four walls
    CHECK(worst_top <= 0.0f);   // and below the fish band's top
    CHECK(lowest >= 0.0f);      // and above its bottom
    CHECK(mng.stats().motions_finished > 0);
    CHECK(motions_seen.size() >= 8);  // most of the 12 motions are exercised
  }
}

TEST_CASE("unit.aqua.deterministic_for_a_seed", "[unit]") {
  auto run = [](std::uint32_t seed) {
    World w(seed);
    AquaFishMng mng;
    for (int t = 0; t < 8; ++t) mng.add_fish(fish_spec(static_cast<AquaFishType>(t)), w.env);
    for (int i = 0; i < 3000; ++i) mng.update(1.0f / 60.0f, w.env);
    std::vector<float> out;
    for (std::size_t k = 0; k < mng.size(); ++k)
      for (float v : mng.fish(k).pose.m) out.push_back(v);
    out.push_back(static_cast<float>(w.rng.state()));
    return out;
  };
  const auto a = run(5), b = run(5), c = run(6);
  CHECK(std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);
  CHECK(a != c);
}

TEST_CASE("unit.aqua.wall_hit_flees_to_the_farthest_wall_midpoint", "[unit]") {
  World w(3);
  AquaFishMng mng;
  AquaFish& f = mng.add_fish(fish_spec(AquaFishType::kC), w.env);
  // Put the fish at the +x wall, heading +x, in motion 1 towards a point beyond it.
  Mat4 m = Mat4::identity();
  m.post_rotate_y(1.5707964f);
  m.set_translation({0.45f, 0.1f, 0.0f});
  f.model.transform = f.pose = f.preview = m;
  f.start_motion(1);
  f.motion_ready = 1;
  f.line_dir = {1, 0, 0};
  f.line_target = {2, 0.1f, 0};
  mng.update(1.0f / 60.0f, w.env);
  CHECK(mng.stats().wall_hits == 1);
  CHECK(f.motion == 8);
  CHECK(f.fleeing == 1);
  CHECK(f.floor_check == 0);
  // the farthest wall midpoint from (0.45, 0) is the -x wall's (-0.5, 0), at mid band.
  CHECK(f.target.x == -0.5f);
  CHECK(f.target.z == 0.0f);
  CHECK_THAT(f.target.y, WithinAbs((0.18 + 0.0101675978) * 0.5, 1e-7));
  // Motion 8 moves 0.02 * dt towards it.
  const float x0 = f.pose.translation().x;
  mng.update(1.0f / 60.0f, w.env);
  CHECK(f.pose.translation().x < x0);
  // Clear of the wall: starts the turn (motion 7) and clears the flags.
  f.fleeing = 1;
  Mat4 c = Mat4::identity();
  c.set_translation({0.0f, 0.1f, 0.0f});
  f.model.transform = f.pose = f.preview = c;
  CHECK(f.after_clear_check(w.env) == 6);
  CHECK(f.motion == 7);
  CHECK(f.fleeing == 0);
}

TEST_CASE("unit.aqua.circle_step_angle_units", "[unit]") {
  World w(9);
  AquaFishMng mng;
  AquaFish& f = mng.add_fish(fish_spec(AquaFishType::kT), w.env);
  REQUIRE(f.motion == 5);  // T starts circling
  Mat4 m = Mat4::identity();
  m.set_translation({0.0f, 0.1f, 0.0f});
  f.model.transform = f.pose = m;
  f.turn_dir = 1;
  f.motion_ready = 0;
  const float dt = 1.0f / 60.0f;
  REQUIRE(f.run_motion(5, dt, true, w.env) == 1);
  // radius = 2 * model radius; angle = ftol(dt * speed / r * 32768 / pi).
  CHECK_THAT(f.circle_radius, WithinAbs(0.2, 1e-7));
  const int want = static_cast<int>(static_cast<double>(dt * 0.1f / 0.2f * 32768.0f) * 0.3183098861837907);
  CHECK(f.angle_done == want);
  // The centre is to the right (turn_dir 1): the fish moved along a circle of radius 0.2 around
  // (0.2, 0.1, 0) and now faces along the tangent.
  const Vec3 p = f.pose.translation();
  CHECK_THAT(distance(p, {0.2f, 0.1f, 0.0f}), WithinAbs(0.2, 1e-5));
  CHECK(p.z > 0.0f);
}

TEST_CASE("unit.aqua.floor_reactions", "[unit]") {
  World w(11);
  AquaFishMng mng;
  AquaFish& f = mng.add_fish(fish_spec(AquaFishType::kC), w.env);
  Mat4 m = Mat4::identity();
  f.model.transform = m;
  f.model.world_box = {{-0.1f, 0.0f, -0.1f}, {0.1f, 0.05f, 0.1f}};
  // corner (xmin, zmin) down while heading into it (-x, -z): half circle (6).
  f.corner_down = {1, 0, 0, 0};
  f.floor_corners = 1;
  Mat4 into = Mat4::identity();
  into.post_rotate_y(3.14159265f + 0.785398f);  // forward (-0.707, 0, -0.707)
  f.model.transform = into;
  REQUIRE(f.on_floor(w.env) == 1);
  CHECK(f.motion == 6);
  // Heading away (+z): circle (5) around the side the corner lies on (<= 0 -> 1).
  f.model.transform = Mat4::identity();
  REQUIRE(f.on_floor(w.env) == 1);
  CHECK(f.motion == 5);
  CHECK(f.turn_dir == (side_of_ray_xz({0, 0, 0}, {0, 0, 1}, {-0.1f, 0, -0.1f}) <= 0 ? 1 : 0));
  // the whole x-min side down, heading -x: half circle.
  f.corner_down = {1, 0, 1, 0};
  f.floor_corners = 2;
  Mat4 west = Mat4::identity();
  west.post_rotate_y(-1.5707964f);
  f.model.transform = west;
  REQUIRE(f.on_floor(w.env) == 1);
  CHECK(f.motion == 6);
}

TEST_CASE("unit.aqua.escape_cell_keeps_the_last_cell_quirk", "[unit]") {
  // with 3+ corners down: the 2x2 floor is flat, the fish sits in cell 0
  // at (-0.3, -0.1). Valid neighbours: k = 2 (cell 2, |d|^2 = 0.4) and k = 3 (cell 1, 0.8),
  // both "same height". The fish is too tall to rise (box height 0.5 > 0.18 - 0.0384), so it
  // swims to a cell (motion 11): the nearest cell is remembered but the target is
  // the centre of the LAST cell of the list (after the loop, A-L1-11): cell 1.
  World w(13);
  AquaFishMng mng;
  AquaFish& g = mng.add_fish(fish_spec(AquaFishType::kC), w.env);
  g.aabb = {{-0.05f, 0.0f, -0.05f}, {0.05f, 0.5f, 0.05f}};
  g.pose.set_translation({-0.3f, 0.1f, -0.1f});
  g.floor_corners = 3;
  g.last_cell = -1;
  REQUIRE(g.on_floor(w.env) == 1);
  CHECK(g.cells[0].valid == 0);  // cur - w < 0
  CHECK(g.cells[1].valid == 0);  // cur % w == 0
  CHECK(g.cells[2].valid == 1);
  CHECK(g.cells[2].compare == 1);
  CHECK_THAT(g.cells[2].dist_sq, WithinAbs(0.4, 1e-6));
  CHECK(g.motion == 11);
  CHECK(g.last_cell == 2);
  CHECK(g.target.x == 0.5f);   // cell 1 centre: (1 % 2) + 0.5 - 1
  CHECK(g.target.z == -0.5f);  // (1 / 2) + 0.5 - 1
  CHECK(g.target.y == 0.1f);
  // The same cell again is refused (it is the last escape cell): then the higher cells are
  // tried, none exist, and the fish is put back at a random place with motion 0.
  g.pose.set_translation({-0.3f, 0.1f, -0.1f});
  g.motion = 11;
  REQUIRE(g.on_floor(w.env) == 1);
  CHECK(g.motion == 0);
  CHECK(g.escape_failures == 1);
  REQUIRE(!w.log.empty());
  CHECK(w.log.back() == "1493: Couldn't Find Escape Way");
}

TEST_CASE("unit.aqua.dead_fish_floats_belly_up", "[unit]") {
  World w(17);
  AquaFishMng mng;
  AquaFish::Spec s = fish_spec(AquaFishType::kC);
  s.dead = true;
  AquaFish& f = mng.add_fish(s, w.env);
  const Mat4 placed = f.model.transform;
  mng.update(1.0f / 60.0f, w.env);  // first frame: belly up at the water line
  CHECK(f.dead_timer == w.ms);
  CHECK(f.pose.translation().y == w.tank.fish_y_max());
  CHECK_THAT(f.pose.up().y, WithinAbs(-placed.up().y, 1e-6));
  // every >= 50 ms the velocity changes by 1e-5; it sinks until y < y max - 0.01,
  // then rises until y > y max.
  float y = w.tank.fish_y_max(), v = 0.0f;
  bool rising = false;
  int turns = 0;
  for (int i = 0; i < 400; ++i) {
    w.ms += 50;
    mng.update(0.05f, w.env);
    if (!rising) {
      v = v - std::bit_cast<float>(0x3727C5ACu);
      y = v + y;
      if (!(w.tank.fish_y_max() - std::bit_cast<float>(0x3C23D70Au) <= y)) {
        v = 0.0f;
        rising = true;
        ++turns;
      }
    } else {
      v = v + std::bit_cast<float>(0x3727C5ACu);
      y = v + y;
      if (w.tank.fish_y_max() < y) {
        v = 0.0f;
        rising = false;
        ++turns;
      }
    }
    REQUIRE(f.pose.translation().y == y);
    REQUIRE(f.dead_velocity == v);
  }
  CHECK(turns >= 2);
  CHECK(f.model.transform.translation().y == placed.translation().y);  // the model is not moved
  CHECK(f.motion == 0);  // the motions do not run for a dead fish
}
