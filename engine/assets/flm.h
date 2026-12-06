// .flm maps (Models\Map\*.flm): terrain, tile records, water, and the whole map tail (objects,
// chairs, NPCs, height meshes, street lamps, fish paths). Phases A4a + A4b.
//
// The original reads an .flm with plain fread() calls in a FIXED ORDER and only checks 2-byte
// chunk tags; chunk sizes are ignored everywhere except inside the water container dd75. This
// port keeps that order step by step (FlmReader), each step tagged with its original function:
//
//   LoadMap (FL_MAIN\Procedure\LoadMap.cpp)
//    1 read_header aaaa u32 0xABABABAB, aaab u32 0x20040510
//    2 read_terrain FLTerrain::Load
//        -> LeNewMap dd00 dd10 dd20 dd31|dd30 dd40 dd50 dd61 dd83|dd70 dd72
//        -> water dd75 container / dd76 body (dd79 dd80 dd81 dd99 dd89)
//        -> quadtree dda0 (back)
//        -> tile layer      a000 count, per group a200 count + a212 records
//    3 read_fish_groups b000 / b400 / b410 (read and dropped by the client)
//    4 read_objects c000 count, c101 count x 0x150
//    5 read_start_range e000 vec3, e100 vec3 (read and dropped by the client)
//    6 read_npc_list f000 count, f100 records (read and dropped by the client)
//    7 read_height_meshes c300 count (== objects with flag 0x10), c401
//    8 read_lights aa00
//    9 read_fish_paths ba00
//
// Byte-level spec: docs/formats/flm.md. Reference decoder: SH\tools\flm_full.py.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "engine/assets/chunk_file.h"

namespace fc::assets {

inline constexpr std::uint32_t kFlmMagic = 0xABABABABu;         // aaaa
inline constexpr std::uint32_t kFlmVersion = 0x20040510u;       // aaab
inline constexpr std::uint32_t kTerrainMagic = 0xACCAACCAu;     // dd00
inline constexpr std::uint32_t kTerrainVersion = 0x20040127u;   // dd10

// Chunk tags (u16 as stored). Names from the original error strings where they exist.
namespace flm_tag {
inline constexpr std::uint16_t kMagic = 0xAAAA, kVersion = 0xAAAB;
inline constexpr std::uint16_t kTerrainMagic = 0xDD00, kTerrainVersion = 0xDD10, kScale = 0xDD20,
                               kGridX = 0xDD30, kMapIdGridX = 0xDD31, kGridZ = 0xDD40,
                               kTileSet = 0xDD50, kVertices = 0xDD61, kNoTiles = 0xDD70,
                               kWaterFlags = 0xDD72, kTiles = 0xDD83, kWaterList = 0xDD75,
                               kWaterBody = 0xDD76, kWaterParams = 0xDD79, kWaterAnim = 0xDD80,
                               kWaterTexture = 0xDD81, kWaterVertexCount = 0xDD99,
                               kWaterVertices = 0xDD89, kQuadTree = 0xDDA0;
inline constexpr std::uint16_t kTileLayerCount = 0xA000, kTileLayerGroup = 0xA200,
                               kTileLayerRecords = 0xA212;
inline constexpr std::uint16_t kFishGroupCount = 0xB000,      // FLM_FG_COUNT
    kFishSortCount = 0xB400,                                  // FLM_FG_FISHSORT_COUNT
    kFishSortList = 0xB410,                                   // FLM_FG_FISHSORT_LIST
    kObjectList = 0xC000,                                     // FLM_OBJECT_LIST
    kObjectListCount = 0xC101,                                // FLM_OBJECT_LIST_COUNT
    kStartMin = 0xE000,                                       // FLM_START_MIN
    kStartMax = 0xE100,                                       // FLM_START_MAX
    kNpcList = 0xF000,                                        // FLM_NPC_LIST
    kNpcListCount = 0xF100,                                   // FLM_NPC_LIST_COUNT
    kHeightMeshCount = 0xC300,                                // FLM_HEIGHTMESH_COUNT
    kHeightMeshList = 0xC401,                                 // FLM_HEIGHTMESH_LIST
    kObjectLight = 0xAA00,                                    // FLM_OBJECT_LIGHT
    kFishPath = 0xBA00;                                       // FLM_FISH_PATH
}  // namespace flm_tag

struct Vec3f {
  float x = 0, y = 0, z = 0;
};

// dd61: 32-byte terrain vertex (D3D FVF XYZ|NORMAL|TEX1). Four per tile in the order
// (x,z), (x,z+1), (x+1,z), (x+1,z+1); tile index = z * grid_x + x. Copied into the vertex buffer
struct FlmVertex {
  float pos[3];
  float normal[3];
  float uv[2];
};
static_assert(sizeof(FlmVertex) == 32);

// dd83: 0x74-byte tile record (29 dwords), copied to the runtime array (stride 0x78).
// Field meanings come from the code that reads the runtime copy (docs/formats/flm.md §4):
struct FlmTile {
  std::array<std::int32_t, 29> raw{};

  // dw0..3: ground type of each tile corner (editor data; 0..3 = index into the ITC list).
  //   Not read by the client (no reader found); kept for tools.
  std::int32_t corner_type(int i) const { return raw[i]; }
  // dw4..7: ITF (ITC index) of overlay layer i. bucket = mask + 0x24A + itf*14.
  std::int32_t layer_itf(int i) const { return raw[4 + i]; }
  // dw8..11: blend image (0..13 in that ITF's ff20 list) of layer i; -1 or 14 ends the
  std::int32_t layer_mask(int i) const { return raw[8 + i]; }
  // dw12: ITF (ITC index) of the base texture; dw13: variant 0..3 in its ff30
  //   list. Base texture = ITF[dw12].base[dw13] (bucket dw13 + 0x236 + dw12*4).
  std::int32_t base_itf() const { return raw[12]; }
  std::int32_t base_variant() const { return raw[13]; }
  // dw14: lit by street lamp dw15 (index into the aa00 list)
  //   draw the lamp ground decal; returns the lamp position.
  bool lamp_lit() const { return raw[14] == 1; }
  std::int32_t lamp_index() const { return raw[15]; }
  // dw16: walk attribute. 1 = blocked (click refused); value/100 == 4
  //   = cooking area. Other values (0, 3, 500) carry no client rule.
  std::int32_t attribute() const { return raw[16]; }
  // dw17: index of this tile's water quad in the water vertex list (water vertex
  //   dw17*4), drawn when the dd72 flag is set; -1 for dry tiles.
  std::int32_t water_quad() const { return raw[17]; }
  // byte: the tile is drawn (skip it when 0). 1 on every shipped tile.
  bool drawn() const { return (raw[18] & 0xFF) != 0; }
};

// dd76: one water body (LeWaterAni, 0x264 bytes at runtime).
struct FlmWaterVertex {  // 0x1C: FVF XYZ|NORMAL|DIFFUSE (0x52), drawn
  float pos[3];
  float normal[3];
  std::uint32_t color;
};
static_assert(sizeof(FlmWaterVertex) == 0x1C);

struct FlmWater {
  bool has_params = false;
  std::array<float, 4> params{};       // dd79
  bool has_anim = false;
  std::uint32_t anim = 0;               // dd80 -> (animation parameter)
  std::string texture;                  // dd81, Models\Map\TWater\<texture>
  bool has_vertex_count = false;
  std::uint32_t vertex_count_raw = 0;   // the u32 after the dd99 header (read unconditionally)
  std::vector<FlmWaterVertex> vertices; // dd89 (vertex_count_raw x 0x1C)
};

// dda0: quadtree node (0x1C), pre-order, 4 children.
struct FlmQuadNode {
  std::int32_t object_count;  // (object slots filled at runtime)
  float y_min;
  float y_max;
  float radius;
  float centre[3];
};
static_assert(sizeof(FlmQuadNode) == 0x1C);

// a212: FLTerrain tile-layer entry. The 4 dwords go to (written, never read);
// the 8 vec3 that follow are read and dropped.
struct FlmTileLayerEntry {
  std::uint32_t a, b, c, d;
  bool corners_zero;  // the dropped 96 bytes were all zero
};
struct FlmTileLayerGroup {
  std::vector<FlmTileLayerEntry> entries;
};

struct FlmTerrain {
  float scale = 0;                       // dd20 -> (>= 0.1)
  bool has_map_id = false;
  std::uint32_t editor_map_id = 0;       // dd31 first u32 -> (informational)
  std::int32_t grid_x = 0;               // dd31/dd30
  std::int32_t grid_z = 0;               // dd40
  std::string tileset;                   // dd50 -> (Models\Map\TSet\<name>.itc)
  bool has_vertices = false;
  std::vector<FlmVertex> vertices;       // dd61 (tiles x 4)
  bool has_tiles = false;                // dd83 present (dd70 = no tile records)
  std::vector<FlmTile> tiles;            // dd83 (tiles), or the constructor defaults
  bool has_water_flags = false;
  std::vector<std::uint32_t> water_flags;  // dd72: 1 = tile has a water quad
  std::vector<FlmWater> water;           // dd75/dd76
  bool has_quadtree = false;
  int quadtree_levels = 0;               // from the grid
  std::vector<FlmQuadNode> quadtree;     // dda0
  std::vector<FlmTileLayerGroup> tile_layer;  // a000/a200/a212

  int tile_count() const { return grid_x * grid_z; }
};

struct FlmFishGroup {
  std::vector<std::array<std::uint32_t, 8>> sorts;  // b410: 32 bytes each (meaning unknown)
};

// Object attribute bits (record). The editor writes yes/no bit pairs; the
// game tests only these "yes" bits (LeHMap).
namespace flm_flag {
inline constexpr std::uint32_t kChair = 0x1;          // fishing seat
inline constexpr std::uint32_t kHeightMesh = 0x10;    // walkable surface (bridge, deck)
inline constexpr std::uint32_t kTall = 0x40;          // camera test (purpose: GUESS)
inline constexpr std::uint32_t kBaitSpot = 0x400;     // bait collection spot
inline constexpr std::uint32_t kCookTile = 0x1000;    // cooking tile
inline constexpr std::uint32_t kAnimNpc = 0x4000;     // animated NPC model (IA00x / MA00x clips)
inline constexpr std::uint32_t kCooker = 0x10000;     // cooker (cooker particles)
inline constexpr std::uint32_t kNpc = 0x80000;        // interactive NPC
}  // namespace flm_flag

// else-if chain after the chair test: 0x1000 > 0x400 > 0x4000 > 0x10000.
enum class FlmObjectRole { None, CookTile, BaitSpot, AnimNpc, Cooker };

// Interactive NPC kind (_stricmp on the model name, then).
enum class FlmNpcKind : int { None = 0, Quest = 1, Repair = 2, Collection = 3 };

// c101: one placed object (0x150-byte record).
struct FlmObject {
  int index = 0;
  std::string model;        // +0x000 char[128], e.g. "chair_para02.i3d"
  std::string subdir;       // +0x080 char[128], e.g. "Artifact\" (under Models\Map\MapObj\)
  std::uint32_t u100 = 0;   // +0x100 -> (0 in every record)
  std::array<float, 16> matrix{};  // +0x104 world matrix, D3D row vectors, translation m[12..14]
  std::uint32_t matrix_flag = 0;   // +0x144 (1)
  std::uint32_t flags = 0;  // +0x148 attribute bits (flm_flag)
  std::uint8_t b14c = 0;
  std::uint8_t b14d = 0;
  std::uint8_t b14e = 0;
  std::uint8_t pad = 0;     // +0x14F, never read

  // Derived exactly as does:
  int chair_number = -1;                       // order among chair objects
  FlmObjectRole role = FlmObjectRole::None;
  bool is_npc = false;                         // flag 0x80000
  FlmNpcKind npc_kind = FlmNpcKind::None;      // from the model name
  bool bait_name = false;                      // strncmp("Bait", model, 4)
  int height_mesh = -1;

  Vec3f position() const { return {matrix[12], matrix[13], matrix[14]}; }
  // "MapObj\" + subdir + model, relative to Models\Map\ ("%s%s%s").
  std::string relative_path() const { return "MapObj\\" + subdir + model; }
};

// A chair object seen as a fishing seat (SetChairPosition).
struct FlmChair {
  int seat = 0;              // chair number
  int object_index = 0;
  Vec3f position;            // chair matrix translation
  Vec3f look;                // chair +Z axis (matrix row 2), normalised: where the seated player looks
  float look_yaw_deg = 0;    // atan2(look.x, look.z) in degrees
  float avatar_yaw_deg = 0;  // yaw of the avatar matrix after the 180 deg turn
};

// f100: NPC list entry (read and dropped by the client; count 0 in every shipped map).
struct FlmNpcEntry {
  std::string name;
  std::array<float, 16> matrix{};
  std::uint32_t matrix_flag = 0;
};

// c401: height mesh (0x2B8 bytes).
struct FlmHeightMesh {
  std::uint32_t object_index = 0;            // +0x000
  std::uint32_t quad_count = 0;              // +0x004 (1..10)
  std::array<Vec3f, 4> outline{};            // +0x008 point-in-quad test
  std::array<std::array<Vec3f, 4>, 10> quads{};  // +0x038
  std::array<std::array<float, 4>, 10> planes{}; // +0x218 (a,b,c,d): y = -(a*x + c*z + d) / b
};

// aa00: street lamp (0x60 record + 900-byte ground cells; FLStreetLamp).
struct FlmLampCell {
  std::int32_t tile;             // terrain tile index
  std::array<float, 8> uv;       // 4 x (u, v) for the tile's 4 vertices
};
struct FlmLight {
  std::int32_t enabled = 0;      // +0x00: glow drawn only when != 0; 0 in every file
  Vec3f position;                // +0x04 (drawn within 80 units)
  Vec3f position2;               // +0x10
  std::array<float, 16> matrix{};  // +0x1C
  std::uint32_t matrix_flag = 0;
  std::array<FlmLampCell, 25> cells{};  // 5x5 tiles around the lamp
};

struct FlmFishPath {
  std::vector<std::array<std::int32_t, 2>> points;  // (x, z) integers; runtime float (x, 0, z)
};

// Everything one .flm holds, in file order.
struct FlmMap {
  std::uint32_t file_magic = 0, file_version = 0;
  FlmTerrain terrain;
  std::vector<FlmFishGroup> fish_groups;
  std::vector<FlmObject> objects;
  Vec3f start_min, start_max;
  std::vector<FlmNpcEntry> npc_list;
  std::vector<FlmHeightMesh> height_meshes;
  std::vector<FlmLight> lights;
  std::vector<FlmFishPath> fish_paths;

  // Derived (lists): chairs in seat order.
  std::vector<FlmChair> chairs;
  int height_mesh_object_count = 0;  // objects with flag 0x10 (counter)

  // Diagnostics: every chunk header the loader read, tags that differed from what the loader
  // expects where the original does NOT check them (checked tags fail the load instead), and the
  // final read position.
  std::vector<ChunkHeader> chunks;
  std::vector<std::string> warnings;
  std::uint64_t bytes_total = 0;
  std::uint64_t bytes_consumed = 0;
};

// The LoadMap steps, in the original order. Each returns false with `error` set to the original
// failure text. Call them in order (load_flm does), or one by one (fl_main/load_map.cpp).
class FlmReader {
 public:
  FlmReader(std::span<const std::uint8_t> bytes, FlmMap& out);

  bool read_header(std::string& error);
  bool read_terrain(std::string& error);
  bool read_fish_groups(std::string& error);
  bool read_objects(std::string& error);
  bool read_start_range(std::string& error);
  bool read_npc_list(std::string& error);
  bool read_height_meshes(std::string& error);
  bool read_lights(std::string& error);
  bool read_fish_paths(std::string& error);
  void finish();                                // fills chunks / bytes_consumed

 private:
  bool read_lenewmap(std::string& error);
  bool read_water(std::string& error, int depth);
  void note(std::string text);
  bool expect_tag(const ChunkHeader& h, std::uint16_t tag, const char* what);  // unchecked tags

  ChunkFile f_;
  FlmMap& m_;
};

// Runs all nine steps. On failure `error` names the step and the original message.
bool load_flm(std::span<const std::uint8_t> bytes, FlmMap& out, std::string& error);

// LoadMap's map index -> file table (11 pointers, read from the exe). The file is
// opened as "%s%s" with <game>\Models\Map\. Index = Map Select slot when the world
// service sends ChannelList row 0 .map_index = slot (docs/formats/flm.md §6, ASSUMPTION A-map-1).
inline constexpr int kMapCount = 11;
inline constexpr const char* kMapFiles[kMapCount] = {
    "PiramiZone.flm", "Paradise.flm",  "PsALand.flm",   "BDriver.flm",
    "pangaia.flm",    "Aquafarm.flm",  "Forest.flm",    "Paradise2.flm",
    "BDriver2.flm",   "Pangaia2.flm",  "Tournament.flm"};

// Folders the terrain loader uses, relative to the game folder (builds them from
// "Models\Map\" + "TBase\" / "TSet\" / "TWater\" / "MapObj\", strings).
inline constexpr const char* kMapDir = "Models\\Map\\";
inline constexpr const char* kTileTextureDir = "Models\\Map\\TBase\\";   // + name + ".itf"
inline constexpr const char* kTileSetDir = "Models\\Map\\TSet\\";       // + name + ".itc"
inline constexpr const char* kWaterDir = "Models\\Map\\TWater\\";       // + dd81 name
inline constexpr const char* kMapObjectDir = "Models\\Map\\MapObj\\";   // + subdir + model

// ---------------------------------------------------------------------------------------------
// Height queries.

inline constexpr float kNoHeight = 3.4028234663852886e+38f;  // FLT_MAX

// LeHMap::GetHeight(x, z): the height of the terrain triangle under (x, z).
// Tile (floor x, floor z); outside the grid -> kNoHeight. Inside the tile, with fx = x - floor x:
// r = fx / (ceil z - z) (r = FLT_MAX when z is an integer); r < 1 uses the triangle (v0, v1, v2),
// otherwise (v1, v3, v2); y comes from the plane through those vertices.
float terrain_height(const FlmTerrain& t, float x, float z);

// same rule on a point in place: sets p.y and returns the tile index, or returns
// -1 (p unchanged) outside the grid.
int terrain_height_in_place(const FlmTerrain& t, Vec3f& p);

// point-in-polygon on the x/z plane; the point is inside when it is not more than
// 0.0001 to the right of any edge (edges a -> b, test (p.x-a.x)*e.z - (p.z-a.z)*e.x >= -0.0001).
bool point_in_polygon_xz(const Vec3f& p, std::span<const Vec3f> polygon);

// height on a walkable height mesh (bridge, deck). If (p.x, p.z) is inside the
// outline of a mesh, sets p.y from the matching quad's plane and returns true; otherwise false.
// ASSUMPTION A-flm-1: the original only tests the (up to 10) objects of the quadtree leaf under
// the point, in leaf order; the leaf lists are filled at runtime from model bounds. This port
// tests every height mesh in object order (the leaf order is object order), which differs only
// for overlapping outlines across leaves or leaves with more than 10 objects.
bool height_mesh_height(const FlmMap& map, Vec3f& p);

// The plane through three points (n = normalize((p1-p0) x (p2-p0)), d = -n.p0).
std::array<float, 4> plane_from_points(const Vec3f& p0, const Vec3f& p1, const Vec3f& p2);

}  // namespace fc::assets
