// A4a + A4b acceptance on the REAL install (label "assets": fails, never skips, without the game).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "engine/assets/flm.h"
#include "engine/assets/image.h"
#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "fl_main/load_map.h"

namespace fa = fc::assets;
using fc::fl_main::LoadedMap;
using Catch::Approx;

namespace {

const fa::Vfs& vfs() {
  static fa::Vfs v;
  static bool init = false;
  if (!init) {
    v.set_root(fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir()).path);
    init = true;
  }
  return v;
}

// All 11 maps, loaded once through the LoadMap port.
const std::vector<LoadedMap>& maps() {
  static std::vector<LoadedMap> all;
  if (all.empty()) {
    all.resize(fa::kMapCount);
    for (int i = 0; i < fa::kMapCount; ++i) {
      std::string error;
      INFO("map " << i << " " << fa::kMapFiles[i]);
      const bool ok = fc::fl_main::load_map(vfs(), i, all[static_cast<std::size_t>(i)], error);
      INFO(error);
      REQUIRE(ok);
    }
  }
  return all;
}

// Independent reference for the rule: barycentric interpolation on the triangle the
// original picks (lower (v0,v1,v2) when fx + fz < 1 and z is not an integer, else (v1,v3,v2)).
double reference_height(const fa::FlmTerrain& t, double x, double z) {
  const int ix = static_cast<int>(std::floor(x)), iz = static_cast<int>(std::floor(z));
  const double fx = x - ix, fz = z - iz;
  const fa::FlmVertex* v = &t.vertices[static_cast<std::size_t>(iz * t.grid_x + ix) * 4];
  auto P = [&](int k) { return std::array<double, 3>{v[k].pos[0], v[k].pos[1], v[k].pos[2]}; };
  std::array<double, 3> a, b, c;
  if (fz != 0 && fx / (1 - fz) < 1) {
    a = P(0), b = P(1), c = P(2);
  } else {
    a = P(1), b = P(3), c = P(2);
  }
  // solve y on the plane through a, b, c
  const double e1[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
  const double e2[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
  const double n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                       e1[0] * e2[1] - e1[1] * e2[0]};
  return a[1] - (n[0] * (x - a[0]) + n[2] * (z - a[2])) / n[1];
}

}  // namespace

TEST_CASE("assets.flm.all_maps_load_completely", "[assets]") {
  std::vector<std::string> first_tags;
  std::size_t objects = 0, chairs = 0, meshes = 0, lights = 0, paths = 0;
  for (const LoadedMap& lm : maps()) {
    const fa::FlmMap& m = lm.flm;
    INFO(lm.file_name);
    CHECK(m.bytes_consumed == m.bytes_total);  // every byte read, nothing trailing
    CHECK(m.warnings.empty());                 // no unknown / unexpected chunk anywhere
    std::vector<std::string> tags;
    for (const auto& c : m.chunks) tags.push_back(std::to_string(c.tag));
    if (first_tags.empty()) first_tags = tags;
    CHECK(tags == first_tags);  // the same chunk sequence in all 11 files
    CHECK(m.file_magic == fa::kFlmMagic);
    CHECK(m.file_version == fa::kFlmVersion);
    CHECK(m.terrain.has_vertices);
    CHECK(m.terrain.has_tiles);
    CHECK(m.terrain.has_water_flags);
    CHECK(m.terrain.has_quadtree);
    objects += m.objects.size();
    chairs += m.chairs.size();
    meshes += m.height_meshes.size();
    lights += m.lights.size();
    paths += m.fish_paths.size();
  }
  CHECK(first_tags.size() == 33);
  CHECK(objects == 5564);
  CHECK(chairs == 690);
  CHECK(meshes == 498);
  CHECK(lights == 67);
  CHECK(paths == 1);
}

TEST_CASE("assets.flm.terrain_grid_and_heights", "[assets]") {
  for (const LoadedMap& lm : maps()) {
    const auto& t = lm.flm.terrain;
    INFO(lm.file_name);
    float lo = 1e9f, hi = -1e9f;
    for (const auto& v : t.vertices) {
      lo = std::min(lo, v.pos[1]);
      hi = std::max(hi, v.pos[1]);
    }
    CHECK(t.scale == 1.0f);
    if (lm.file_name == "Forest.flm") {
      CHECK(t.grid_x == 64);
      CHECK(t.grid_z == 64);
      CHECK(t.vertices.size() == 16384);  // 64 x 64 x 4
      CHECK(lo == -2.0f);
      CHECK(hi == Approx(3.86f).margin(0.005));
      CHECK(t.quadtree.size() == 5461);
    } else {
      CHECK(t.grid_x == 128);
      CHECK(t.grid_z == 128);
      CHECK(t.vertices.size() == 65536);
      CHECK(t.quadtree.size() == 21845);
    }
    // quadtree root counts every object (object slots are filled at runtime)
    CHECK(t.quadtree[0].object_count == static_cast<int>(lm.flm.objects.size()));
  }
}

TEST_CASE("assets.flm.tile_records_meaning", "[assets]") {
  for (const LoadedMap& lm : maps()) {
    const auto& t = lm.flm.terrain;
    const auto& m = lm.flm;
    INFO(lm.file_name);
    REQUIRE(t.water.size() == 1);
    const std::size_t water_quads = t.water[0].vertices.size() / 4;
    std::set<int> quads;
    std::size_t lamp_lit = 0;
    for (std::size_t i = 0; i < t.tiles.size(); ++i) {
      const auto& tile = t.tiles[i];
      // dd72 water flag <=> the tile owns a water quad (dw17); the quads are used once each
      CHECK((t.water_flags[i] != 0) == (tile.water_quad() >= 0));
      if (tile.water_quad() >= 0) {
        CHECK(static_cast<std::size_t>(tile.water_quad()) < water_quads);
        quads.insert(tile.water_quad());
      }
      CHECK(tile.drawn());
      CHECK(tile.base_itf() >= 0);
      CHECK(static_cast<std::size_t>(tile.base_itf()) < lm.tile_textures.size());
      CHECK(tile.base_variant() >= 0);
      if (static_cast<std::size_t>(tile.base_itf()) < lm.tile_textures.size()) {
        // the variant exists in that pack (ITF[dw12].base[dw13])
        CHECK(static_cast<std::size_t>(tile.base_variant()) <
              lm.tile_textures[static_cast<std::size_t>(tile.base_itf())].itf.base.size());
      }
      for (int l = 0; l < 4; ++l) {  // overlay layers: ITF[dw4+l].blend[dw8+l], until -1 / 14
        const int mask = tile.layer_mask(l);
        if (mask == -1 || mask == 14) break;
        CHECK(mask >= 0);
        CHECK(mask < 14);
        CHECK(tile.layer_itf(l) >= 0);
        CHECK(static_cast<std::size_t>(tile.layer_itf(l)) < lm.tile_textures.size());
      }
      if (tile.lamp_lit()) {
        ++lamp_lit;
        CHECK(tile.lamp_index() >= 0);
        CHECK(static_cast<std::size_t>(tile.lamp_index()) < m.lights.size());
      }
    }
    CHECK(quads.size() == water_quads);
    CHECK(lamp_lit == 25 * m.lights.size());  // 5 x 5 ground cells per lamp
    for (std::size_t l = 0; l < m.lights.size(); ++l) {
      for (const auto& cell : m.lights[l].cells) {
        REQUIRE(cell.tile >= 0);
        REQUIRE(static_cast<std::size_t>(cell.tile) < t.tiles.size());
        CHECK(t.tiles[static_cast<std::size_t>(cell.tile)].lamp_index() == static_cast<int>(l));
      }
    }
  }
}

TEST_CASE("assets.flm.tile_sets_and_water_textures_resolve", "[assets]") {
  for (const LoadedMap& lm : maps()) {
    INFO(lm.file_name << " tileset " << lm.tileset_path);
    REQUIRE(lm.tileset.names.size() == 4);
    REQUIRE(lm.tile_textures.size() == 4);
    for (const auto& p : lm.tile_textures) {
      INFO(p.relative_path);
      REQUIRE(p.loaded);
      CHECK(p.itf.blend.size() == 14);
      // 3 or 4 base variants (Gras02, soil05, Ston01 hold 3); the list matches its ff31 count
      CHECK(p.itf.base.size() >= 3);
      CHECK(p.itf.base.size() <= 4);
      CHECK(static_cast<std::int32_t>(p.itf.base.size()) == p.itf.base_count);
      for (const auto* list : {&p.itf.blend, &p.itf.base}) {
        for (const auto& tex : *list) {
          fa::Image img;
          std::string e;
          INFO(tex.name);
          REQUIRE(fa::decode_image(tex.data, img, e, tex.name));
          CHECK(img.width == 32);
          CHECK(img.height == 32);
          CHECK(img.source_alpha);
        }
      }
    }
    REQUIRE(lm.water_textures.size() == 1);
    const auto& w = lm.water_textures[0];
    INFO(w.relative_path);
    REQUIRE(w.loaded);
    CHECK(w.itf.base.size() == 12);
    for (const auto& tex : w.itf.base) {
      fa::Image img;
      std::string e;
      REQUIRE(fa::decode_image(tex.data, img, e, tex.name));
      CHECK(img.width == 64);
    }
  }
}

TEST_CASE("assets.flm.terrain_height_matches_reference", "[assets]") {
  std::mt19937 rng(12345);
  for (const LoadedMap& lm : maps()) {
    const auto& t = lm.flm.terrain;
    INFO(lm.file_name);
    std::uniform_real_distribution<double> ux(0.0, t.grid_x), uz(0.0, t.grid_z);
    for (int i = 0; i < 100; ++i) {
      const float x = static_cast<float>(ux(rng)), z = static_cast<float>(uz(rng));
      const float y = fa::terrain_height(t, x, z);
      INFO("x " << x << " z " << z);
      CHECK(y == Approx(reference_height(t, x, z)).margin(1e-4));
    }
    // integer z takes the second triangle (the original's ceil(z) - z == 0 case)
    const float y = fa::terrain_height(t, 10.25f, 20.0f);
    CHECK(y == Approx(reference_height(t, 10.25, 20.0)).margin(1e-4));
    CHECK(fa::terrain_height(t, -0.5f, 3.0f) == fa::kNoHeight);
    CHECK(fa::terrain_height(t, 3.0f, static_cast<float>(t.grid_z) + 0.5f) == fa::kNoHeight);
  }
}

TEST_CASE("assets.flm.objects_resolve_and_classify", "[assets]") {
  for (const LoadedMap& lm : maps()) {
    const auto& m = lm.flm;
    INFO(lm.file_name);
    for (const auto& ref : lm.models) {
      INFO(ref.relative_path);
      CHECK(ref.exists);  // Models\Map\MapObj\<subdir><name>
    }
    std::size_t n = 0;
    for (const auto& ref : lm.models) n += ref.objects.size();
    CHECK(n == m.objects.size());
    // objects lie on the terrain; the start range (0,0,0) lies inside it
    for (const auto& o : m.objects) {
      CHECK(o.matrix[12] >= 0.0f);
      CHECK(o.matrix[12] <= static_cast<float>(m.terrain.grid_x));
      CHECK(o.matrix[14] >= 0.0f);
      CHECK(o.matrix[14] <= static_cast<float>(m.terrain.grid_z));
    }
    CHECK(m.start_min.x >= 0.0f);
    CHECK(m.start_max.x <= static_cast<float>(m.terrain.grid_x));
    CHECK(m.start_min.z >= 0.0f);
    CHECK(m.start_max.z <= static_cast<float>(m.terrain.grid_z));
    // every map has chairs, numbered 0..N-1 in file order
    REQUIRE(!lm.chairs.empty());
    for (std::size_t s = 0; s < m.chairs.size(); ++s) {
      CHECK(m.chairs[s].seat == static_cast<int>(s));
      CHECK(m.objects[static_cast<std::size_t>(m.chairs[s].object_index)].chair_number ==
            static_cast<int>(s));
    }
    CHECK(lm.chairs.size() <= 170);  // the original chair list holds 170
    // interactive NPCs all have a known kind
    for (int i : lm.npcs) CHECK(m.objects[static_cast<std::size_t>(i)].npc_kind != fa::FlmNpcKind::None);
    // shipped maps carry no fish groups, NPC-list entries or start range (A4b report §1)
    CHECK(m.fish_groups.empty());
    CHECK(m.npc_list.empty());
  }
}

TEST_CASE("assets.flm.height_meshes_link_and_walk", "[assets]") {
  for (const LoadedMap& lm : maps()) {
    const auto& m = lm.flm;
    INFO(lm.file_name);
    CHECK(static_cast<int>(m.height_meshes.size()) == m.height_mesh_object_count);
    for (std::size_t i = 0; i < m.height_meshes.size(); ++i) {
      const auto& hm = m.height_meshes[i];
      REQUIRE(hm.object_index < m.objects.size());
      const auto& o = m.objects[hm.object_index];
      CHECK((o.flags & fa::flm_flag::kHeightMesh) != 0);
      CHECK(o.height_mesh == static_cast<int>(i));
      CHECK(hm.quad_count >= 1);
      CHECK(hm.quad_count <= 10);
      // walking at the centre of quad 0 gives that quad's plane height (unless an earlier mesh
      // in object order covers the same spot)
      float cx = 0, cz = 0;
      for (const auto& p : hm.quads[0]) cx += p.x / 4, cz += p.z / 4;
      fa::Vec3f p{cx, 0, cz};
      REQUIRE(fa::height_mesh_height(m, p));
      const auto& pl = hm.planes[0];
      const float expect = -(pl[0] * cx + pl[2] * cz + pl[3]) / pl[1];
      const auto ws = fc::fl_main::walk_sample(lm, cx, 0, cz);
      CHECK(ws.on_height_mesh);
      if (std::abs(p.y - expect) > 1e-4f) {
        // only acceptable when another mesh earlier in object order also contains the point
        bool earlier = false;
        for (const auto& o2 : m.objects) {
          if (o2.index == static_cast<int>(hm.object_index)) break;
          if (o2.height_mesh >= 0 &&
              fa::point_in_polygon_xz({cx, 0, cz}, m.height_meshes[static_cast<std::size_t>(o2.height_mesh)].outline)) {
            earlier = true;
          }
        }
        CHECK(earlier);
      }
    }
  }
}

TEST_CASE("assets.flm.map_table_complete", "[assets]") {
  // 11 files, all present; Map Select slot k = map index k (docs/formats/flm.md §6)
  for (int i = 0; i < fa::kMapCount; ++i) {
    INFO(fa::kMapFiles[i]);
    CHECK(vfs().exists_loose(std::string(fa::kMapDir) + fa::kMapFiles[i]));
  }
  CHECK(maps()[6].file_name == "Forest.flm");
  CHECK(maps()[0].flm.chairs.size() == 53);  // PiramiZone (The Sanctuary), seat 51 exists
}
