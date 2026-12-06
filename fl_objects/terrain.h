// LeHMap (Le3D\Terrain\LeHMap.cpp): the map terrain at draw time. Phase R3.
// This is the default terrain path, MapOption = 0 (registry HKLM\Software\BETO\FishingOn
// \MapOption, read and written 0 on first run, passed to LeNewMap
// as). MapOption = 1 selects the LeNewMap two-stream tile-group mesh
// which is not ported (ASSUMPTION A-R3-01).
//
// Per frame (called by FLTerrain as (0, 1)):
//   cull quadtree walk -> the visible leaves (= tiles); here: every tile
//              whose box (x..x+1, its height range, z..z+1) is inside the frustum (A-R3-02)
//   sky LeSkyBox when at least one tile is visible (drawn by WorldScene)
//   states     ALPHABLEND on (SRCALPHA, INVSRCALPHA), ALPHATEST on (ref 8, GREATEREQUAL),
//              sampler 0 CLAMP
//   bucket the visible tiles: base bucket (ITF dw12, variant dw13), overlay buckets
//              (ITF dw4+l, mask dw8+l) until mask -1 or 14; then FVF 0x112, stream = terrain VB,
//              stage 0 alpha = TEXTURE, and per bucket: SetTexture(ITF.base[variant] or
//              ITF.blend[mask]) + one TRIANGLESTRIP (tile*4, 2) per tile. Base buckets first (ITF
//              0..4, variant 0..3), then overlays (ITF 0..4, mask 0..13, LIGHTING on). While the
//              lamps are on, visible tiles with dw14 = 1 go to the lamp list and mark their lamp
//              (dw15) "visible this frame" (record +0, the "enabled" field of FLM aa00).
//   restore    ALPHATEST off, ALPHABLEND off, sampler 0 WRAP
//   objects (MapObjects, drawn by WorldScene)
//   lamp ground light: every listed tile again with LIGHTMAP00n.TGA, UVs from the lamp's
//              5x5 cell table, LIGHTING off, blend SRCALPHA/ONE
// Water (called by the MainGame render after the avatars): the first
// water body's quads (FVF 0x52) under the visible tiles whose dd72 flag is set, texture = the
// current animation frame, alpha = vertex alpha, texture coordinates = camera-space position *
// inverse(view) * M (u = x / 4, v = y - z / 4 + grid / 4: set).
// Frames advance when more than 230 - 20 * dd80 ms have passed (delay).
//
// Each tile is one TRIANGLESTRIP draw in the original. We draw each bucket with one indexed
// TRIANGLELIST of the same triangles in the same order (same states, same result).
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "engine/assets/flm.h"
#include "engine/assets/itf.h"
#include "engine/render/buffers.h"
#include "engine/render/texture.h"
#include "fl_objects/le3d_math.h"

namespace fc::render {
class FfpDevice;
}

namespace fc::objects {

// One texture pack of the tile set (LeTile, 0xF20 bytes in the original).
struct TilePackTextures {
  std::vector<std::unique_ptr<render::Texture>> base;   // (ff30)
  std::vector<std::unique_ptr<render::Texture>> blend;  // (ff20)
};

class Terrain {
 public:
  struct Source {
    const assets::FlmTerrain* terrain = nullptr;
    const std::vector<assets::FlmLight>* lights = nullptr;
    std::vector<const assets::ItfFile*> tile_packs;  // ITC order; nullptr = the pack did not load
    const assets::ItfFile* water = nullptr;           // the first water body's frames
  };

  bool create(ID3D11Device* device, const Source& src, std::string& error);

  // (+ the list reset).
  void cull(const std::array<Plane, 6>& frustum, const Vec3& eye);
  // Everything visible (tools / tests that look at the whole map).
  void cull_none();
  int visible_tile_count() const { return static_cast<int>(visible_.size()); }
  const std::vector<int>& visible_tiles() const { return visible_; }

  // state setup +. `lamps_on`.
  void draw_tiles(render::FfpDevice& dev, bool lamps_on);
  // X1: (the avatar shadow texture of FLShadowTexture) and (its
  // texture matrix): stage 1 of the tile draw while set; null = no shadow.
  void set_shadow(const render::Texture* tex, const render::Matrix& tex_matrix) {
    shadow_ = tex;
    shadow_m_ = tex_matrix;
  }
  // `lightmap` (may be null).
  void draw_lamp_light(render::FfpDevice& dev, const render::Texture* lightmap);
  // (also advances the animation like does after the draw).
  void draw_water(render::FfpDevice& dev, const render::Matrix& view, std::uint64_t now_ms);

  // records: lamp i was seen this frame (set by draw_tiles while the lamps are on).
  bool lamp_visible(int lamp) const { return lamp >= 0 && lamp < static_cast<int>(lamp_visible_.size()) && lamp_visible_[lamp]; }
  int lamp_count() const { return static_cast<int>(lamp_visible_.size()); }
  int lit_tile_count() const { return static_cast<int>(lit_tiles_.size()); }
  int water_frame() const { return water_frame_; }
  // the water body's current frame texture (null without water).
  const render::Texture* water_texture() const {
    return water_frames_.empty() ? nullptr
                                 : water_frames_[static_cast<std::size_t>(water_frame_) % water_frames_.size()].get();
  }
  std::uint32_t water_delay_ms() const { return water_delay_ms_; }
  int water_quads_drawn() const { return water_quads_drawn_; }
  const std::vector<std::string>& warnings() const { return warnings_; }

  const assets::FlmTerrain& data() const { return *t_; }

 private:
  void bucket();  // the list-building half

  ID3D11Device* device_ = nullptr;
  const assets::FlmTerrain* t_ = nullptr;
  const std::vector<assets::FlmLight>* lights_ = nullptr;
  render::VertexBuffer vb_;        // dd61 vertices, FVF 0x112
  render::IndexBuffer ib_;         // per-frame bucket indices (our batching)
  std::vector<std::array<float, 2>> tile_y_;  // min/max height of each tile (culling)
  std::vector<TilePackTextures> packs_;       // tile set
  std::vector<int> visible_;
  std::vector<int> lit_tiles_;
  std::vector<std::uint8_t> lamp_visible_;    // records, field +0
  // Buckets (5 ITF x 4 variants, 5 ITF x 14 masks), tile lists.
  static constexpr int kItfSlots = 5, kVariants = 4, kMasks = 14;
  std::array<std::vector<int>, kItfSlots * kVariants> base_buckets_;
  std::array<std::vector<int>, kItfSlots * kMasks> blend_buckets_;
  std::vector<std::uint32_t> indices_;
  const render::Texture* shadow_ = nullptr;  // (X1)
  render::Matrix shadow_m_;                  // (X1)

  // Water (LeWaterAni, 0x264 bytes).
  render::VertexBuffer water_vb_;
  render::IndexBuffer water_ib_;
  std::vector<std::unique_ptr<render::Texture>> water_frames_;
  int water_frame_ = 0;
  std::uint64_t water_last_ms_ = 0;
  std::uint32_t water_delay_ms_ = 50;
  int water_quads_drawn_ = 0;
  render::Matrix water_tex_;
  std::vector<std::string> warnings_;
};

}  // namespace fc::objects
