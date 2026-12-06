// FfpDevice: the IDirect3DDevice9 subset the original client calls, on top of Direct3D 11.
//
// The original keeps its IDirect3DDevice9 in the global and calls it through the
// from ~900 sites (R1 census, docs/ffp_states.md). Ported code calls the methods here with
// the same arguments: set_render_state(rs::FOGCOLOR, 0x00E3DDDD) for
// SetRenderState(0x22, 0xE3DDDD) and so on. State is recorded in an FfpState and turned into
// D3D11 pipeline state (cached blend/depth/raster/sampler objects, an uber-shader permutation per
// vertex format, two constant buffers) at each draw.
//
// Methods keep D3D9 semantics where they differ from D3D11:
//   - clear() clears the current viewport rectangle only;
//   - set_render_target() resets the viewport to the whole target;
//   - TRIANGLEFAN is supported (rewritten to an indexed list);
//   - point lists honour POINTSIZE / POINTSCALE / POINTSPRITEENABLE;
//   - a stage with no texture reads TEXTURE as opaque white (see docs/ffp_states.md).
#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#include "engine/render/buffers.h"
#include "engine/render/ffp_state.h"
#include "engine/render/texture.h"
#include "engine/render/vertex_layout.h"

namespace fc::render {

using Microsoft::WRL::ComPtr;

struct FfpStats {
  std::uint32_t draws = 0;
  std::uint32_t primitives = 0;
  std::uint32_t clears = 0;
  std::uint32_t shader_variants = 0;   // vertex shader permutations compiled so far
  std::uint32_t state_objects = 0;     // blend + depth + raster + sampler objects cached so far
};

class FfpDevice {
 public:
  FfpDevice();
  ~FfpDevice();
  FfpDevice(const FfpDevice&) = delete;
  FfpDevice& operator=(const FfpDevice&) = delete;

  // Compiles the fixed shaders and creates the dynamic buffers.
  bool create(ID3D11Device* device, ID3D11DeviceContext* context, std::string& error);

  // The default target (the back buffer and its depth buffer). dsv may be null.
  void set_default_target(ID3D11RenderTargetView* rtv, ID3D11DepthStencilView* dsv, int width,
                          int height);
  // D3D9 SetRenderTarget(0, rt) + SetDepthStencilSurface: nullptr = back to the default target.
  // Resets the viewport to the whole target, like D3D9.
  void set_render_target(const RenderTarget* target);

  // ---- D3D9 state API (IDirect3DDevice9 method -> this method, same arguments)
  void set_render_state(std::uint32_t state, std::uint32_t value);
  std::uint32_t get_render_state(std::uint32_t state) const;
  void set_texture_stage_state(std::uint32_t stage, std::uint32_t type, std::uint32_t value);
  void set_sampler_state(std::uint32_t sampler, std::uint32_t type, std::uint32_t value);
  void set_transform(std::uint32_t which, const Matrix& m);
  const Matrix& get_transform(std::uint32_t which) const;
  void set_material(const Material& m);
  void set_light(std::uint32_t index, const Light& l);
  void light_enable(std::uint32_t index, bool enable);
  void set_texture(std::uint32_t stage, const Texture* texture);
  void set_viewport(const Viewport& vp);
  const Viewport& get_viewport() const { return viewport_; }
  bool set_fvf(std::uint32_t fvf);
  void set_vertex_declaration(const VertexLayout* layout);
  void set_stream_source(std::uint32_t stream, const VertexBuffer* vb, std::uint32_t offset,
                         std::uint32_t stride);
  void set_indices(const IndexBuffer* ib);

  // D3D9 Clear(0, NULL, flags, color, z, stencil): flags d3d9::clear::TARGET|ZBUFFER|STENCIL.
  void clear(std::uint32_t flags, std::uint32_t argb, float z, std::uint32_t stencil);

  // ---- draws (prim_count = number of primitives, as in D3D9)
  void draw_primitive(std::uint32_t type, std::uint32_t start_vertex, std::uint32_t prim_count);
  void draw_indexed_primitive(std::uint32_t type, int base_vertex, std::uint32_t min_index,
                              std::uint32_t num_vertices, std::uint32_t start_index,
                              std::uint32_t prim_count);
  void draw_primitive_up(std::uint32_t type, std::uint32_t prim_count, const void* vertices,
                         std::uint32_t stride);
  void draw_indexed_primitive_up(std::uint32_t type, std::uint32_t min_index,
                                 std::uint32_t num_vertices, std::uint32_t prim_count,
                                 const void* indices, std::uint32_t index_format,
                                 const void* vertices, std::uint32_t stride);

  // Whole-state access (D3DXSprite-style save/restore, debug overlay).
  const FfpState& state() const { return state_; }
  void set_state(const FfpState& s);
  const Texture* get_texture(std::uint32_t stage) const {
    return stage < kFfpStages ? textures_[stage] : nullptr;
  }
  // Current FVF, or 0 when a declaration (or nothing) is set.
  std::uint32_t get_fvf() const { return layout_ == &fvf_layout_ ? fvf_layout_.fvf() : 0; }
  const VertexLayout* get_vertex_declaration() const { return layout_ == &fvf_layout_ ? nullptr : layout_; }

  const FfpStats& stats() const { return stats_; }
  void reset_frame_stats();
  // States/values the emulation does not implement that were set to a non-default value, as
  // readable text ("STENCILENABLE=1"). Each is reported once.
  const std::vector<std::string>& unsupported() const { return unsupported_; }
  // Last error (shader compile, unsupported FVF, ...). Empty when none.
  const std::string& last_error() const { return last_error_; }

  ID3D11Device* d3d() const { return device_.Get(); }
  ID3D11DeviceContext* context() const { return context_.Get(); }

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;

  void report_unsupported(const std::string& what);
  bool prepare_draw(std::uint32_t type);
  void draw_vertices_up(std::uint32_t type, std::uint32_t vertex_count, const void* vertices,
                        std::uint32_t stride, const void* indices, std::uint32_t index_count,
                        std::uint32_t index_size);

  ComPtr<ID3D11Device> device_;
  ComPtr<ID3D11DeviceContext> context_;
  FfpState state_ = FfpState::defaults();
  Viewport viewport_;
  std::array<const Texture*, kFfpStages> textures_{};
  const VertexLayout* layout_ = nullptr;
  VertexLayout fvf_layout_;
  struct Stream {
    const VertexBuffer* vb = nullptr;
    std::uint32_t offset = 0, stride = 0;
  };
  std::array<Stream, 2> streams_{};
  const IndexBuffer* indices_ = nullptr;

  ID3D11RenderTargetView* default_rtv_ = nullptr;
  ID3D11DepthStencilView* default_dsv_ = nullptr;
  int default_w_ = 0, default_h_ = 0;
  ID3D11RenderTargetView* rtv_ = nullptr;
  ID3D11DepthStencilView* dsv_ = nullptr;
  int target_w_ = 0, target_h_ = 0;

  FfpStats stats_;
  std::set<std::string> unsupported_seen_;
  std::vector<std::string> unsupported_;
  std::string last_error_;
};

// Vertex count of `prim_count` primitives of a D3DPRIMITIVETYPE.
std::uint32_t vertex_count_for(std::uint32_t type, std::uint32_t prim_count);

}  // namespace fc::render
