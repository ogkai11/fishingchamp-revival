#include "engine/render/sprite2d.h"

namespace fc::render {

using namespace d3d9;

Matrix Sprite2D::projection_for(const Viewport& vp) {
  // (D3DXSprite::Begin), same arithmetic as the float code there.
  const float inv_w = 1.0f / static_cast<float>(vp.width);
  const float inv_h = 1.0f / static_cast<float>(vp.height);
  Matrix m;
  for (auto& row : m.m)
    for (float& v : row) v = 0.0f;
  m.m[0][0] = inv_w + inv_w;
  m.m[1][1] = inv_h * -2.0f;
  m.m[2][2] = 1.0f;
  m.m[3][3] = 1.0f;
  m.m[3][0] = (static_cast<float>(vp.x) * inv_w * -2.0f - inv_w) - 1.0f;
  m.m[3][1] = (static_cast<float>(vp.y) + static_cast<float>(vp.y) + 1.0f) * inv_h + 1.0f;
  return m;
}

void Sprite2D::apply_state() {
  FfpDevice& d = device_;
  if (!(flags_ & kDoNotModifyRenderState)) {
    // state block 1 (always applied).
    d.set_render_state(rs::FILLMODE, fill::SOLID);
    d.set_render_state(rs::SHADEMODE, shade::GOURAUD);
    d.set_render_state(rs::CULLMODE, cull::NONE);
    d.set_render_state(rs::WRAP0, 0);
    d.set_render_state(rs::CLIPPING, 1);
    d.set_render_state(rs::VERTEXBLEND, 0);
    d.set_render_state(rs::CLIPPLANEENABLE, 0);
    d.set_render_state(rs::INDEXEDVERTEXBLENDENABLE, 0);
    d.set_render_state(rs::ENABLEADAPTIVETESSELLATION, 0);
    d.set_render_state(rs::SRGBWRITEENABLE, 0);
    d.set_render_state(rs::COLORWRITEENABLE, 0xF);
    d.set_render_state(rs::FOGENABLE, 0);
    d.set_render_state(rs::RANGEFOGENABLE, 0);
    d.set_render_state(rs::SPECULARENABLE, 0);
    d.set_render_state(rs::STENCILENABLE, 0);
    d.set_render_state(rs::LIGHTING, 0);
    d.set_render_state(rs::DIFFUSEMATERIALSOURCE, mcs::COLOR1);
    d.set_texture_stage_state(0, tss::COLOROP, top::MODULATE);
    d.set_texture_stage_state(0, tss::COLORARG1, ta::TEXTURE);
    d.set_texture_stage_state(0, tss::COLORARG2, ta::DIFFUSE);
    d.set_texture_stage_state(0, tss::ALPHAOP, top::MODULATE);
    d.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
    d.set_texture_stage_state(0, tss::ALPHAARG2, ta::DIFFUSE);
    d.set_texture_stage_state(0, tss::TEXCOORDINDEX, 0);
    d.set_texture_stage_state(0, tss::TEXTURETRANSFORMFLAGS, ttff::DISABLE);
    d.set_texture_stage_state(1, tss::COLOROP, top::DISABLE);
    d.set_texture_stage_state(1, tss::ALPHAOP, top::DISABLE);
    d.set_sampler_state(0, samp::ADDRESSU, taddr::CLAMP);
    d.set_sampler_state(0, samp::ADDRESSV, taddr::CLAMP);
    // filters from the device caps; LINEAR on any device that
    // supports it, MaxAnisotropy 1. ASSUMPTION A-R1-01 (docs/ffp_states.md).
    d.set_sampler_state(0, samp::MAGFILTER, texf::LINEAR);
    d.set_sampler_state(0, samp::MINFILTER, texf::LINEAR);
    d.set_sampler_state(0, samp::MIPFILTER, texf::LINEAR);
    d.set_sampler_state(0, samp::MIPMAPLODBIAS, 0);
    d.set_sampler_state(0, samp::MAXMIPLEVEL, 0);
    d.set_sampler_state(0, samp::MAXANISOTROPY, 1);
    if (flags_ & kAlphaBlend) {
      // State block 2 (D3DXSPRITE_ALPHABLEND).
      d.set_render_state(rs::ALPHATESTENABLE, 1);
      d.set_render_state(rs::ALPHAREF, 0);
      d.set_render_state(rs::ALPHAFUNC, cmp::GREATER);
      d.set_render_state(rs::ALPHABLENDENABLE, 1);
      d.set_render_state(rs::SEPARATEALPHABLENDENABLE, 0);
      d.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
      d.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
      d.set_render_state(rs::BLENDOP, blendop::ADD);
    }
  }
  if (!(flags_ & kObjectSpace)) {
    d.set_transform(ts::WORLD, Matrix::identity());
    d.set_transform(ts::VIEW, Matrix::identity());
    d.set_transform(ts::PROJECTION, projection_for(d.get_viewport()));
  }
}

void Sprite2D::begin(std::uint32_t flags) {
  flags_ = flags;
  active_ = true;
  transform_ = Matrix::identity();
  batch_.clear();
  batch_texture_ = nullptr;
  if (!(flags_ & kDoNotSaveState)) {
    saved_ = device_.state();
    saved_viewport_ = device_.get_viewport();
    saved_texture_ = device_.get_texture(0);
    saved_fvf_ = device_.get_fvf();
    saved_decl_ = device_.get_vertex_declaration();
  }
  apply_state();
}

void Sprite2D::draw(const Texture* texture, const SpriteRect* src, const SpriteVec3* center,
                    const SpriteVec3* position, std::uint32_t color) {
  if (!active_ || !texture || !texture->valid()) return;
  if (texture != batch_texture_) {
    flush();
    batch_texture_ = texture;
  }
  SpriteRect r = src ? *src : SpriteRect{0, 0, texture->width(), texture->height()};
  const SpriteVec3 c = center ? *center : SpriteVec3{};
  const SpriteVec3 p = position ? *position : SpriteVec3{};
  const float w = static_cast<float>(r.right - r.left);
  const float h = static_cast<float>(r.bottom - r.top);
  const float tw = static_cast<float>(texture->width());
  const float th = static_cast<float>(texture->height());
  const float u0 = static_cast<float>(r.left) / tw, u1 = static_cast<float>(r.right) / tw;
  const float v0 = static_cast<float>(r.top) / th, v1 = static_cast<float>(r.bottom) / th;
  const float x0 = p.x - c.x, y0 = p.y - c.y, z = p.z - c.z;
  auto corner = [&](float x, float y, float u, float v) {
    const auto& m = transform_.m;
    Vertex vx;
    vx.x = x * m[0][0] + y * m[1][0] + z * m[2][0] + m[3][0];
    vx.y = x * m[0][1] + y * m[1][1] + z * m[2][1] + m[3][1];
    vx.z = x * m[0][2] + y * m[1][2] + z * m[2][2] + m[3][2];
    vx.color = color;
    vx.u = u;
    vx.v = v;
    batch_.push_back(vx);
  };
  // Vertex order of the D3DX sprite index buffer (v, v+1, v+2, v+2, v+1, v+3).
  corner(x0, y0, u0, v0);
  corner(x0 + w, y0, u1, v0);
  corner(x0, y0 + h, u0, v1);
  corner(x0 + w, y0 + h, u1, v1);
}

void Sprite2D::flush() {
  if (batch_.empty() || !batch_texture_) {
    batch_.clear();
    return;
  }
  device_.set_texture(0, batch_texture_);
  device_.set_fvf(fvf::XYZ | fvf::DIFFUSE | fvf::TEX1);
  const std::uint32_t quads = static_cast<std::uint32_t>(batch_.size() / 4);
  std::vector<std::uint16_t> idx;
  idx.reserve(static_cast<size_t>(quads) * 6);
  for (std::uint32_t q = 0; q < quads; ++q) {
    const auto v = static_cast<std::uint16_t>(q * 4);
    for (std::uint16_t k : {std::uint16_t(0), std::uint16_t(1), std::uint16_t(2), std::uint16_t(2),
                            std::uint16_t(1), std::uint16_t(3)})
      idx.push_back(static_cast<std::uint16_t>(v + k));
  }
  device_.draw_indexed_primitive_up(pt::TRIANGLELIST, 0, static_cast<std::uint32_t>(batch_.size()),
                                    quads * 2, idx.data(), fmt::INDEX16, batch_.data(), sizeof(Vertex));
  batch_.clear();
}

void Sprite2D::end() {
  if (!active_) return;
  flush();
  if (!(flags_ & kDoNotSaveState)) {
    device_.set_state(saved_);
    device_.set_viewport(saved_viewport_);
    device_.set_texture(0, saved_texture_);
    if (saved_fvf_) device_.set_fvf(saved_fvf_);
    else device_.set_vertex_declaration(saved_decl_);
  }
  active_ = false;
}

}  // namespace fc::render
