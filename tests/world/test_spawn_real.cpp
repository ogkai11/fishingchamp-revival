// A-W2-05: the maps carry no start range (A4b), so the spawn points are world rules. Check each
// one against the REAL map: inside the terrain grid, on a walkable tile (attribute != 1, the
// click-refused value), above the water (terrain height >= -0.15, water at -0.2),
// and within a short walk of a chair.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <optional>

#include "engine/assets/flm.h"
#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "fl_main/load_map.h"
#include "world/rules.h"

namespace fa = fc::assets;

TEST_CASE("world.spawn_points_on_land", "[world][assets]") {
  fa::Vfs vfs;
  vfs.set_root(fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir()).path);
  const auto& rules = fc::world::default_rules();
  for (int i = 0; i < fa::kMapCount; ++i) {
    const auto& m = *rules.map(i);
    INFO("map " << i << " spawn " << m.spawn_x << ", " << m.spawn_z);
    fc::fl_main::LoadedMap map;
    std::string err;
    REQUIRE(fc::fl_main::load_map(vfs, i, map, err));
    const fa::FlmTerrain& t = map.flm.terrain;
    REQUIRE(m.spawn_x > 0.0f);
    REQUIRE(m.spawn_z > 0.0f);
    REQUIRE(m.spawn_x < static_cast<float>(t.grid_x));
    REQUIRE(m.spawn_z < static_cast<float>(t.grid_z));
    const float h = fa::terrain_height(t, m.spawn_x, m.spawn_z);
    CHECK(h != fa::kNoHeight);
    CHECK(h >= -0.15f);
    const int tile = static_cast<int>(m.spawn_z) * t.grid_x + static_cast<int>(m.spawn_x);
    CHECK(t.tiles[static_cast<std::size_t>(tile)].attribute() != 1);
    float nearest = 1e9f;
    for (const auto& c : map.flm.chairs) {
      nearest = std::min(nearest, std::hypot(c.position.x - m.spawn_x, c.position.z - m.spawn_z));
    }
    CHECK(nearest < 25.0f);
  }
}
