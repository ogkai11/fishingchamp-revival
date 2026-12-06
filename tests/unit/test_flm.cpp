// A4 unit tests on hand-built FLM / ITF / ITC files (no game files needed).
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "engine/assets/chunk_file.h"
#include "engine/assets/flm.h"
#include "engine/assets/itc.h"
#include "engine/assets/itf.h"

namespace fa = fc::assets;
using Catch::Approx;

namespace {

struct Builder {
  std::vector<std::uint8_t> d;
  template <class T>
  void put(const T& v) {
    const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
    d.insert(d.end(), p, p + sizeof(T));
  }
  void raw(const void* p, std::size_t n) {
    const auto* b = static_cast<const std::uint8_t*>(p);
    d.insert(d.end(), b, b + n);
  }
  void zeros(std::size_t n) { d.insert(d.end(), n, 0); }
  void name256(const std::string& s) {
    char buf[256] = {};
    std::memcpy(buf, s.data(), s.size());
    raw(buf, 256);
  }
  // Header with the right size; body appended by the caller (size is patched by end()).
  std::size_t begin(std::uint16_t tag) {
    const std::size_t at = d.size();
    put(tag);
    put(std::uint32_t{0});
    return at;
  }
  void end(std::size_t at) {
    const auto size = static_cast<std::uint32_t>(d.size() - at);
    std::memcpy(&d[at + 2], &size, 4);
  }
  void chunk_u32(std::uint16_t tag, std::uint32_t v) {
    auto c = begin(tag);
    put(v);
    end(c);
  }
};

struct MapSpec {
  int grid = 2;
  float heights[4][4][4] = {};  // [z][x][corner]
  std::uint32_t object_flags[3] = {0x1, 0x10, 0x80000};
  const char* models[3] = {"chair_a.i3d", "bridge.i3d", "N003_Durab.i3d"};
  int height_mesh_count = 1;
  bool second_water_child_unknown = true;
};

// A complete 2x2 map with 3 objects (chair, height-mesh bridge, repair NPC), 1 height mesh,
// 1 lamp, 1 fish path.
std::vector<std::uint8_t> build_map(const MapSpec& s) {
  Builder b;
  const int g = s.grid, tiles = g * g;
  b.chunk_u32(0xAAAA, fa::kFlmMagic);
  b.chunk_u32(0xAAAB, fa::kFlmVersion);
  b.chunk_u32(0xDD00, fa::kTerrainMagic);
  b.chunk_u32(0xDD10, fa::kTerrainVersion);
  {
    auto c = b.begin(0xDD20);
    b.put(1.0f);
    b.end(c);
  }
  {
    auto c = b.begin(0xDD31);
    b.put(std::uint32_t{7});
    b.put(std::uint32_t(g));
    b.end(c);
  }
  b.chunk_u32(0xDD40, std::uint32_t(g));
  {
    auto c = b.begin(0xDD50);
    b.name256("B01");
    b.end(c);
  }
  {
    auto c = b.begin(0xDD61);
    for (int z = 0; z < g; ++z) {
      for (int x = 0; x < g; ++x) {
        const float cx[4] = {0, 0, 1, 1}, cz[4] = {0, 1, 0, 1};
        for (int k = 0; k < 4; ++k) {
          fa::FlmVertex v{{x + cx[k], s.heights[z][x][k], z + cz[k]}, {0, 1, 0}, {cx[k], 1 - cz[k]}};
          b.put(v);
        }
      }
    }
    b.end(c);
  }
  {
    auto c = b.begin(0xDD83);
    for (int t = 0; t < tiles; ++t) {
      std::int32_t rec[29] = {};
      for (int i = 4; i < 12; ++i) rec[i] = -1;
      rec[15] = -1;
      rec[16] = t == 3 ? 1 : 0;  // tile 3 blocked
      rec[17] = t == 0 ? 0 : -1;
      rec[18] = 1;
      b.raw(rec, sizeof(rec));
    }
    b.end(c);
  }
  {
    auto c = b.begin(0xDD72);
    for (int t = 0; t < tiles; ++t) b.put(std::uint32_t(t == 0 ? 1 : 0));
    b.end(c);
  }
  {
    auto list = b.begin(0xDD75);
    if (s.second_water_child_unknown) {
      auto u = b.begin(0xDD77);  // unknown child: the loader skips it by size
      b.zeros(10);
      b.end(u);
    }
    auto body = b.begin(0xDD76);
    auto c = b.begin(0xDD79);
    b.put(1.0f), b.put(2.0f), b.put(3.0f), b.put(4.0f);
    b.end(c);
    b.chunk_u32(0xDD80, 5);
    c = b.begin(0xDD81);
    b.name256("Fwater_01.itf");
    b.end(c);
    b.chunk_u32(0xDD99, 4);
    c = b.begin(0xDD89);
    for (int i = 0; i < 4; ++i) {
      fa::FlmWaterVertex v{{float(i & 1), -0.2f, float(i >> 1)}, {0, 1, 0}, 0xFFFFFFFFu};
      b.put(v);
    }
    b.end(c);
    b.end(body);
    b.end(list);
  }
  {
    // grid 2 -> L = 1 -> 1 + 4 nodes
    auto c = b.begin(0xDDA0);
    for (int i = 0; i < 5; ++i) {
      fa::FlmQuadNode n{i == 0 ? 3 : 0, 0, 1, 1, {1, 0, 1}};
      b.put(n);
    }
    b.end(c);
  }
  b.chunk_u32(0xA000, 1);
  b.chunk_u32(0xA200, std::uint32_t(tiles));
  {
    auto c = b.begin(0xA212);
    for (int t = 0; t < tiles; ++t) {
      b.put(0xFFFFFFFFu), b.put(0xFFFFFFFFu), b.put(0u), b.put(0u);
      b.zeros(96);
    }
    b.end(c);
  }
  b.chunk_u32(0xB000, 0);
  b.chunk_u32(0xC000, 3);
  {
    auto c = b.begin(0xC101);
    for (int i = 0; i < 3; ++i) {
      std::uint8_t rec[0x150] = {};
      std::strcpy(reinterpret_cast<char*>(rec), s.models[i]);
      std::strcpy(reinterpret_cast<char*>(rec + 0x80), "Artifact\\");
      float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0.5f + i, 0, 0.5f, 1};
      if (i == 0) {  // chair rotated 90 deg: +Z axis = +X
        const float r[16] = {0, 0, -1, 0, 0, 1, 0, 0, 1, 0, 0, 0, 0.5f, 0.25f, 0.5f, 1};
        std::memcpy(m, r, sizeof(m));
      }
      std::memcpy(rec + 0x104, m, 64);
      const std::uint32_t one = 1;
      std::memcpy(rec + 0x144, &one, 4);
      std::memcpy(rec + 0x148, &s.object_flags[i], 4);
      b.raw(rec, sizeof(rec));
    }
    b.end(c);
  }
  {
    auto c = b.begin(0xE000);
    b.zeros(12);
    b.end(c);
    c = b.begin(0xE100);
    b.zeros(12);
    b.end(c);
  }
  b.chunk_u32(0xF000, 0);
  { auto c = b.begin(0xF100); b.end(c); }
  b.chunk_u32(0xC300, std::uint32_t(s.height_mesh_count));
  {
    auto c = b.begin(0xC401);
    for (int i = 0; i < s.height_mesh_count; ++i) {
      b.put(std::uint32_t{1});  // object 1
      b.put(std::uint32_t{1});
      // outline: the square x 1..2, z 0..1 (clockwise seen from +y so the inside test holds)
      const float o[12] = {1, 0, 0, 1, 0, 1, 2, 0, 1, 2, 0, 0};
      b.raw(o, sizeof(o));
      float quads[120] = {};
      std::memcpy(quads, o, sizeof(o));
      b.raw(quads, sizeof(quads));
      float planes[40] = {};
      planes[0] = 0, planes[1] = 1, planes[2] = 0, planes[3] = -2.5f;  // y = 2.5
      b.raw(planes, sizeof(planes));
    }
    b.end(c);
  }
  {
    auto c = b.begin(0xAA00);
    b.put(std::uint32_t{1});
    std::uint8_t rec[0x60] = {};
    const float pos[3] = {1, 3, 1};
    std::memcpy(rec + 4, pos, 12);
    b.raw(rec, sizeof(rec));
    std::uint8_t cells[900] = {};
    b.raw(cells, sizeof(cells));
    b.end(c);
  }
  {
    auto c = b.begin(0xBA00);
    b.put(std::int32_t{1});
    b.put(std::int32_t{2});
    b.put(std::int32_t{3}), b.put(std::int32_t{4}), b.put(std::int32_t{5}), b.put(std::int32_t{6});
    b.end(c);
  }
  return b.d;
}

}  // namespace

TEST_CASE("flm: a complete synthetic map loads in the original order", "[flm]") {
  MapSpec s;
  for (int z = 0; z < 2; ++z)
    for (int x = 0; x < 2; ++x)
      for (int k = 0; k < 4; ++k) s.heights[z][x][k] = 0.0f;
  const auto bytes = build_map(s);
  fa::FlmMap m;
  std::string error;
  REQUIRE(fa::load_flm(bytes, m, error));
  CHECK(m.bytes_consumed == bytes.size());
  CHECK(m.terrain.grid_x == 2);
  CHECK(m.terrain.editor_map_id == 7);
  CHECK(m.terrain.tileset == "B01");
  CHECK(m.terrain.quadtree.size() == 5);
  CHECK(m.terrain.quadtree_levels == 1);
  REQUIRE(m.terrain.water.size() == 1);
  CHECK(m.terrain.water[0].texture == "Fwater_01.itf");
  CHECK(m.terrain.water[0].vertices.size() == 4);
  CHECK(m.terrain.tiles[0].water_quad() == 0);
  CHECK(m.terrain.tiles[3].attribute() == 1);
  // the unknown dd75 child is the only warning
  REQUIRE(m.warnings.size() == 1);
  CHECK(m.warnings[0].find("dd77") != std::string::npos);
  REQUIRE(m.objects.size() == 3);
  CHECK(m.objects[0].chair_number == 0);
  CHECK(m.objects[1].height_mesh == 0);
  CHECK(m.objects[2].is_npc);
  CHECK(m.objects[2].npc_kind == fa::FlmNpcKind::Repair);
  REQUIRE(m.chairs.size() == 1);
  CHECK(m.chairs[0].look.x == Approx(1.0f));
  CHECK(m.chairs[0].look_yaw_deg == Approx(90.0f));
  CHECK(m.chairs[0].avatar_yaw_deg == Approx(-90.0f));
  REQUIRE(m.lights.size() == 1);
  CHECK(m.lights[0].position.y == 3.0f);
  REQUIRE(m.fish_paths.size() == 1);
  CHECK(m.fish_paths[0].points.size() == 2);
  CHECK(m.fish_paths[0].points[1][1] == 6);
}

TEST_CASE("flm: height mesh count must equal flag-0x10 objects (0x4085D0)", "[flm]") {
  MapSpec s;
  s.height_mesh_count = 2;
  const auto bytes = build_map(s);
  fa::FlmMap m;
  std::string error;
  REQUIRE_FALSE(fa::load_flm(bytes, m, error));
  CHECK(error.find("Not Match between Height Object Number and Height Mesh Number!") !=
        std::string::npos);
}

TEST_CASE("flm: wrong magic and truncated files fail with the original texts", "[flm]") {
  MapSpec s;
  auto bytes = build_map(s);
  fa::FlmMap m;
  std::string error;
  auto bad = bytes;
  bad[6] = 0;
  REQUIRE_FALSE(fa::load_flm(bad, m, error));
  CHECK(error.find("Wrong Magic Number!") != std::string::npos);
  // cut the file inside the fish-path chunk header
  std::vector<std::uint8_t> cut(bytes.begin(), bytes.end() - 28);
  REQUIRE_FALSE(fa::load_flm(cut, m, error));
  CHECK(error.find("Read Fish Path Chunk FAILED!") != std::string::npos);
  // every prefix fails cleanly (no crash, no hang)
  for (std::size_t n = 0; n + 30 < bytes.size(); n += 97) {  // the fish-path data itself is unchecked
    std::vector<std::uint8_t> p(bytes.begin(), bytes.begin() + static_cast<long long>(n));
    fa::FlmMap mm;
    std::string e;
    CHECK_FALSE(fa::load_flm(p, mm, e));
  }
}

TEST_CASE("flm: TerrainHeight follows the two triangles of 0x56B300", "[flm]") {
  MapSpec s;
  // tile (0,0): v0 (0,0) h0, v1 (0,1) h1, v2 (1,0) h2, v3 (1,1) h3 with h3 off the v0-v1-v2 plane
  s.heights[0][0][0] = 0, s.heights[0][0][1] = 1, s.heights[0][0][2] = 2, s.heights[0][0][3] = 5;
  const auto bytes = build_map(s);
  fa::FlmMap m;
  std::string error;
  REQUIRE(fa::load_flm(bytes, m, error));
  const auto& t = m.terrain;
  // lower triangle (fx + fz < 1): plane through v0, v1, v2: y = 2x + z
  CHECK(fa::terrain_height(t, 0.25f, 0.25f) == Approx(0.75f));
  // upper triangle: plane through v1 (0,1,1), v3 (1,1,5), v2 (1,0,2): y = 4x + 3z - 2
  CHECK(fa::terrain_height(t, 0.75f, 0.75f) == Approx(3.25f));
  // integer z: the original takes the upper triangle (ceil z - z == 0 -> FLT_MAX)
  CHECK(fa::terrain_height(t, 0.25f, 0.0f) == Approx(4 * 0.25f + 0 - 2));
  CHECK(fa::terrain_height(t, -0.1f, 0.5f) == fa::kNoHeight);
  CHECK(fa::terrain_height(t, 2.0f, 0.5f) == fa::kNoHeight);
  fa::Vec3f p{1.5f, 9.0f, 1.5f};
  CHECK(fa::terrain_height_in_place(t, p) == 3);
  CHECK(p.y == Approx(0.0f));
}

TEST_CASE("flm: height mesh walk height and point-in-polygon (0x56B6A0, 0x576560)", "[flm]") {
  MapSpec s;
  const auto bytes = build_map(s);
  fa::FlmMap m;
  std::string error;
  REQUIRE(fa::load_flm(bytes, m, error));
  fa::Vec3f p{1.5f, 0, 0.5f};
  REQUIRE(fa::height_mesh_height(m, p));
  CHECK(p.y == Approx(2.5f));
  fa::Vec3f q{0.5f, 0, 0.5f};
  CHECK_FALSE(fa::height_mesh_height(m, q));
  const fa::Vec3f sq[4] = {{1, 0, 0}, {1, 0, 1}, {2, 0, 1}, {2, 0, 0}};
  CHECK(fa::point_in_polygon_xz({1.0f, 0, 0.5f}, sq));            // on the edge: inside
  CHECK(fa::point_in_polygon_xz({0.99995f, 0, 0.5f}, sq));        // within 0.0001
  CHECK_FALSE(fa::point_in_polygon_xz({0.999f, 0, 0.5f}, sq));
}

TEST_CASE("chunk_file: header, peek and skip follow 0x576ED0/0x576F50/0x576FB0", "[flm]") {
  Builder b;
  b.chunk_u32(0x1234, 42);
  b.chunk_u32(0x5678, 43);
  fa::ChunkFile f(b.d);
  const auto pk = f.peek_header();
  CHECK(pk.tag == 0x1234);
  CHECK(f.tell() == 0);
  CHECK(f.skip_chunk());
  fa::ChunkHeader h;
  REQUIRE(f.header(h));
  CHECK(h.tag == 0x5678);
  std::uint32_t v = 0;
  CHECK(f.value(v));
  CHECK(v == 43);
  CHECK_FALSE(f.value(v));
}

TEST_CASE("itc / itf: synthetic packs", "[flm]") {
  Builder c;
  c.chunk_u32(0xEE00, fa::kItcMagic);
  c.chunk_u32(0xEE10, fa::kItcVersion);
  auto list = c.begin(0xEE20);
  for (const char* n : {"B0101", "B0102"}) {
    auto e = c.begin(0xEE30);
    c.name256(n);
    c.end(e);
  }
  c.end(list);
  fa::ItcFile itc;
  std::string error;
  REQUIRE(fa::parse_itc(c.d, itc, error));
  REQUIRE(itc.names.size() == 2);
  CHECK(itc.names[1] == "B0102");

  Builder t;
  t.chunk_u32(0xFF00, fa::kItfMagic);
  t.chunk_u32(0xFF10, fa::kItfVersion);
  auto a = t.begin(0xFF20);
  auto n = t.begin(0xFF21);
  t.name256("m01.tga");
  t.end(n);
  auto i = t.begin(0xFF22);
  t.zeros(5);
  t.end(i);
  t.end(a);
  auto bl = t.begin(0xFF30);
  t.chunk_u32(0xFF31, 1);
  n = t.begin(0xFF21);
  t.name256("base.tga");
  t.end(n);
  i = t.begin(0xFF22);
  t.zeros(7);
  t.end(i);
  t.end(bl);
  fa::ItfFile itf;
  REQUIRE(fa::parse_itf(t.d, fa::ItfKind::Tile, itf, error));
  REQUIRE(itf.blend.size() == 1);
  CHECK(itf.blend[0].name == "m01.tga");
  CHECK(itf.blend[0].data.size() == 5);
  REQUIRE(itf.base.size() == 1);
  CHECK(itf.base[0].name == "base.tga");
  CHECK(itf.base_count == 1);
  auto bad = t.d;
  bad[6] = 0;
  CHECK_FALSE(fa::parse_itf(bad, fa::ItfKind::Tile, itf, error));
}
