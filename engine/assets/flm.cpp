#include "engine/assets/flm.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

namespace fc::assets {
namespace {

// Guards that are NOT in the original (it would allocate or overrun): a grid above 4096 tiles a
// side or a count that needs more bytes than the file has left fails the load.
constexpr std::int64_t kMaxGridSide = 4096;

std::string c_string(const char* buf, std::size_t cap) {
  std::size_t n = 0;
  while (n < cap && buf[n] != '\0') ++n;
  return std::string(buf, n);
}

// The runtime tile constructor (== the temp defaults).
FlmTile default_tile() {
  FlmTile t;
  t.raw.fill(0);
  for (int i = 4; i <= 11; ++i) t.raw[i] = -1;
  t.raw[15] = -1;
  t.raw[17] = -1;
  t.raw[18] = 1;  // byte (the other 3 bytes are left uninitialised by the original)
  return t;
}

// the 0x44-byte matrix object starts as identity with flag 1.
void identity(std::array<float, 16>& m, std::uint32_t& flag) {
  m.fill(0.0f);
  m[0] = m[5] = m[10] = m[15] = 1.0f;
  flag = 1;
}

// Reads a 0x44-byte matrix object (16 f32 + u32 flag) from a byte block.
void matrix_from(const std::uint8_t* p, std::array<float, 16>& m, std::uint32_t& flag) {
  std::memcpy(m.data(), p, 64);
  std::memcpy(&flag, p + 64, 4);
}

Vec3f vec3_from(const std::uint8_t* p) {
  Vec3f v;
  std::memcpy(&v, p, 12);
  return v;
}

std::string lower_ascii(std::string s) {
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return s;
}

// Quadtree node count: L = trunc(log2(max(grid_x, grid_z))), nodes =
// sum of 4^k for k = 0..L.
std::int64_t quadtree_node_count(std::int32_t gx, std::int32_t gz, int& levels) {
  const std::int32_t side = gx > gz ? gx : gz;
  levels = static_cast<int>(std::log2(static_cast<double>(side)) / std::log2(2.0));
  std::int64_t n = 0, p = 1;
  for (int k = 0; k <= levels; ++k, p *= 4) n += p;
  return n;
}

}  // namespace

FlmReader::FlmReader(std::span<const std::uint8_t> bytes, FlmMap& out) : f_(bytes), m_(out) {
  m_ = FlmMap{};
  m_.bytes_total = bytes.size();
}

void FlmReader::note(std::string text) { m_.warnings.push_back(std::move(text)); }

bool FlmReader::expect_tag(const ChunkHeader& h, std::uint16_t tag, const char* what) {
  if (h.tag == tag) return true;
  note(std::format("{}: tag {:04x} at {} (expected {:04x}; the original does not check it)", what,
                   h.tag, h.offset, tag));
  return false;
}

void FlmReader::finish() {
  m_.chunks = f_.headers();
  m_.bytes_consumed = f_.tell();
}

bool FlmReader::read_header(std::string& error) {
  ChunkHeader h;
  if (!f_.header(h)) {
    error = "Read Magic Number Chunk FAILED!";
    return false;
  }
  expect_tag(h, flm_tag::kMagic, "magic");
  if (!f_.value(m_.file_magic)) {
    error = "Read Magic Number FAILED!";
    return false;
  }
  if (m_.file_magic != kFlmMagic) {
    error = "Wrong Magic Number!";
    return false;
  }
  if (!f_.header(h)) {
    error = "Read Version Chunk FAILED!";
    return false;
  }
  expect_tag(h, flm_tag::kVersion, "version");
  if (!f_.value(m_.file_version)) {
    error = "Read Version Number FAILED!";
    return false;
  }
  if (m_.file_version != kFlmVersion) {
    error = "Wrong File Version!";
    return false;
  }
  return true;
}

bool FlmReader::read_water(std::string& error, int depth) {
  ChunkHeader h;
  if (!f_.header(h)) {
    error = "water: short chunk header";
    return false;
  }
  if (h.tag == flm_tag::kWaterList) {
    // The only container the original walks by size: dd76 children recursed, others skipped.
    std::int64_t remaining = static_cast<std::int64_t>(static_cast<std::int32_t>(h.size)) - 6;
    while (remaining != 0) {
      const ChunkHeader c = f_.peek_header();
      // Guard (not in the original, which would loop forever).
      if (f_.at_end() || c.size < 6 || static_cast<std::int64_t>(c.size) > remaining || depth > 8) {
        error = "water: bad dd75 container";
        return false;
      }
      if (c.tag == flm_tag::kWaterBody) {
        if (!read_water(error, depth + 1)) return false;
      } else {
        f_.skip_chunk();
        note(std::format("dd75 child {:04x} at {} skipped by the loader", c.tag, c.offset));
      }
      remaining -= c.size;
    }
    return true;
  }
  if (h.tag != flm_tag::kWaterBody) {
    // The original reads ANOTHER header here and skips that chunk.
    f_.skip_chunk();
    note(std::format("water: tag {:04x} at {} is neither dd75 nor dd76", h.tag, h.offset));
    return true;
  }
  FlmWater w;
  // dd79: 16 bytes -> (copied even when the tag differs: then stack garbage).
  if (!f_.header(h)) {
    error = "water: short dd79 header";
    return false;
  }
  if (h.tag == flm_tag::kWaterParams) {
    w.has_params = f_.read(w.params.data(), 16);
  } else {
    expect_tag(h, flm_tag::kWaterParams, "water dd79");
  }
  // dd80: u32
  if (!f_.header(h)) {
    error = "water: short dd80 header";
    return false;
  }
  if (h.tag == flm_tag::kWaterAnim) {
    w.has_anim = f_.value(w.anim);
  } else {
    expect_tag(h, flm_tag::kWaterAnim, "water dd80");
  }
  // dd81: char[256] texture name
  if (!f_.header(h)) {
    error = "water: short dd81 header";
    return false;
  }
  if (h.tag == flm_tag::kWaterTexture) {
    char name[0x100] = {};
    f_.read(name, sizeof(name));
    w.texture = c_string(name, sizeof(name));
  } else {
    expect_tag(h, flm_tag::kWaterTexture, "water dd81");
  }
  // dd99: the u32 count is read whatever the tag is; stored only for dd99.
  if (!f_.header(h)) {
    error = "water: short dd99 header";
    return false;
  }
  f_.value(w.vertex_count_raw);
  w.has_vertex_count = h.tag == flm_tag::kWaterVertexCount;
  if (!w.has_vertex_count) expect_tag(h, flm_tag::kWaterVertexCount, "water dd99");
  // dd89: count x 0x1C vertices (defaults: pos 0, normal (0,1,0), colour 0xFFFFFFFF).
  if (!f_.header(h)) {
    error = "water: short dd89 header";
    return false;
  }
  if (h.tag == flm_tag::kWaterVertices) {
    const std::uint64_t need = static_cast<std::uint64_t>(w.vertex_count_raw) * 0x1C;
    if (need > f_.size() - (f_.tell() < f_.size() ? f_.tell() : f_.size())) {
      error = std::format("water: {} vertices do not fit in the file", w.vertex_count_raw);
      return false;
    }
    w.vertices.assign(w.vertex_count_raw, FlmWaterVertex{{0, 0, 0}, {0, 1, 0}, 0xFFFFFFFFu});
    if (!f_.read(w.vertices.data(), static_cast<std::size_t>(need))) {
      note("water: short dd89 read");  // unchecked fread in the original
    }
  } else {
    expect_tag(h, flm_tag::kWaterVertices, "water dd89");
  }
  m_.terrain.water.push_back(std::move(w));
  return true;
}

bool FlmReader::read_lenewmap(std::string& error) {
  FlmTerrain& t = m_.terrain;
  ChunkHeader h;
  std::uint32_t u = 0;
  if (!f_.header(h) || !f_.value(u)) {
    error = "terrain: short dd00";
    return false;
  }
  expect_tag(h, flm_tag::kTerrainMagic, "dd00");
  if (u != kTerrainMagic) {
    error = std::format("terrain: wrong magic 0x{:08X} (LeHMap.cpp line 0x91C)", u);
    return false;
  }
  if (!f_.header(h) || !f_.value(u)) {
    error = "terrain: short dd10";
    return false;
  }
  expect_tag(h, flm_tag::kTerrainVersion, "dd10");
  if (u != kTerrainVersion) {
    error = std::format("terrain: wrong version 0x{:08X} (LeHMap.cpp line 0x926)", u);
    return false;
  }
  if (!f_.header(h) || !f_.value(t.scale)) {
    error = "terrain: short dd20";
    return false;
  }
  expect_tag(h, flm_tag::kScale, "dd20");
  if (!f_.header(h)) {
    error = "terrain: short dd31";
    return false;
  }
  if (h.tag == flm_tag::kMapIdGridX) {
    if (!f_.value(t.editor_map_id) || !f_.value(t.grid_x)) {
      error = "terrain: short dd31";
      return false;
    }
    t.has_map_id = true;
  } else if (h.tag == flm_tag::kGridX) {
    if (!f_.value(t.grid_x)) {
      error = "terrain: short dd30";
      return false;
    }
  } else {
    note(std::format("dd31: tag {:04x} at {}: grid_x not read (as the original)", h.tag, h.offset));
  }
  if (!f_.header(h) || !f_.value(t.grid_z)) {
    error = "terrain: short dd40";
    return false;
  }
  expect_tag(h, flm_tag::kGridZ, "dd40");
  char name[0x100] = {};
  if (!f_.header(h) || !f_.read(name, sizeof(name))) {
    error = "terrain: short dd50";
    return false;
  }
  expect_tag(h, flm_tag::kTileSet, "dd50");
  t.tileset = c_string(name, sizeof(name));

  // parameter check, then the arrays and default vertices.
  if (t.scale < 0.1f || t.grid_x < 1 || t.grid_z < 1) {
    error = "Create terrain fail! : Invalid parameter";
    return false;
  }
  if (t.grid_x > kMaxGridSide || t.grid_z > kMaxGridSide) {
    error = std::format("terrain: grid {}x{} too large", t.grid_x, t.grid_z);
    return false;
  }
  const int tiles = t.tile_count();
  t.vertices.resize(static_cast<std::size_t>(tiles) * 4);
  for (int z = 0; z < t.grid_z; ++z) {
    for (int x = 0; x < t.grid_x; ++x) {
      FlmVertex* v = &t.vertices[static_cast<std::size_t>(z * t.grid_x + x) * 4];
      const float s = t.scale;
      const float x0 = static_cast<float>(x) * s, x1 = static_cast<float>(x + 1) * s;
      const float z0 = static_cast<float>(z) * s, z1 = static_cast<float>(z + 1) * s;
      v[0] = {{x0, 0, z0}, {0, 1, 0}, {0, 1}};
      v[1] = {{x0, 0, z1}, {0, 1, 0}, {0, 0}};
      v[2] = {{x1, 0, z0}, {0, 1, 0}, {1, 1}};
      v[3] = {{x1, 0, z1}, {0, 1, 0}, {1, 0}};
    }
  }
  t.tiles.assign(static_cast<std::size_t>(tiles), default_tile());
  t.water_flags.assign(static_cast<std::size_t>(tiles), 0);

  // dd61: vertices
  if (!f_.header(h)) {
    error = "terrain: short dd61 header";
    return false;
  }
  if (h.tag == flm_tag::kVertices) {
    if (!f_.read(t.vertices.data(), t.vertices.size() * sizeof(FlmVertex))) {
      error = "terrain: short dd61 vertices";
      return false;
    }
    t.has_vertices = true;
  } else {
    expect_tag(h, flm_tag::kVertices, "dd61");
  }
  // dd83: tile records (dd70 = none)
  if (!f_.header(h)) {
    error = "terrain: short dd83 header";
    return false;
  }
  if (h.tag == flm_tag::kTiles) {
    static_assert(sizeof(FlmTile) == 0x74);
    if (!f_.read(t.tiles.data(), t.tiles.size() * sizeof(FlmTile))) {
      error = "terrain: short dd83 tiles";
      return false;
    }
    t.has_tiles = true;
  } else if (h.tag != flm_tag::kNoTiles) {
    note(std::format("dd83: tag {:04x} at {} (neither dd83 nor dd70)", h.tag, h.offset));
  }
  // dd72: per-tile water flag
  if (!f_.header(h)) {
    error = "terrain: short dd72 header";
    return false;
  }
  if (h.tag == flm_tag::kWaterFlags) {
    if (!f_.read(t.water_flags.data(), t.water_flags.size() * 4)) {
      error = "terrain: short dd72";
      return false;
    }
    t.has_water_flags = true;
  } else {
    expect_tag(h, flm_tag::kWaterFlags, "dd72");
  }
  if (!read_water(error, 0)) return false;
  // dda0: quadtree nodes (count from the quadtree built over the grid)
  if (!f_.header(h)) {
    error = "terrain: short dda0 header";
    return false;
  }
  const std::int64_t nodes = quadtree_node_count(t.grid_x, t.grid_z, t.quadtree_levels);
  if (h.tag == flm_tag::kQuadTree) {
    t.quadtree.assign(static_cast<std::size_t>(nodes), FlmQuadNode{0, 0, 0, 0, {0, 0, 0}});
    if (!f_.read(t.quadtree.data(), t.quadtree.size() * sizeof(FlmQuadNode))) {
      note("dda0: short read");  // unchecked fread in the original
    }
    t.has_quadtree = true;
  } else {
    expect_tag(h, flm_tag::kQuadTree, "dda0");
  }
  return true;
}

bool FlmReader::read_terrain(std::string& error) {
  if (!read_lenewmap(error)) {
    error = "Load Terrain FAILED! " + error;  // FLTerrain.cpp line 0x62
    return false;
  }
  ChunkHeader h;
  std::int32_t groups = 0;
  if (!f_.header(h) || !f_.value(groups)) {
    error = "terrain: short a000";
    return false;
  }
  expect_tag(h, flm_tag::kTileLayerCount, "a000");
  for (std::int32_t g = 0; g < groups; ++g) {
    std::uint32_t n = 0;
    if (!f_.header(h) || !f_.value(n)) {
      error = "terrain: short a200";
      return false;
    }
    expect_tag(h, flm_tag::kTileLayerGroup, "a200");
    if (!f_.header(h)) {
      error = "terrain: short a212";
      return false;
    }
    expect_tag(h, flm_tag::kTileLayerRecords, "a212");
    if (static_cast<std::uint64_t>(n) * 112 > f_.size()) {
      error = "terrain: a212 count too large";
      return false;
    }
    FlmTileLayerGroup grp;
    grp.entries.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i) {
      FlmTileLayerEntry e{};
      std::uint8_t corners[96] = {};
      // Unchecked freads in the original; a short read here fails at the next header anyway.
      f_.value(e.a);
      f_.value(e.b);
      f_.value(e.c);
      f_.value(e.d);
      f_.read(corners, sizeof(corners));
      e.corners_zero = std::all_of(std::begin(corners), std::end(corners),
                                   [](std::uint8_t b) { return b == 0; });
      grp.entries.push_back(e);
    }
    m_.terrain.tile_layer.push_back(std::move(grp));
  }
  return true;
}

bool FlmReader::read_fish_groups(std::string& error) {
  ChunkHeader h;
  if (!f_.header(h)) {
    error = "Read Fish Group Number Chunk FAILED!";
    return false;
  }
  if (h.tag != flm_tag::kFishGroupCount) {
    error = "FLM_FG_COUNT and Chunk Tag MisMatch!";
    return false;
  }
  std::int32_t n = 0;
  if (!f_.value(n)) {
    error = "Read Fish Group Number FAILED!";
    return false;
  }
  for (std::int32_t g = 0; g < n; ++g) {
    if (!f_.header(h)) {
      error = "Read Chunk For Fish Group Count FAILED!";
      return false;
    }
    if (h.tag != flm_tag::kFishSortCount) {
      error = "FLM_FG_FISHSORT_COUNT and Chunk Tag MisMatch!";
      return false;
    }
    std::int32_t k = 0;
    if (!f_.value(k)) {
      error = "Read Fish Count FAILED!";
      return false;
    }
    if (!f_.header(h)) {
      error = "Read Chunk For Fish Type List FAILED!";
      return false;
    }
    if (h.tag != flm_tag::kFishSortList) {
      error = "FLM_FG_FISHSORT_LIST and Chunk Tag MisMatch!";
      return false;
    }
    if (k > 0 && static_cast<std::uint64_t>(k) * 32 > f_.size()) {
      error = "FLM_FG_FISHSORT_LIST: count too large";
      return false;
    }
    FlmFishGroup grp;
    for (std::int32_t i = 0; i < k; ++i) {
      std::array<std::uint32_t, 8> s{};
      f_.read(s.data(), 32);  // 8 unchecked freads of 4 bytes, then DROPPED by the client
      grp.sorts.push_back(s);
    }
    m_.fish_groups.push_back(std::move(grp));
  }
  return true;
}

bool FlmReader::read_objects(std::string& error) {
  ChunkHeader h;
  if (!f_.header(h)) {
    error = "Read Object Count Chunk FAILED!";
    return false;
  }
  if (h.tag != flm_tag::kObjectList) {
    error = "FLM_OBJECT_LIST and Chunk Tag MisMatch!";
    return false;
  }
  std::int32_t count = 0;
  if (!f_.value(count)) {
    error = "Read Object List Count FAILED!";
    return false;
  }
  if (!f_.header(h)) {
    error = "Read Object List Count Chunk FAILED!";
    return false;
  }
  if (h.tag != flm_tag::kObjectListCount) {
    error = "FLM_OBJECT_LIST_COUNT and Chunk Tag MisMatch!";
    return false;
  }
  if (count < 0) count = 0;
  if (static_cast<std::uint64_t>(count) * 0x150 > f_.size()) {
    error = std::format("FLM_OBJECT_LIST_COUNT: {} records do not fit in the file", count);
    return false;
  }
  // Records start as: names zeroed, identity matrix (flag 1), flags 0, bytes 0.
  std::vector<std::uint8_t> block(static_cast<std::size_t>(count) * 0x150, 0);
  for (std::int32_t i = 0; i < count; ++i) {
    std::array<float, 16> m;
    std::uint32_t flag;
    identity(m, flag);
    std::memcpy(&block[static_cast<std::size_t>(i) * 0x150 + 0x104], m.data(), 64);
    std::memcpy(&block[static_cast<std::size_t>(i) * 0x150 + 0x144], &flag, 4);
  }
  if (!block.empty() && !f_.read(block.data(), block.size())) {
    note("FLM_OBJECT_LIST_COUNT: short read");  // unchecked fread in the original
  }

  // List capacities in the original object manager (an overflow writes into the next field).
  struct Cap {
    int count = 0;
    int capacity;
    const char* name;
  };
  Cap chairs{0, 170, "chair list +0x5D28"}, cook{0, 10, "cook tile list +0x5FD4"},
      bait{0, 15, "bait list +0x6000"}, anim{0, 20, "anim NPC list +0x606C"},
      cooker{0, 10, "cooker list +0x6040"}, npc{0, 4, "NPC list +0x60C0"};
  auto push = [&](Cap& c) {
    if (++c.count == c.capacity + 1) {
      note(std::format("{} holds {} entries in the original; this map has more", c.name,
                       c.capacity));
    }
  };

  m_.objects.reserve(static_cast<std::size_t>(count));
  for (std::int32_t i = 0; i < count; ++i) {
    const std::uint8_t* r = &block[static_cast<std::size_t>(i) * 0x150];
    FlmObject o;
    o.index = i;
    o.model = c_string(reinterpret_cast<const char*>(r), 0x80);
    o.subdir = c_string(reinterpret_cast<const char*>(r + 0x80), 0x80);
    std::memcpy(&o.u100, r + 0x100, 4);
    matrix_from(r + 0x104, o.matrix, o.matrix_flag);
    std::memcpy(&o.flags, r + 0x148, 4);
    o.b14c = r[0x14C];
    o.b14d = r[0x14D];
    o.b14e = r[0x14E];
    o.pad = r[0x14F];
    o.bait_name = std::strncmp("Bait", o.model.c_str(), 4) == 0;
    if ((o.flags & flm_flag::kChair) == flm_flag::kChair) {
      o.chair_number = chairs.count;
      push(chairs);
    }
    if ((o.flags & flm_flag::kCookTile) == flm_flag::kCookTile) {
      o.role = FlmObjectRole::CookTile;
      push(cook);
    } else if ((o.flags & flm_flag::kBaitSpot) == flm_flag::kBaitSpot) {
      o.role = FlmObjectRole::BaitSpot;
      push(bait);
    } else if ((o.flags & flm_flag::kAnimNpc) == flm_flag::kAnimNpc) {
      o.role = FlmObjectRole::AnimNpc;
      push(anim);
    } else if ((o.flags & flm_flag::kCooker) == flm_flag::kCooker) {
      o.role = FlmObjectRole::Cooker;
      push(cooker);
    }
    if ((o.flags & flm_flag::kNpc) == flm_flag::kNpc) {
      o.is_npc = true;
      // _stricmp(model name, "N002_Quest" / "N003_Durab" / "N004_Colle"). The
      // model name is the file name without its extension.
      std::string stem = o.model;
      if (const auto dot = stem.rfind('.'); dot != std::string::npos) stem.resize(dot);
      stem = lower_ascii(stem);
      if (stem == "n002_quest") {
        o.npc_kind = FlmNpcKind::Quest;
      } else if (stem == "n003_durab") {
        o.npc_kind = FlmNpcKind::Repair;
      } else if (stem == "n004_colle") {
        o.npc_kind = FlmNpcKind::Collection;
      } else {
        note(std::format("object {} ({}): TEROBJ_ATRRIBUTE_QNPC NO NAME", i, o.model));
      }
      push(npc);
    }
    if ((o.flags & flm_flag::kHeightMesh) == flm_flag::kHeightMesh) ++m_.height_mesh_object_count;

    if (o.chair_number >= 0) {
      // SetChairPosition: avatar matrix = chair matrix, then turns it 180
      // degrees about its own up axis. The chair's +Z (row 2) is where the seated player looks.
      FlmChair c;
      c.seat = o.chair_number;
      c.object_index = i;
      c.position = o.position();
      const double lx = o.matrix[8], ly = o.matrix[9], lz = o.matrix[10];
      const double len = std::sqrt(lx * lx + ly * ly + lz * lz);
      c.look = len > 0 ? Vec3f{static_cast<float>(lx / len), static_cast<float>(ly / len),
                               static_cast<float>(lz / len)}
                       : Vec3f{0, 0, 1};
      const double yaw = std::atan2(lx, lz) * 180.0 / 3.14159265358979323846;
      c.look_yaw_deg = static_cast<float>(yaw);
      double ay = std::fmod(yaw + 180.0 + 180.0, 360.0);
      if (ay < 0) ay += 360.0;
      c.avatar_yaw_deg = static_cast<float>(ay - 180.0);
      m_.chairs.push_back(c);
    }
    m_.objects.push_back(std::move(o));
  }
  return true;
}

bool FlmReader::read_start_range(std::string& error) {
  ChunkHeader h;
  if (!f_.header(h)) {
    error = "Read Start Min Chunk FAILED!";
    return false;
  }
  if (h.tag != flm_tag::kStartMin) {
    error = "FLM_START_MIN and Chunk Tag MisMatch!";
    return false;
  }
  f_.read(&m_.start_min, 12);  // three unchecked freads, kept in locals and DROPPED
  if (!f_.header(h)) {
    error = "Read Start Max Chunk FAILED!";
    return false;
  }
  if (h.tag != flm_tag::kStartMax) {
    error = "FLM_START_MAX and Chunk Tag MisMatch!";
    return false;
  }
  f_.read(&m_.start_max, 12);
  return true;
}

bool FlmReader::read_npc_list(std::string& error) {
  ChunkHeader h;
  if (!f_.header(h)) {
    error = "Read NPC List Chunk FAILED!";
    return false;
  }
  if (h.tag != flm_tag::kNpcList) {
    error = "FLM_NPC_LIST and Chunk Tag MisMatch!";
    return false;
  }
  std::int32_t n = 0;
  f_.value(n);  // unchecked
  if (!f_.header(h)) {
    error = "Read NPC List Count Chunk FAILED!";
    return false;
  }
  if (h.tag != flm_tag::kNpcListCount) {
    error = "FLM_NPC_LIST_COUNT and Chunk Tag MisMatch!";
    return false;
  }
  for (std::int32_t i = 0; i < n; ++i) {
    std::uint32_t len = 0;
    char name[0x100] = {};
    std::uint8_t mat[0x44] = {};
    f_.value(len);
    // Guard: the original freads len bytes into a 256-byte stack buffer.
    if (len > sizeof(name) || f_.at_end()) {
      error = std::format("FLM_NPC_LIST_COUNT: entry {} name length {} (buffer 256)", i, len);
      return false;
    }
    f_.read(name, len);
    f_.read(mat, sizeof(mat));
    FlmNpcEntry e;
    e.name = c_string(name, sizeof(name));
    matrix_from(mat, e.matrix, e.matrix_flag);
    m_.npc_list.push_back(std::move(e));  // read and DROPPED by the client
  }
  return true;
}

bool FlmReader::read_height_meshes(std::string& error) {
  ChunkHeader h;
  if (!f_.header(h)) {
    error = "Read Height Mesh Count Chunk FAILED!";
    return false;
  }
  if (h.tag != flm_tag::kHeightMeshCount) {
    error = "FLM_HEIGHTMESH_COUNT and Chunk Tag MisMatch!";
    return false;
  }
  std::int32_t n = 0;
  f_.value(n);  // unchecked
  if (n != m_.height_mesh_object_count) {
    error = std::format(
        "Not Match between Height Object Number and Height Mesh Number! Height Object Number : {}, "
        "Height Mesh Number : {}!",
        m_.height_mesh_object_count, n);
    return false;
  }
  if (!f_.header(h)) {
    error = "Read Height Mesh List Chunk FAILED!";
    return false;
  }
  if (h.tag != flm_tag::kHeightMeshList) {
    error = "FLM_HEIGHTMESH_LIST and Chunk Tag MisMatch!";
    return false;
  }
  if (n > 0 && static_cast<std::uint64_t>(n) * 0x2B8 > f_.size()) {
    error = "FLM_HEIGHTMESH_LIST: count too large";
    return false;
  }
  // five freads per record.
  for (std::int32_t i = 0; i < n; ++i) {
    FlmHeightMesh hm;
    f_.value(hm.object_index);
    f_.value(hm.quad_count);
    f_.read(hm.outline.data(), 0x30);
    f_.read(hm.quads.data(), 0x1E0);
    f_.read(hm.planes.data(), 0xA0);
    m_.height_meshes.push_back(hm);
  }
  // loop: mesh i -> the object at list position object_index.
  for (std::size_t i = 0; i < m_.height_meshes.size(); ++i) {
    const std::uint32_t oi = m_.height_meshes[i].object_index;
    if (oi < m_.objects.size()) m_.objects[oi].height_mesh = static_cast<int>(i);
  }
  return true;
}

bool FlmReader::read_lights(std::string& error) {
  ChunkHeader h;
  if (!f_.header(h)) {
    error = "Read Object Light Chunk FAILED!";
    return false;
  }
  if (h.tag != flm_tag::kObjectLight) {
    error = "FLM_OBJECT_LIGHT and Chunk Tag MisMatch!";
    return false;
  }
  // u32 n; n x 0x60 records; n x 900 ground-cell blocks (all unchecked freads).
  std::uint32_t n = 0;
  f_.value(n);
  if (static_cast<std::uint64_t>(n) * (0x60 + 900) > f_.size()) {
    error = "FLM_OBJECT_LIGHT: count too large";
    return false;
  }
  std::vector<std::uint8_t> recs, cells;
  f_.bytes(recs, static_cast<std::size_t>(n) * 0x60);
  f_.bytes(cells, static_cast<std::size_t>(n) * 900);
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::uint8_t* r = &recs[static_cast<std::size_t>(i) * 0x60];
    FlmLight l;
    std::memcpy(&l.enabled, r, 4);
    l.position = vec3_from(r + 4);
    l.position2 = vec3_from(r + 0x10);
    matrix_from(r + 0x1C, l.matrix, l.matrix_flag);
    const std::uint8_t* c = &cells[static_cast<std::size_t>(i) * 900];
    for (int k = 0; k < 25; ++k) {
      std::memcpy(&l.cells[k].tile, c + k * 0x24, 4);
      std::memcpy(l.cells[k].uv.data(), c + k * 0x24 + 4, 32);
    }
    m_.lights.push_back(l);
  }
  return true;
}

bool FlmReader::read_fish_paths(std::string& error) {
  ChunkHeader h;
  if (!f_.header(h)) {
    error = "Read Fish Path Chunk FAILED!";
    return false;
  }
  if (h.tag != flm_tag::kFishPath) {
    error = "FLM_FISH_PATH and Chunk Tag MisMatch!";
    return false;
  }
  // i32 n; per path i32 m, then m x (i32 x, i32 z) into a 30-point stack buffer.
  std::int32_t n = 0;
  f_.value(n);
  for (std::int32_t i = 0; i < n; ++i) {
    std::int32_t m = 0;
    f_.value(m);
    if (m > 30 || f_.at_end()) {  // guard: the original overruns its 60-int buffer
      error = std::format("FLM_FISH_PATH: path {} has {} points (buffer holds 30)", i, m);
      return false;
    }
    FlmFishPath p;
    for (std::int32_t k = 0; k < m; ++k) {
      std::array<std::int32_t, 2> pt{};
      f_.read(pt.data(), 8);
      p.points.push_back(pt);
    }
    m_.fish_paths.push_back(std::move(p));
  }
  return true;
}

bool load_flm(std::span<const std::uint8_t> bytes, FlmMap& out, std::string& error) {
  FlmReader r(bytes, out);
  struct Step {
    const char* name;
    bool (FlmReader::*fn)(std::string&);
  };
  static constexpr Step kSteps[] = {
      {"header 0x4072E0", &FlmReader::read_header},
      {"terrain 0x452420", &FlmReader::read_terrain},
      {"fish groups 0x407470", &FlmReader::read_fish_groups},
      {"objects 0x407740", &FlmReader::read_objects},
      {"start range 0x408240", &FlmReader::read_start_range},
      {"NPC list 0x4083D0", &FlmReader::read_npc_list},
      {"height meshes 0x4085D0", &FlmReader::read_height_meshes},
      {"lights 0x4087F0", &FlmReader::read_lights},
      {"fish paths 0x408A10", &FlmReader::read_fish_paths},
  };
  for (const Step& s : kSteps) {
    std::string e;
    if (!(r.*s.fn)(e)) {
      r.finish();
      error = std::format("{}: {}", s.name, e);
      return false;
    }
  }
  r.finish();
  return true;
}

// =============================================================================== height queries

std::array<float, 4> plane_from_points(const Vec3f& p0, const Vec3f& p1, const Vec3f& p2) {
  // (float subtract), (float cross), (normalise by the float length
  // when > 0), then d = -(n . p0) on the x87 stack (extended precision, stored as float).
  const float e1x = p1.x - p0.x, e1y = p1.y - p0.y, e1z = p1.z - p0.z;
  const float e2x = p2.x - p0.x, e2y = p2.y - p0.y, e2z = p2.z - p0.z;
  float nx = e1y * e2z - e1z * e2y;
  float ny = e1z * e2x - e1x * e2z;
  float nz = e1x * e2y - e1y * e2x;
  const double len2 = static_cast<double>(nx) * nx + static_cast<double>(ny) * ny +
                      static_cast<double>(nz) * nz;
  const float len = static_cast<float>(std::sqrt(len2));
  if (len > 0.0f) {
    nx /= len;
    ny /= len;
    nz /= len;
  }
  const double d = -(static_cast<double>(p0.z) * nz + static_cast<double>(p0.y) * ny +
                     static_cast<double>(p0.x) * nx);
  return {nx, ny, nz, static_cast<float>(d)};
}

namespace {

Vec3f vpos(const FlmTerrain& t, int tile, int k) {
  const FlmVertex& v = t.vertices[static_cast<std::size_t>(tile) * 4 + static_cast<std::size_t>(k)];
  return {v.pos[0], v.pos[1], v.pos[2]};
}

// The shared body. Returns the tile index or -1.
int terrain_plane(const FlmTerrain& t, float x, float z, std::array<float, 4>& plane) {
  const double fx = std::floor(static_cast<double>(x));
  const double fz = std::floor(static_cast<double>(z));
  // ftol of the floors (truncation; values beyond int range cannot be inside the grid)
  if (fx < 0 || fz < 0 || fx >= static_cast<double>(t.grid_x) || fz >= static_cast<double>(t.grid_z)) {
    return -1;
  }
  const int ix = static_cast<int>(fx), iz = static_cast<int>(fz);
  const int tile = t.grid_x * iz + ix;
  if (static_cast<std::size_t>(tile) * 4 + 3 >= t.vertices.size()) return -1;
  // r = (x - floor x) / (ceil z - z), with FLT_MAX when ceil z == z.
  const float dx = static_cast<float>(static_cast<double>(x) - fx);  // stored as float
  const double dz = std::ceil(static_cast<double>(z)) - static_cast<double>(z);
  const double r = dz == 0.0 ? static_cast<double>(kNoHeight) : static_cast<double>(dx) / dz;
  if (r < 1.0) {
    plane = plane_from_points(vpos(t, tile, 0), vpos(t, tile, 1), vpos(t, tile, 2));
  } else {
    plane = plane_from_points(vpos(t, tile, 1), vpos(t, tile, 3), vpos(t, tile, 2));
  }
  return tile;
}

float plane_y(const std::array<float, 4>& pl, float x, float z) {
  // (x87), stored as float.
  return static_cast<float>(-((static_cast<double>(pl[0]) * x + static_cast<double>(pl[2]) * z +
                               pl[3]) /
                              pl[1]));
}

}  // namespace

float terrain_height(const FlmTerrain& t, float x, float z) {
  std::array<float, 4> pl{};
  if (terrain_plane(t, x, z, pl) < 0) return kNoHeight;
  return plane_y(pl, x, z);
}

int terrain_height_in_place(const FlmTerrain& t, Vec3f& p) {
  std::array<float, 4> pl{};
  const int tile = terrain_plane(t, p.x, p.z, pl);
  if (tile < 0) return -1;
  p.y = plane_y(pl, p.x, p.z);
  return tile;
}

bool point_in_polygon_xz(const Vec3f& p, std::span<const Vec3f> poly) {
  const std::size_t n = poly.size();
  for (std::size_t i = 0; i < n; ++i) {
    const Vec3f& a = poly[i];
    const Vec3f& b = poly[(i + 1) % n];
    const float ex = b.x - a.x, ez = b.z - a.z;
    // (p.x - a.x) * e.z - (p.z - a.z) * e.x, compared with +-0.0001 on the x87 stack.
    const double s = (static_cast<double>(p.x) - a.x) * ez - (static_cast<double>(p.z) - a.z) * ex;
    if (s < -0.0001f) return false;
  }
  return true;
}

bool height_mesh_height(const FlmMap& map, Vec3f& p) {
  for (const FlmObject& o : map.objects) {  // ASSUMPTION A-flm-1 (see flm.h)
    if (o.height_mesh < 0) continue;
    const FlmHeightMesh& hm = map.height_meshes[static_cast<std::size_t>(o.height_mesh)];
    if (!point_in_polygon_xz(p, hm.outline)) continue;
    if (hm.quad_count == 1) {
      p.y = plane_y(hm.planes[0], p.x, p.z);
      return true;
    }
    const std::uint32_t nq = hm.quad_count < 10 ? hm.quad_count : 10;
    for (std::uint32_t q = 0; q < nq; ++q) {
      if (point_in_polygon_xz(p, hm.quads[q])) {
        p.y = plane_y(hm.planes[q], p.x, p.z);
        return true;
      }
    }
    // the original logs an error (LeHMap.cpp line 0x818) and tries the next candidate
  }
  return false;
}

}  // namespace fc::assets
