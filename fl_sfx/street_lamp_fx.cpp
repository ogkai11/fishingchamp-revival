#include "fl_sfx/street_lamp_fx.h"

#include <cmath>
#include <format>

#include "engine/assets/flm.h"
#include "engine/core/log.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "fl_objects/scene_texture.h"
#include "fl_objects/terrain.h"

namespace fc::sfx {

using namespace render::d3d9;
namespace ob = fc::objects;

render::Matrix lamp_texture_matrix(const render::Matrix& view, const ob::Vec3& lamp) {
  // L: rows (1,0,0), (0,0,1), (0,-1,0), translation = lamp.
  render::Matrix l;
  l.m[0][0] = 1, l.m[0][1] = 0, l.m[0][2] = 0;
  l.m[1][0] = 0, l.m[1][1] = 0, l.m[1][2] = 1;
  l.m[2][0] = 0, l.m[2][1] = -1, l.m[2][2] = 0;
  ob::set_translation(l, lamp);
  render::Matrix light_view;
  render::invert(l, light_view);
  render::Matrix p{};
  p.m[0][0] = -0.85f;             // 0xBF59999A
  p.m[1][1] = -0.85f;
  p.m[2][2] = 1.02f;              // 0x3F828F5C
  p.m[2][3] = 1.0f;
  p.m[3][2] = -0.1f;              // 0xBDCCCCCD
  p.m[3][3] = 0.0f;
  render::Matrix s;
  s.m[0][0] = 0.5f;
  s.m[1][1] = -0.5f;
  render::Matrix t;
  t.m[3][0] = 0.5f;
  t.m[3][1] = 0.5f;
  render::Matrix inv_view;
  render::invert(view, inv_view);
  return inv_view * light_view * p * s * t;
}

bool StreetLampFx::create(ID3D11Device* device, const assets::Vfs& vfs, const assets::FlmMap* map,
                          std::uint32_t wall_time) {
  map_ = map;
  bool ok = true;
  for (int i = 0; i < 9; ++i) {
    const std::string name = std::format("LIGHTMAP{:03d}.TGA", i);
    std::string err;
    lightmap_ok_[static_cast<std::size_t>(i)] =
        device && ob::load_archive_texture(device, vfs, assets::ArchiveId::Effect, name, ob::TexLoad::OneLevel,
                                           lightmaps_[static_cast<std::size_t>(i)], err);
    if (device && !lightmap_ok_[static_cast<std::size_t>(i)]) {
      log::linef("{} - Load LightMap Texture FAILED! {}", name, err);
      ok = false;
    }
  }
  // srand(time(NULL)), 10 triples.
  rnd_.srand(wall_time);
  for (auto& f : freq_) {
    f.x = static_cast<float>(rnd_.rand() % 100 - 50) * 0.01f + 5.0f;
    f.y = static_cast<float>(rnd_.rand() % 100 - 50) * 0.01f + 5.615f;
    f.z = static_cast<float>(rnd_.rand() % 100 - 50) * 0.01f + 6.6f;
  }
  buf_.assign(kBufferVerts, PointVertex{0, 0, 0, 0});
  return ok;
}

void StreetLampFx::draw_moths(render::FfpDevice& dev, const ob::Terrain& terrain, const ob::Vec3& eye) {
  if (!map_) return;
  std::fill(buf_.begin(), buf_.end(), PointVertex{0, 0, 0, 0});  // rep stos 0xC8 dwords
  int total = 0, block = 0;
  const auto& lamps = map_->lights;
  for (int i = 0; i < static_cast<int>(lamps.size()); ++i) {
    if (!terrain.lamp_visible(i)) continue;  // record +0
    const auto& L = lamps[static_cast<std::size_t>(i)];
    const ob::Vec3 pos{L.position.x, L.position.y, L.position.z};
    if (kRangeSq < ob::length_sq(pos - eye)) continue;
    if (block >= kBufferVerts / kBlock) break;  // A-X1-05 (the original overruns its buffer)
    const int k = rnd_.rand() % 4 + 6;
    total += k;
    for (int j = 0; j < k && j < kTriples; ++j) {
      const ob::Vec3& f = freq_[static_cast<std::size_t>(j)];
      PointVertex& v = buf_[static_cast<std::size_t>(block * kBlock + j)];
      v.x = std::sin(moth_t_ * f.x) * 0.5f + pos.x;
      v.y = std::sin(moth_t_ * f.y) * 0.5f + pos.y;
      v.z = std::sin(moth_t_ * f.z) * 0.5f + pos.z;
      v.color = kMothColor;
    }
    ++block;
    ++lamps_with_moths_;
  }
  if (total <= 0) return;
  total = std::min(total, kBufferVerts);
  dev.set_transform(ts::WORLD, render::Matrix{});
  dev.set_render_state(rs::LIGHTING, 0);
  dev.set_render_state(rs::POINTSPRITEENABLE, 1);
  dev.set_render_state(rs::POINTSCALEENABLE, 1);
  dev.set_render_state(rs::POINTSIZE, render::float_bits(kMothSize));
  dev.set_render_state(rs::POINTSIZE_MIN, 0);
  dev.set_render_state(rs::POINTSCALE_A, 0);
  dev.set_render_state(rs::POINTSCALE_B, 0);
  dev.set_render_state(rs::POINTSCALE_C, render::float_bits(1.0f));
  dev.set_fvf(fvf::XYZ | fvf::DIFFUSE);
  dev.set_texture(0, nullptr);
  dev.draw_primitive_up(pt::POINTLIST, static_cast<std::uint32_t>(total), buf_.data(), sizeof(PointVertex));
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_render_state(rs::POINTSPRITEENABLE, 0);
  dev.set_render_state(rs::POINTSCALEENABLE, 0);
  moths_drawn_ += total;
}

std::optional<ob::Vec3> StreetLampFx::lamp_for(const ob::Vec3& pos) const {
  if (!map_) return std::nullopt;
  const auto& t = map_->terrain;
  const int x = static_cast<int>(std::floor(pos.x));
  const int z = static_cast<int>(std::floor(pos.z));
  if (x < 0 || z < 0 || x >= t.grid_x || z >= t.grid_z) return std::nullopt;
  const std::size_t tile = static_cast<std::size_t>(z) * static_cast<std::size_t>(t.grid_x) + static_cast<std::size_t>(x);
  if (tile >= t.tiles.size()) return std::nullopt;
  const int lamp = t.tiles[tile].lamp_index();
  if (lamp < 0 || lamp >= static_cast<int>(map_->lights.size())) return std::nullopt;
  const auto& p2 = map_->lights[static_cast<std::size_t>(lamp)].position2;
  return ob::Vec3{p2.x, p2.y, p2.z};
}

bool StreetLampFx::begin_avatar(render::FfpDevice& dev, const render::Matrix& view, const ob::Vec3& pos,
                                int lightmap_index, bool lamps_on) {
  if (!lamps_on || lightmap_index < 0 || lightmap_index > 8) return false;
  const auto lamp = lamp_for(pos);
  if (!lamp) return false;
  const auto li = static_cast<std::size_t>(lightmap_index);
  dev.set_texture(1, lightmap_ok_[li] ? &lightmaps_[li] : nullptr);
  dev.set_transform(ts::TEXTURE1, lamp_texture_matrix(view, *lamp));
  dev.set_render_state(rs::LIGHTING, 0);
  dev.set_texture_stage_state(1, tss::TEXCOORDINDEX, tci::CAMERASPACEPOSITION);
  dev.set_texture_stage_state(1, tss::TEXTURETRANSFORMFLAGS, ttff::COUNT4 | ttff::PROJECTED);
  dev.set_texture_stage_state(1, tss::COLOROP, top::MODULATE);
  dev.set_texture_stage_state(1, tss::COLORARG1, ta::TEXTURE);
  dev.set_texture_stage_state(1, tss::COLORARG2, ta::CURRENT);
  dev.set_sampler_state(1, samp::ADDRESSU, taddr::CLAMP);
  dev.set_sampler_state(1, samp::ADDRESSV, taddr::CLAMP);
  dev.set_sampler_state(1, samp::ADDRESSW, taddr::CLAMP);
  dev.set_texture_stage_state(1, tss::ALPHAOP, top::DISABLE);
  ++lit_avatars_;
  return true;
}

void StreetLampFx::end_avatar(render::FfpDevice& dev) {
  dev.set_texture(1, nullptr);
  dev.set_render_state(rs::LIGHTING, 1);
  // Not in the original (it leaves stage 1 = MODULATE with no texture, which reads white,
  // A-R1-02): turned off here so later passes that do not set stage 1 see the default.
  dev.set_texture_stage_state(1, tss::COLOROP, top::DISABLE);
  dev.set_texture_stage_state(1, tss::TEXTURETRANSFORMFLAGS, ttff::DISABLE);
  dev.set_texture_stage_state(1, tss::TEXCOORDINDEX, 1);
}

}  // namespace fc::sfx
