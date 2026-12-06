// L1a acceptance on the real install: the 12 AQU scenes of Aquarium.IGD, the aquarium fish
// models of Models\Fishes\AquaFishes and FISH.FOB drive the ported fish behaviour headless.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <map>
#include <string>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "fl_data/item_manager.h"
#include "fl_main/procs/aquarium_scene.h"
#include "fl_objects/aqua/aqua_fish_mng.h"

using namespace fc;
using namespace fc::aqua;

namespace {

const assets::Vfs& vfs() {
  static assets::Vfs v;
  static bool done = false;
  if (!done) {
    std::string err;
    const auto dir = fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir()).path;
    INFO(err);
    REQUIRE(v.mount(dir, err));
    done = true;
  }
  return v;
}

const data::ItemManager& items() {
  static data::ItemManager m;
  static bool done = false;
  if (!done) {
    data::LoadLog log;
    REQUIRE(data::load_item_manager(vfs(), m, log));
    done = true;
  }
  return m;
}

const std::vector<std::string> kAquFiles = {"AQ_A01_01.AQU", "AQ_A01_02.AQU", "AQ_A01_03.AQU", "AQ_A01_04.AQU",
                                            "AQ_A01_05.AQU", "AQ_A02_01.AQU", "AQ_A02_02.AQU", "AQ_A02_03.AQU",
                                            "AQ_A02_04.AQU", "AQ_A02_05.AQU", "AQ_A03_01.AQU", "AQ_ST01.AQU"};

}  // namespace

TEST_CASE("assets.aqua.aqu_tanks_parse", "[assets]") {
  for (const auto& name : kAquFiles) {
    INFO(name);
    AquaTank tank;
    AquTankFields f;
    std::string err;
    REQUIRE(load_aquarium_tank(vfs(), name, tank, &f, err));
    CHECK(f.light_count == 6);
    CHECK(f.wall_mode == 0);
    CHECK(f.grid_count == f.grid_w * f.grid_h);
    CHECK(f.fish_y_min < f.fish_y_max);
    CHECK(f.fish_y_max <= f.size_y);
    CHECK(tank.wall_count() == (name == "AQ_A03_01.AQU" ? 6 : 4));
    // The floor grid covers the tank: 1x1 cells, at least size + 1 wide.
    CHECK(f.grid_w >= static_cast<int>(std::ceil(f.size_x)));
    CHECK(f.grid_h >= static_cast<int>(std::ceil(f.size_z)));
    // Every wall plane has the tank centre inside (normals point out).
    for (const Plane& p : tank.wall_planes()) CHECK(p.distance(Vec3{0.0f, 0.1f, 0.0f}) < 0.0f);
  }
  // Two spot values straight from the files.
  AquaTank t1, t3;
  AquTankFields f1, f3;
  std::string err;
  REQUIRE(load_aquarium_tank(vfs(), "AQ_A01_01.AQU", t1, &f1, err));
  CHECK(f1.size_x == 1.0f);
  CHECK_THAT(f1.size_z, Catch::Matchers::WithinAbs(0.4, 1e-6));
  CHECK_THAT(f1.fish_y_max, Catch::Matchers::WithinAbs(0.18, 1e-6));
  CHECK(f1.object_count == 5);
  REQUIRE(load_aquarium_tank(vfs(), "AQ_A03_01.AQU", t3, &f3, err));
  CHECK(f3.size_x == 25.0f);
  CHECK(f3.size_z == 18.0f);
  CHECK(f3.grid_w == 26);
  CHECK(f3.grid_h == 18);
  CHECK(f3.particle_count == 3);
  CHECK(f3.lamp_count == 1);
  // Hexagon corners: (-hx/2, hz), (hx/2, hz), (hx, 0), ...
  CHECK(t3.corners()[0].x == -6.25f);
  CHECK(t3.corners()[0].z == 9.0f);
  CHECK(t3.corners()[2].x == 12.5f);
  CHECK(t3.corners()[5].x == -12.5f);
}

TEST_CASE("assets.aqua.fish_models_and_types", "[assets]") {
  const auto& fish = items().fish;
  REQUIRE(fish.records.size() == 95);
  std::map<int, int> types;
  int boxes = 0;
  for (const auto& r : fish.records) {
    ++types[static_cast<int>(aqua_type_from_code(r.s5115))];
    CHECK(aqua_zone_from_code(r.s5116) == 2);  // every row says "E"
    const std::string file = aqua_model_file(r.mesh);
    Vec3 lo, hi;
    std::string err;
    if (aqua_model_box(vfs(), file, lo, hi, err)) {
      ++boxes;
      CHECK(hi.z - lo.z > 0.5f);  // the models are about one unit long along +z
    }
  }
  CHECK(types[0] == 81);  // "C"
  CHECK(types[2] == 1);   // "S"
  CHECK(types[3] == 3);   // "H"
  CHECK(types[4] == 7);   // "V"
  CHECK(types[5] == 3);   // "T"
  WARN(std::format("{} of 95 FISH rows have an aquarium model", boxes));
  CHECK(boxes >= 85);
}

namespace {

// The length (cm) the test gives a fish in a tank: at most 30 cm, small enough that the
// original placement loop (2 * box height <= y max - floor) can succeed.
float fitting_length(const AquaTank& tank, const Vec3& lo, const Vec3& hi) {
  float min_floor = 1e9f;
  for (float h : tank.floor_heights()) min_floor = std::min(min_floor, h);
  const float room = tank.fish_y_max() - std::max(min_floor, 0.0f);
  const float h_unit = (hi.y - lo.y) * 0.01f;  // box height per cm (scale = length * 0.01)
  return std::min(30.0f, 0.45f * room / h_unit);
}

struct SimResult {
  float worst_wall = -1e9f;      // largest wall-plane distance of a centre that started inside
  float worst_top = -1e9f;       // max of centre.y - y_max (every fish)
  float lowest = 1e9f;           // min of centre.y - y_min (every fish but a sinking type 3)
  float lowest_sinker = 1e9f;    // the same for type 3 fish in motion 3
  int started_outside = 0;       // fish put outside the wall polygon
  int left_tank = 0;             // fish that started inside and were ever outside
  long long fish_frames = 0;
  int escape_failures = 0;
  AquaFishMng::Stats stats;
  std::map<int, long long> motion_frames;
};

SimResult simulate(const std::string& aqu, const std::vector<const data::FishRecord*>& rows, std::uint32_t seed,
                   int steps) {
  AquaTank tank;
  std::string err;
  REQUIRE(load_aquarium_tank(vfs(), aqu, tank, nullptr, err));
  MsvcRand rng(seed);
  std::uint32_t clock_ms = 1000;
  AquaEnv env;
  env.tank = &tank;
  env.rng = &rng;
  env.time_ms = [&] { return clock_ms; };
  env.log = [](int, const std::string&) {};
  AquaFishMng mng;
  for (const auto* r : rows) {
    AquaFish::Spec s;
    REQUIRE(aqua_model_box(vfs(), aqua_model_file(r->mesh), s.box_min, s.box_max, err));
    s.fish_id = r->id;
    s.length_cm = fitting_length(tank, s.box_min, s.box_max);
    s.type = aqua_type_from_code(r->s5115);
    s.zone = aqua_zone_from_code(r->s5116);
    s.speeds = {r->fl5117(), r->fl5118(), r->fl5119(), 0.0f};
    mng.add_fish(s, env);
  }
  mng.number_fish();
  SimResult out;
  std::vector<bool> inside(mng.size()), left(mng.size());
  for (std::size_t k = 0; k < mng.size(); ++k) {
    inside[k] = tank.inside_walls(mng.fish(k).pose.translation());
    if (!inside[k]) ++out.started_outside;
  }
  const float dt = 1.0f / 60.0f;
  for (int i = 0; i < steps; ++i) {
    clock_ms += 17;
    mng.update(dt, env);
    for (std::size_t k = 0; k < mng.size(); ++k) {
      const AquaFish& f = mng.fish(k);
      const Vec3 p = f.pose.translation();
      if (inside[k]) {
        for (const Plane& pl : tank.wall_planes()) out.worst_wall = std::max(out.worst_wall, pl.distance(p));
        if (!tank.inside_walls(p) && !left[k]) {
          left[k] = true;
          ++out.left_tank;
        }
      }
      out.worst_top = std::max(out.worst_top, p.y - f.y_max);
      if (f.type == 3 && f.motion == 3) {
        out.lowest_sinker = std::min(out.lowest_sinker, p.y - f.y_min);
      } else {
        out.lowest = std::min(out.lowest, p.y - f.y_min);
      }
      ++out.motion_frames[f.motion];
      ++out.fish_frames;
    }
  }
  for (std::size_t k = 0; k < mng.size(); ++k) out.escape_failures += mng.fish(k).escape_failures;
  out.stats = mng.stats();
  return out;
}

}  // namespace

// PLAN L1 acceptance: fish stay inside the tank for 10,000 seeded steps. Run on every real AQU
// tank with 24 real fish (every non-"C" species + 10 "C"), three seeds, dt = 1/60 s.
// Two behaviours of the original are kept and pinned here (docs/assumptions.md):
//   * A-L1-04: places fish in the tank's bounding box. In the hexagon tank AQ_A03_01
//     that can be outside the walls; those fish flee inwards. Fish that start inside never leave.
//   * A-L1-08: a type-3 ("H") fish in motion 3 sinks until a floor or wall check stops it; the
//     wall check ignores "too low" for it, so over AQ_A03_01's floor cells that are lower than
//     the fish band it sinks below y min.
TEST_CASE("assets.aqua.fish_stay_in_real_tanks_10000_steps", "[assets]") {
  const auto& fish = items().fish;
  std::vector<const data::FishRecord*> rows;
  int c_rows = 0;
  for (const auto& r : fish.records) {
    std::string err;
    Vec3 lo, hi;
    if (!aqua_model_box(vfs(), aqua_model_file(r.mesh), lo, hi, err)) continue;
    const bool c = aqua_type_from_code(r.s5115) == AquaFishType::kC;
    if (c && c_rows >= 10) continue;
    c_rows += c ? 1 : 0;
    rows.push_back(&r);
  }
  REQUIRE(rows.size() == 24);
  for (std::uint32_t seed : {1u, 2u, 3u}) {
    for (const auto& aqu : kAquFiles) {
      INFO(aqu << " seed " << seed);
      const SimResult r = simulate(aqu, rows, seed, 10000);
      std::string motions;
      for (auto& [m, n] : r.motion_frames) motions += std::format("{}:{} ", m, n);
      WARN(std::format("{} seed {}: {} fish x 10000 steps, wall max {:.4f}, top max {:.4f}, low min {:.4f}, "
                       "sinker low {:.4f}, started outside {}, wall/high/low/floor hits {}/{}/{}/{}, "
                       "motions done {}, escapes failed {} | motion frames {}",
                       aqu, seed, rows.size(), r.worst_wall, r.worst_top, r.lowest,
                       r.lowest_sinker > 1e8f ? 0.0f : r.lowest_sinker, r.started_outside, r.stats.wall_hits,
                       r.stats.too_high, r.stats.too_low, r.stats.floor_hits, r.stats.motions_finished,
                       r.escape_failures, motions));
      CHECK(r.fish_frames == 24 * 10000);
      CHECK(r.left_tank == 0);
      CHECK(r.worst_wall <= 0.0f);
      CHECK(r.worst_top <= 0.0f);
      CHECK(r.lowest >= 0.0f);
      if (aqu != "AQ_A03_01.AQU") {
        CHECK(r.started_outside == 0);  // box tanks: the placement box is the tank
        CHECK(r.lowest_sinker >= 0.0f);
      }
      CHECK(r.stats.motions_finished > 0);
      CHECK(r.motion_frames.count(0) == 1);  // curves are swum
    }
  }
}
