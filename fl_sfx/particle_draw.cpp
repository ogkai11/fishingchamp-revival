#include "fl_sfx/particle_draw.h"

#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"

namespace fc::sfx {

using namespace render::d3d9;

namespace {

// The shared point-sprite block.
void point_states(render::FfpDevice& dev, float size) {
  dev.set_render_state(rs::POINTSPRITEENABLE, 1);
  dev.set_render_state(rs::POINTSCALEENABLE, 1);
  dev.set_render_state(rs::POINTSIZE, render::float_bits(size));
  dev.set_render_state(rs::POINTSIZE_MIN, 0);
  dev.set_render_state(rs::POINTSCALE_A, 0);
  dev.set_render_state(rs::POINTSCALE_B, 0);
  dev.set_render_state(rs::POINTSCALE_C, render::float_bits(1.0f));  // 0x3F800000
  dev.set_fvf(fvf::XYZ | fvf::DIFFUSE);                              // 0x42
}

}  // namespace

bool draw_points(render::FfpDevice& dev, const ParticleSystem& ps, const render::Texture* texture,
                 PointStyle style, std::vector<PointVertex>& scratch) {
  const auto parts = ps.particles();
  if (parts.empty() || ps.count() < 1) return false;
  scratch.resize(parts.size());
  for (std::size_t i = 0; i < parts.size(); ++i) {
    const Particle& p = parts[i];
    scratch[i] = {p.position.x, p.position.y, p.position.z, p.color};
  }
  if (style == PointStyle::kSnow) dev.set_transform(ts::WORLD, render::Matrix::identity());
  dev.set_render_state(rs::LIGHTING, 0);
  dev.set_render_state(rs::ZWRITEENABLE, 0);
  dev.set_render_state(rs::ALPHABLENDENABLE, 1);
  dev.set_render_state(rs::SRCBLEND, blend::ONE);
  dev.set_render_state(rs::DESTBLEND, blend::ONE);
  if (style != PointStyle::kCooker) {
    dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
    dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::DIFFUSE);
  }
  point_states(dev, ps.def().point_size);
  dev.set_texture(0, texture);
  dev.draw_primitive_up(pt::POINTLIST, static_cast<std::uint32_t>(scratch.size()), scratch.data(),
                        sizeof(PointVertex));
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_render_state(rs::ZWRITEENABLE, 1);
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  dev.set_render_state(rs::POINTSPRITEENABLE, 0);
  dev.set_render_state(rs::POINTSCALEENABLE, 0);
  if (style == PointStyle::kSnow) {
    dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
    dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
  }
  if (style != PointStyle::kCooker) {
    dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
    dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  }
  return true;
}

}  // namespace fc::sfx
