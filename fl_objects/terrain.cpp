#include "fl_objects/terrain.h"

#include <algorithm>
#include <format>

#include "engine/core/log.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "fl_objects/scene_texture.h"

namespace fc::objects {
namespace {

using namespace render::d3d9;
constexpr const char* kHMapCpp = "D:\\LeDevelop\\LibSource\\Le3D\\Terrain\\LeHMap.cpp";

// TRIANGLESTRIP (b, 2) as a list: (b, b+1, b+2), (b+2, b+1, b+3).
void push_quad(std::vector<std::uint32_t>& out, std::uint32_t b) {
  out.insert(out.end(), {b, b + 1, b + 2, b + 2, b + 1, b + 3});
}

}  // namespace

bool Terrain::create(ID3D11Device* device, const Source& src, std::string& error) {
  device_ = device;
  t_ = src.terrain;
  lights_ = src.lights;
  const assets::FlmTerrain& t = *t_;
  const int tiles = t.tile_count();
  if (tiles <= 0 || static_cast<int>(t.vertices.size()) != tiles * 4 ||
      static_cast<int>(t.tiles.size()) != tiles) {
    error = "terrain: vertex/tile arrays do not match the grid";
    return false;
  }
  // CreateVertexBuffer(tiles * 4 * 0x20, 0, 0x112) + copy of dd61.
  std::string e;
  if (!vb_.create(device, static_cast<std::uint32_t>(t.vertices.size() * sizeof(assets::FlmVertex)),
                  t.vertices.data(), e)) {
    error = "Create Terrain Vertex Buffer FAILED! " + e;
    fc::log::linef("{}({}): {}", kHMapCpp, 0x5A0, error);
    return false;
  }
  if (!ib_.create(device, static_cast<std::uint32_t>(tiles) * 6u * 5u * 4u, fmt::INDEX32, nullptr, e)) {
    error = "terrain index buffer: " + e;
    return false;
  }
  tile_y_.resize(static_cast<std::size_t>(tiles));
  for (int i = 0; i < tiles; ++i) {
    float lo = 1e30f, hi = -1e30f;
    for (int k = 0; k < 4; ++k) {
      const float y = t.vertices[static_cast<std::size_t>(i) * 4 + k].pos[1];
      lo = std::min(lo, y);
      hi = std::max(hi, y);
    }
    if (t.tiles[i].water_quad() >= 0) lo = std::min(lo, -0.2f), hi = std::max(hi, -0.2f);
    tile_y_[i] = {lo, hi};
  }
  // Tile textures: LeTile per ITC entry (ff30 base variants, ff20 blend masks), created
  // with one mip level (LeTexture).
  for (std::size_t p = 0; p < src.tile_packs.size(); ++p) {
    TilePackTextures pack;
    if (const assets::ItfFile* itf = src.tile_packs[p]) {
      for (const assets::ItfTexture& tx : itf->base) {
        auto tex = std::make_unique<render::Texture>();
        if (!create_texture_from_file(device, tx.data, tx.name, TexLoad::OneLevel, *tex, e)) {
          warnings_.push_back(std::format("missing texture {} (tile pack {} base)", e, p));
          tex.reset();
        }
        pack.base.push_back(std::move(tex));
      }
      for (const assets::ItfTexture& tx : itf->blend) {
        auto tex = std::make_unique<render::Texture>();
        if (!create_texture_from_file(device, tx.data, tx.name, TexLoad::OneLevel, *tex, e)) {
          warnings_.push_back(std::format("missing texture {} (tile pack {} blend)", e, p));
          tex.reset();
        }
        pack.blend.push_back(std::move(tex));
      }
    } else {
      warnings_.push_back(std::format("missing texture pack {} of the tile set", p));
    }
    packs_.push_back(std::move(pack));
  }
  // Every texture a tile record names must exist (base ITF dw12/variant dw13, overlays).
  int missing = 0;
  for (int i = 0; i < tiles; ++i) {
    const assets::FlmTile& tile = t.tiles[i];
    if (!tile.drawn()) continue;
    auto has = [&](int itf, int idx, bool base) {
      if (itf < 0 || itf >= static_cast<int>(packs_.size())) return false;
      const auto& list = base ? packs_[itf].base : packs_[itf].blend;
      return idx >= 0 && idx < static_cast<int>(list.size()) && list[idx] != nullptr;
    };
    if (!has(tile.base_itf(), tile.base_variant(), true)) ++missing;
    for (int l = 0; l < 4; ++l) {
      const int m = tile.layer_mask(l);
      if (m == -1 || m == 14) break;
      if (!has(tile.layer_itf(l), m, false)) ++missing;
    }
  }
  if (missing) warnings_.push_back(std::format("missing texture: {} tile layers name no texture", missing));

  lamp_visible_.assign(lights_ ? lights_->size() : 0, 0);

  // Water: LeWaterAni (VB of the dd89 vertices) + LeWaterBase (frames).
  if (!t.water.empty() && !t.water[0].vertices.empty()) {
    const assets::FlmWater& w = t.water[0];
    if (!water_vb_.create(device, static_cast<std::uint32_t>(w.vertices.size() * sizeof(assets::FlmWaterVertex)),
                          w.vertices.data(), e) ||
        !water_ib_.create(device, static_cast<std::uint32_t>(tiles) * 6u * 4u, fmt::INDEX32, nullptr, e)) {
      error = "water buffer: " + e;
      return false;
    }
    // with the animator present (always), delay = 230 - 20 * dd80.
    if (w.has_anim) water_delay_ms_ = static_cast<std::uint32_t>(0xE6 - 0x14 * static_cast<std::int32_t>(w.anim));
    if (src.water) {
      for (const assets::ItfTexture& tx : src.water->base) {
        auto tex = std::make_unique<render::Texture>();
        if (!create_texture_from_file(device, tx.data, tx.name, TexLoad::OneLevel, *tex, e)) {
          warnings_.push_back(std::format("missing texture {} (water frame)", e));
          continue;
        }
        water_frames_.push_back(std::move(tex));
      }
    }
    if (water_frames_.empty()) warnings_.push_back("missing texture: no water animation frames (" + w.texture + ")");
  }
  // with m00 = 0.25, m21 = -0.25, m31 = grid_x * 0.25.
  water_tex_ = render::Matrix::identity();
  water_tex_.m[0][0] = 0.25f;
  water_tex_.m[2][1] = -0.25f;
  water_tex_.m[3][1] = static_cast<float>(t.grid_x) * 0.25f;
  visible_.reserve(static_cast<std::size_t>(tiles));
  return true;
}

void Terrain::cull(const std::array<Plane, 6>& frustum, const Vec3& eye) {
  visible_.clear();
  const assets::FlmTerrain& t = *t_;
  const float s = t.scale;
  for (int z = 0; z < t.grid_z; ++z) {
    for (int x = 0; x < t.grid_x; ++x) {
      const int i = z * t.grid_x + x;
      const float x0 = static_cast<float>(x) * s, x1 = static_cast<float>(x + 1) * s;
      const float z0 = static_cast<float>(z) * s, z1 = static_cast<float>(z + 1) * s;
      const float y0 = tile_y_[i][0], y1 = tile_y_[i][1];
      // the camera inside the box -> visible.
      bool in = eye.x >= x0 && eye.x <= x1 && eye.y >= y0 && eye.y <= y1 && eye.z >= z0 && eye.z <= z1;
      if (!in) {
        in = true;
        // box against the 6 planes (the farthest corner along each normal).
        for (const Plane& p : frustum) {
          const Vec3 c{p.a >= 0 ? x1 : x0, p.b >= 0 ? y1 : y0, p.c >= 0 ? z1 : z0};
          if (p.distance(c) < 0) {
            in = false;
            break;
          }
        }
      }
      if (in) visible_.push_back(i);
    }
  }
}

void Terrain::cull_none() {
  visible_.clear();
  for (int i = 0; i < t_->tile_count(); ++i) visible_.push_back(i);
}

// (first half): bucket the visible tiles.
void Terrain::bucket() {
  for (auto& b : base_buckets_) b.clear();
  for (auto& b : blend_buckets_) b.clear();
  const assets::FlmTerrain& t = *t_;
  for (int i : visible_) {
    const assets::FlmTile& tile = t.tiles[i];
    const int itf = tile.base_itf(), var = tile.base_variant();
    if (itf >= 0 && itf < kItfSlots && var >= 0 && var < kVariants) base_buckets_[itf * kVariants + var].push_back(i);
    for (int l = 0; l < 4; ++l) {
      const int m = tile.layer_mask(l);
      if (m == -1 || m == 0xE) break;
      const int litf = tile.layer_itf(l);
      if (litf >= 0 && litf < kItfSlots && m >= 0 && m < kMasks) blend_buckets_[litf * kMasks + m].push_back(i);
    }
  }
}

// (terrain part)
void Terrain::draw_tiles(render::FfpDevice& dev, bool lamps_on) {
  std::fill(lamp_visible_.begin(), lamp_visible_.end(), 0);  // records +0 = 0
  lit_tiles_.clear();
  if (visible_.empty()) return;
  bucket();
  dev.set_transform(ts::WORLD, render::Matrix::identity());
  dev.set_render_state(rs::ALPHABLENDENABLE, 1);
  dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
  dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
  dev.set_render_state(rs::ALPHATESTENABLE, 1);
  dev.set_render_state(rs::ALPHAREF, 8);
  dev.set_render_state(rs::ALPHAFUNC, cmp::GREATEREQUAL);
  if (shadow_) {  // the projected avatar shadow on stage 1 (X1, fl_sfx/shadow_texture.h)
    dev.set_texture(1, shadow_);
    dev.set_transform(ts::TEXTURE1, shadow_m_);
    dev.set_texture_stage_state(1, tss::TEXCOORDINDEX, tci::CAMERASPACEPOSITION);
    dev.set_texture_stage_state(1, tss::TEXTURETRANSFORMFLAGS, ttff::COUNT2);
    dev.set_texture_stage_state(1, tss::COLOROP, top::MODULATE);
    dev.set_texture_stage_state(1, tss::COLORARG1, ta::TEXTURE);
    dev.set_texture_stage_state(1, tss::COLORARG2, ta::CURRENT);
    dev.set_texture_stage_state(1, tss::ALPHAOP, top::DISABLE);
    dev.set_sampler_state(1, samp::ADDRESSU, taddr::BORDER);
    dev.set_sampler_state(1, samp::ADDRESSV, taddr::BORDER);
    dev.set_sampler_state(1, samp::ADDRESSW, taddr::BORDER);
    dev.set_sampler_state(1, samp::BORDERCOLOR, 0xFFFFFFFF);
  }
  dev.set_sampler_state(0, samp::ADDRESSU, taddr::CLAMP);
  dev.set_sampler_state(0, samp::ADDRESSV, taddr::CLAMP);

  // Indices of every bucket, in draw order, uploaded once.
  indices_.clear();
  struct Range {
    const render::Texture* tex;
    std::uint32_t start, count;
    bool overlay;
  };
  std::vector<Range> ranges;
  const assets::FlmTerrain& t = *t_;
  auto texture = [&](int itf, int idx, bool base) -> const render::Texture* {
    if (itf >= static_cast<int>(packs_.size())) return nullptr;
    const auto& list = base ? packs_[itf].base : packs_[itf].blend;
    return idx < static_cast<int>(list.size()) ? list[idx].get() : nullptr;
  };
  for (int itf = 0; itf < kItfSlots; ++itf) {
    for (int var = 0; var < kVariants; ++var) {
      const auto& b = base_buckets_[itf * kVariants + var];
      if (b.empty()) continue;
      const auto start = static_cast<std::uint32_t>(indices_.size());
      for (int i : b) {
        if (lamps_on && t.tiles[i].lamp_lit()) {
          lit_tiles_.push_back(i);
          const int lamp = t.tiles[i].lamp_index();
          if (lamp >= 0 && lamp < static_cast<int>(lamp_visible_.size())) lamp_visible_[lamp] = 1;
        }
        push_quad(indices_, static_cast<std::uint32_t>(i) * 4u);
      }
      ranges.push_back({texture(itf, var, true), start, static_cast<std::uint32_t>(indices_.size()) - start, false});
    }
  }
  for (int itf = 0; itf < kItfSlots; ++itf) {
    for (int m = 0; m < kMasks; ++m) {
      const auto& b = blend_buckets_[itf * kMasks + m];
      if (b.empty()) continue;
      const auto start = static_cast<std::uint32_t>(indices_.size());
      for (int i : b) push_quad(indices_, static_cast<std::uint32_t>(i) * 4u);
      ranges.push_back({texture(itf, m, false), start, static_cast<std::uint32_t>(indices_.size()) - start, true});
    }
  }
  ib_.write(dev.context(), 0, indices_.data(), static_cast<std::uint32_t>(indices_.size() * 4));

  dev.set_fvf(fvf::XYZ | fvf::NORMAL | fvf::TEX1);
  dev.set_stream_source(0, &vb_, 0, sizeof(assets::FlmVertex));
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  dev.set_texture_stage_state(0, tss::ALPHAARG2, ta::DIFFUSE);
  dev.set_indices(&ib_);
  const auto vcount = static_cast<std::uint32_t>(t.vertices.size());
  for (const Range& r : ranges) {
    if (r.overlay) dev.set_render_state(rs::LIGHTING, 1);
    dev.set_texture(0, r.tex);
    dev.draw_indexed_primitive(pt::TRIANGLELIST, 0, 0, vcount, r.start, r.count / 3);
  }
  dev.set_render_state(rs::ALPHATESTENABLE, 0);
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  dev.set_sampler_state(0, samp::ADDRESSU, taddr::WRAP);
  dev.set_sampler_state(0, samp::ADDRESSV, taddr::WRAP);
  if (shadow_) {  // SetTexture(1, NULL), stage 1 COLOROP DISABLE
    dev.set_texture(1, nullptr);
    dev.set_texture_stage_state(1, tss::COLOROP, top::DISABLE);
    dev.set_texture_stage_state(1, tss::TEXTURETRANSFORMFLAGS, ttff::DISABLE);  // (ours: the default back)
    dev.set_texture_stage_state(1, tss::TEXCOORDINDEX, 1);
  }
}

void Terrain::draw_lamp_light(render::FfpDevice& dev, const render::Texture* lightmap) {
  if (lit_tiles_.empty() || !lights_) return;
  const assets::FlmTerrain& t = *t_;
  dev.set_transform(ts::WORLD, render::Matrix::identity());
  dev.set_render_state(rs::LIGHTING, 0);
  dev.set_render_state(rs::ALPHABLENDENABLE, 1);
  dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
  dev.set_render_state(rs::DESTBLEND, blend::ONE);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  dev.set_texture(0, lightmap);
  dev.set_fvf(fvf::XYZ | fvf::TEX1);
  struct V {
    float x, y, z, u, v;
  };
  const int g = t.grid_x;
  for (int tile : lit_tiles_) {
    const int lamp = t.tiles[tile].lamp_index();
    if (lamp < 0 || lamp >= static_cast<int>(lights_->size())) continue;
    const assets::FlmLight& L = (*lights_)[lamp];
    const int first = L.cells[0].tile;
    // cell = (tile/g - first/g) * 5 - first%g + tile%g (within the lamp's 25 cells).
    const int cell = (tile / g - first / g) * 5 - first % g + tile % g;
    if (cell < 0 || cell >= 25) continue;
    const auto& uv = L.cells[cell].uv;
    V q[4];
    for (int k = 0; k < 4; ++k) {
      const auto& p = t.vertices[static_cast<std::size_t>(tile) * 4 + k].pos;
      q[k] = {p[0], p[1], p[2], uv[k * 2], uv[k * 2 + 1]};
    }
    dev.draw_primitive_up(pt::TRIANGLESTRIP, 2, q, sizeof(V));
  }
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
}

void Terrain::draw_water(render::FfpDevice& dev, const render::Matrix& view, std::uint64_t now_ms) {
  water_quads_drawn_ = 0;
  const assets::FlmTerrain& t = *t_;
  if (!water_vb_.valid()) return;
  dev.set_transform(ts::WORLD, render::Matrix::identity());
  dev.set_fvf(fvf::XYZ | fvf::NORMAL | fvf::DIFFUSE);
  dev.set_stream_source(0, &water_vb_, 0, sizeof(assets::FlmWaterVertex));
  dev.set_texture(0, water_frames_.empty() ? nullptr : water_frames_[static_cast<std::size_t>(water_frame_) % water_frames_.size()].get());
  dev.set_render_state(rs::ALPHABLENDENABLE, 1);
  dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
  dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
  dev.set_texture_stage_state(0, tss::COLOROP, top::MODULATE);
  dev.set_texture_stage_state(0, tss::COLORARG1, ta::TEXTURE);
  dev.set_texture_stage_state(0, tss::COLORARG2, ta::DIFFUSE);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::DIFFUSE);
  render::Matrix inv_view;
  render::invert(view, inv_view);
  dev.set_transform(ts::TEXTURE0, inv_view * water_tex_);
  dev.set_texture_stage_state(0, tss::TEXCOORDINDEX, tci::CAMERASPACEPOSITION);
  dev.set_texture_stage_state(0, tss::TEXTURETRANSFORMFLAGS, ttff::COUNT2);
  dev.set_sampler_state(0, samp::ADDRESSU, taddr::WRAP);
  dev.set_sampler_state(0, samp::ADDRESSV, taddr::WRAP);
  indices_.clear();
  const auto quads = static_cast<std::int32_t>(t.water[0].vertices.size() / 4);
  for (int i : visible_) {
    const bool flag = i < static_cast<int>(t.water_flags.size()) && t.water_flags[i] != 0;
    const std::int32_t q = t.tiles[i].water_quad();
    if (!flag || q < 0 || q >= quads) continue;
    push_quad(indices_, static_cast<std::uint32_t>(q) * 4u);
    ++water_quads_drawn_;
  }
  if (!indices_.empty()) {
    water_ib_.write(dev.context(), 0, indices_.data(), static_cast<std::uint32_t>(indices_.size() * 4));
    dev.set_indices(&water_ib_);
    dev.draw_indexed_primitive(pt::TRIANGLELIST, 0, 0, static_cast<std::uint32_t>(t.water[0].vertices.size()), 0,
                               static_cast<std::uint32_t>(indices_.size() / 3));
  }
  // next frame when more than the delay has passed.
  if (now_ms - water_last_ms_ > water_delay_ms_) {
    ++water_frame_;
    water_last_ms_ = now_ms;
    if (static_cast<std::size_t>(water_frame_) >= water_frames_.size()) water_frame_ = 0;
  }
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  dev.set_texture_stage_state(0, tss::TEXCOORDINDEX, 0);
  dev.set_texture_stage_state(0, tss::TEXTURETRANSFORMFLAGS, ttff::DISABLE);
}

}  // namespace fc::objects
