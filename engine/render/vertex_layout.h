// Vertex formats: D3D9 FVF codes and D3DVERTEXELEMENT9-style declarations.
//
// Census (docs/ffp_states.md): the client uses the FVFs 0x002 XYZ, 0x012 XYZ|NORMAL,
// 0x042 XYZ|DIFFUSE, 0x052 XYZ|NORMAL|DIFFUSE, 0x100 TEX1 (second stream), 0x102 XYZ|TEX1,
// 0x104 XYZRHW|TEX1, 0x112 XYZ|NORMAL|TEX1 (Le3D meshes), 0x142 XYZ|DIFFUSE|TEX1 (also the
// D3DX sprite), 0x144 XYZRHW|DIFFUSE|TEX1, and one declaration with two streams (probably map terrain,
// stream 0 = FLOAT3 position + FLOAT3 normal, stream 1 = FLOAT2 texcoord).
// Any FVF made of the bits XYZ/XYZRHW/NORMAL/PSIZE/DIFFUSE/SPECULAR/TEX0..2 (2D coordinates)
// is accepted.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fc::render {

// D3DDECLTYPE subset.
enum class DeclType : std::uint8_t { Float1 = 0, Float2 = 1, Float3 = 2, Float4 = 3, D3DColor = 4 };
// D3DDECLUSAGE subset.
enum class DeclUsage : std::uint8_t {
  Position = 0, Normal = 3, PSize = 4, TexCoord = 5, PositionT = 9, Color = 10,
};

struct VertexElement {  // D3DVERTEXELEMENT9 without method
  std::uint16_t stream = 0;
  std::uint16_t offset = 0;
  DeclType type = DeclType::Float3;
  DeclUsage usage = DeclUsage::Position;
  std::uint8_t usage_index = 0;
  friend bool operator==(const VertexElement&, const VertexElement&) = default;
};

// Which inputs a vertex carries; picks the vertex shader permutation.
struct VertexFeatures {
  bool rhw = false;       // pre-transformed XYZRHW (POSITIONT)
  bool normal = false;
  bool psize = false;
  bool diffuse = false;   // COLOR0
  bool specular = false;  // COLOR1
  int tex_count = 0;      // 0..2 texture coordinate sets (FLOAT2)

  std::uint32_t key() const;
  friend bool operator==(const VertexFeatures&, const VertexFeatures&) = default;
};

class VertexLayout {
 public:
  VertexLayout() = default;
  // Returns false (and an error) for FVF bits the emulation does not support.
  static bool from_fvf(std::uint32_t fvf, VertexLayout& out, std::string& error);
  static bool from_elements(std::vector<VertexElement> elements, VertexLayout& out,
                            std::string& error);

  const std::vector<VertexElement>& elements() const { return elements_; }
  const VertexFeatures& features() const { return features_; }
  std::uint32_t fvf() const { return fvf_; }  // 0 for declarations
  // Bytes per vertex of one stream (FVF: the whole vertex).
  std::uint32_t stream_stride(std::uint16_t stream) const;
  // Stable identity for caching input layouts (same elements -> same id).
  std::uint64_t id() const { return id_; }
  std::string describe() const;

 private:
  bool finish(std::string& error);

  std::vector<VertexElement> elements_;
  VertexFeatures features_;
  std::uint32_t fvf_ = 0;
  std::uint64_t id_ = 0;
};

// Size in bytes of one FVF vertex (D3DXGetFVFVertexSize for the supported bits).
std::uint32_t fvf_vertex_size(std::uint32_t fvf);

}  // namespace fc::render
