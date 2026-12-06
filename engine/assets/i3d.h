// I3D models: textures, node table (skeleton), mesh nodes with material groups, skin weights
// and animation clips. Port of the statically linked Le3D loader (LeI3DLoad.cpp / LeLoad.cpp).
//
// top-level loader (CIGDFile variant; is the FILE* twin):
//   marker chunk (u32 0xAABBCCDD)
//   version chunk (u32 0x20030327)
//   texture table aa01 { aa02 { aa03 512-byte path, aa04 embedded BMP/TGA } }
//   scene bb00 { bb01 256-byte name, bb02 { 1000, 2000, 3000, 4000 } }
//   animations cc00 { cc01 { cc02 512-byte path, cc03 { 1000, 2000, 6000 } } }
//   end dd00 (empty in every shipped file)
// Chunk = [u16 id][u32 size incl. the 6-byte header][body]. Format notes: docs/formats/i3d.md.
//
// The structures below are what the renderer uploads (phase R2): every material group owns
// flat vertex arrays (positions, normals, UVs, optional 4-bone skin) and a flat u32 index list;
// the skeleton is the node table with bind matrices; clips hold per-node key lists. The
// matching math (quaternion -> matrix, clip sampling, skin palette) is in i3d_anim.h.
//
// Coordinates and matrices follow the original D3D9 convention: row vectors (v' = v * M),
// translation in row 3. Every position, normal and key is in MODEL space (see i3d.md §4).
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "engine/assets/image.h"

namespace fc::assets {

// 4x4 float matrix, row-major, row-vector convention (D3DMATRIX layout: m[row][col]).
struct Mat4 {
  std::array<std::array<float, 4>, 4> m{};
  static Mat4 identity() {
    Mat4 r;
    for (int i = 0; i < 4; ++i) r.m[i][i] = 1.0f;
    return r;
  }
};

namespace i3d {

// File constants (addresses of the checks).
inline constexpr std::uint32_t kMarker = 0xAABBCCDD;
inline constexpr std::uint32_t kVersion = 0x20030327;
inline constexpr std::uint32_t kSceneMarker = 0x19760601;    // (scene mode)
inline constexpr std::uint32_t kAnimMarker = 0x19730326;     // (animation mode)
inline constexpr std::uint32_t kBodyVersion = 0x100;

// Chunk ids.
enum ChunkId : std::uint16_t {
  kChunkMarker = 0xABCD,
  kChunkVersion = 0xAA00,
  kChunkTextures = 0xAA01,
  kChunkTexture = 0xAA02,
  kChunkTexturePath = 0xAA03,
  kChunkTextureData = 0xAA04,
  kChunkScene = 0xBB00,
  kChunkSceneName = 0xBB01,
  kChunkSceneBody = 0xBB02,
  kChunkBodyMarker = 0x1000,
  kChunkBodyVersion = 0x2000,
  kChunkNodeTable = 0x3000,
  kChunkMeshNodes = 0x4000,
  kChunkStaticNode = 0x4100,
  kChunkSkinnedNode = 0x4200,
  kChunkGroup = 0x5000,
  kChunkMaterial = 0x5100,
  kChunkGeometry = 0x5400,
  kChunkAnimData = 0x6000,
  kChunkAnims = 0xCC00,
  kChunkAnim = 0xCC01,
  kChunkAnimPath = 0xCC02,
  kChunkAnimBody = 0xCC03,
  kChunkEnd = 0xDD00,
};

// One embedded texture (aa02). The original registers it in the global texture manager under
// "<fname><ext>" of its path ("%s%s") and materials look it
// up by the same key, byte for byte (case-sensitive compare).
struct Texture {
  std::string path;        // aa03, cp949, the author's build path (e.g. "D:\...\C01_H008.tga")
  std::string key;         // "<fname><ext>" of `path`: the name materials refer to
  std::uint32_t data_offset = 0;  // file offset of the embedded file (aa04 body)
  std::uint32_t data_size = 0;
  std::vector<std::uint8_t> data;  // the embedded BMP/TGA file, byte for byte
  bool decoded = false;            // `image` holds the BGRA8 pixels (A1 decoder)
  Image image;
  std::string decode_error;
};

// Node table entry (3000 record, 100 bytes on disk; runtime entry 0xD0 bytes).
// pos/quat are the MODEL-space bind pose (they equal the first animation key of each bone).
struct Node {
  std::uint32_t id = 0;        // +0x00 (equals the table index in all but 3 shipped files)
  std::int32_t parent = -1;    // +0x04 (-1 root; -999 rejects animation tracks)
  std::string name;            // +0x08 char[64], cp949
  std::array<float, 3> pos{};  // +0x48
  std::array<float, 4> quat{}; // +0x54 x, y, z, w
  Mat4 bind;                   // runtime: R(quat) with translation pos
  Mat4 inv_bind;               // runtime: inverse of bind
};

// Material (5100 chunk, 0x100 bytes, read case 0x5100).
struct Material {
  std::string name;              // +0x00 char[0x74]
  std::uint32_t flags = 0;       // +0x74: non-zero = draw with D3DCULL_NONE
  std::array<float, 2> uv_scale{};  // +0x78, multiplied into the UVs when 5400 is read
  std::string texture0;          // +0x80 char[64]: diffuse texture key ("" = none)
  std::string texture1;          // +0xC0 char[64]: non-empty -> blending on
  int texture0_index = -1;       // index into Model::textures (-1: not embedded / none)
  int texture1_index = -1;

  bool two_sided() const { return flags != 0; }
  bool alpha_blend() const { return !texture1.empty(); }
};

// One bone influence set (5400 skin record: u16 bone[4] then f32 weight[4], 24 bytes).
// bone = node id. The CPU skinning stops at the first zero weight.
struct SkinWeights {
  std::array<std::uint16_t, 4> bone{};
  std::array<float, 4> weight{};
};

// Material group (5000): the unit the renderer draws (one material, one vertex/index list).
struct Group {
  std::uint16_t id = 0xFFFF;
  bool has_material = false;
  Material material;
  std::vector<float> positions;  // 3 floats per vertex
  std::vector<float> normals;    // 3 floats per vertex
  std::vector<float> uvs;        // 2 floats per vertex, already multiplied by material.uv_scale
  std::vector<SkinWeights> skin; // one per vertex for skinned nodes, empty for static nodes
  std::vector<std::uint32_t> indices;  // 3 per triangle

  std::uint32_t vertex_count() const { return static_cast<std::uint32_t>(positions.size() / 3); }
  std::uint32_t triangle_count() const { return static_cast<std::uint32_t>(indices.size() / 3); }
};

// Mesh node (4100 static / 4200 skinned). Static nodes are drawn with the skin-palette matrix of
// their node id; skinned nodes blend up to 4 palette matrices per vertex.
struct MeshNode {
  bool skinned = false;
  std::uint16_t node_id = 0;
  std::string name;           // NUL-terminated on disk, cp949
  std::vector<Group> groups;
};

struct KeyVec3 {
  float frame = 0;
  std::array<float, 3> v{};
};
struct KeyQuat {
  float frame = 0;
  std::array<float, 4> q{};  // x, y, z, w
};

// Animation track of one node. Absent key lists are empty.
struct Track {
  std::uint32_t node_id = 0;
  bool has_pos = false, has_rot = false, has_scale = false;
  std::vector<KeyVec3> pos;
  std::vector<KeyQuat> rot;
  std::vector<KeyVec3> scale;
};

// One clip (cc01). Times are in frames; the game advances them by elapsed_seconds * 30.
struct Clip {
  std::string path;   // cc02, cp949 (e.g. "D:\...\F000100_H\001.isa")
  std::string name;   // fname of `path` without extension: what SetAnimation looks up (stricmp)
  float start_frame = 0;
  float end_frame = 0;
  std::vector<Track> tracks;
};

struct Model {
  std::uint32_t version = 0;
  std::string scene_name;           // bb01, cp949
  std::vector<Texture> textures;
  std::vector<Node> nodes;          // node table in file order
  std::vector<MeshNode> meshes;
  std::vector<Clip> clips;
  // Things the original tolerates (skips) that never occur in shipped files; kept for audits.
  std::vector<std::string> notes;

  // lookup rule: exact byte match of "<fname><ext>". -1 when absent.
  int find_texture(std::string_view key) const;
  // Index of the first node table entry with this id (-1 when none).
  int find_node(std::uint32_t id) const;
  // SetAnimation lookup: case-insensitive clip name. -1 when absent.
  int find_clip(std::string_view name) const;

  std::uint32_t vertex_count() const;
  std::uint32_t triangle_count() const;
};

struct ParseOptions {
  bool keep_texture_bytes = true;  // keep Texture::data
  bool decode_textures = true;     // decode every embedded BMP/TGA to BGRA8 (A1 decoder)
};

// Parses a whole .i3d file. Returns false and fills `error` on malformed or truncated data
// (the original loader returns 0 in the same places).
bool parse_i3d(std::span<const std::uint8_t> data, Model& out, std::string& error,
               const ParseOptions& options = {});

// "<fname><ext>" of a Windows path (the _splitpath + "%s%s" rule).
std::string path_key(std::string_view path);
// fname of a Windows path without extension (clip names).
std::string path_stem(std::string_view path);

}  // namespace i3d
}  // namespace fc::assets
