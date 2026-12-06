#include "fl_sfx/shadow_texture.h"

#include <algorithm>
#include <climits>

#include "engine/core/log.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "fl_objects/camera.h"
#include "fl_objects/terrain.h"

namespace fc::sfx {

using namespace render::d3d9;
namespace ob = fc::objects;

std::uint32_t shadow_grey(float t) {
  // (x87 compares against 6, 12, 18, 24; ftol = truncation)
  float v;
  if (t < 6.0f) {
    v = 230.0f - t * (1.0f / 6.0f) * 20.0f;
  } else if (t < 12.0f) {
    v = 210.0f - (t - 6.0f) * (1.0f / 6.0f) * 60.0f;
  } else if (t < 18.0f) {
    v = (t - 12.0f) * (1.0f / 6.0f) * 60.0f + 150.0f;
  } else if (t < 24.0f) {
    v = (t - 18.0f) * (1.0f / 6.0f) * 20.0f + 210.0f;
  } else {
    v = 230.0f - t * (1.0f / 6.0f) * 20.0f;                // (t >= 24)
  }
  const auto g = static_cast<std::uint32_t>(static_cast<std::int32_t>(v)) & 0xFFu;
  return (g << 16) | (g << 8) | g;
}

int visible_extent(const ob::Terrain& terrain) {
  const auto& tiles = terrain.visible_tiles();
  const int w = terrain.data().grid_x;
  if (tiles.empty() || w <= 0) return 0;
  int x0 = INT_MAX, x1 = INT_MIN, z0 = INT_MAX, z1 = INT_MIN;
  for (int i : tiles) {
    const int x = i % w, z = i / w;
    x0 = std::min(x0, x);
    x1 = std::max(x1, x);
    z0 = std::min(z0, z);
    z1 = std::max(z1, z);
  }
  return std::max(x1 - x0, z1 - z0);
}

namespace {

// (D3DXMatrixLookAtLH)
render::Matrix look_at(const ob::Vec3& eye, const ob::Vec3& at, const ob::Vec3& up) {
  const ob::Vec3 z = ob::normalize(at - eye);
  const ob::Vec3 x = ob::normalize(ob::cross(up, z));
  const ob::Vec3 y = ob::normalize(ob::cross(z, x));
  render::Matrix m;
  m.m[0][0] = x.x, m.m[1][0] = x.y, m.m[2][0] = x.z;
  m.m[0][1] = y.x, m.m[1][1] = y.y, m.m[2][1] = y.z;
  m.m[0][2] = z.x, m.m[1][2] = z.y, m.m[2][2] = z.z;
  m.m[0][3] = m.m[1][3] = m.m[2][3] = 0;
  m.m[3][0] = -ob::dot(x, eye);
  m.m[3][1] = -ob::dot(y, eye);
  m.m[3][2] = -ob::dot(z, eye);
  m.m[3][3] = 1;
  return m;
}

// (l, r, b, t, zn, zf)
render::Matrix ortho_off_center(float l, float r, float b, float t, float zn, float zf) {
  render::Matrix m;
  m.m[0][0] = 2.0f / (r - l);
  m.m[1][1] = 2.0f / (b - t);
  m.m[2][2] = 1.0f / (zf - zn);
  m.m[3][0] = (l + r) / (l - r);
  m.m[3][1] = (b + t) / (t - b);
  m.m[3][2] = zn / (zn - zf);
  m.m[3][3] = 1.0f;
  return m;
}

}  // namespace

bool shadow_matrices(const render::Matrix& camera_view, const ob::Vec3& eye, const ob::Vec3& dir, ob::Vec3 d,
                     int extent, ShadowMatrices& out) {
  if (extent < 1) return false;
  if (0.0f < d.y) d.y = -d.y;
  const float s = -(eye.y / dir.y);
  const ob::Vec3 g = eye + dir * s;
  if (-0.9f < d.y) {
    d.y = -0.9f;
    d = ob::normalize(d);
  }
  const ob::Vec3 light_eye = g + (d * -1.0f) * 30.0f;  // (negate), (* 30)
  out.view = look_at(light_eye, g, {0.0f, 1.0f, 0.0f});
  const int h = (extent + 4) / 2;
  out.proj = ortho_off_center(static_cast<float>(-h), static_cast<float>(h), static_cast<float>(h),
                              static_cast<float>(-h), 3.0f, 70.0f);
  render::Matrix inv_view;
  render::invert(camera_view, inv_view);
  render::Matrix scale;
  scale.m[0][0] = 0.5f;
  scale.m[1][1] = -0.5f;
  render::Matrix bias;
  bias.m[3][0] = 0.5f;
  bias.m[3][1] = 0.5f;
  out.tex = inv_view * out.view * out.proj * scale * bias;
  return true;
}

bool ShadowTexture::create(ID3D11Device* device, std::string& error) {
  // The original renders into an R5G6B5 texture; ours is A8R8G8B8 (the grey survives either way
  // to within the 5/6-bit steps, ASSUMPTION A-X1-04).
  if (!rt_.create(device, kSize, kSize, true, error)) {
    log::line("D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_SFX\\FLShadowTexture.cpp(66): ERROR: Create Shadow Texture FAILED! " + error);
    return false;
  }
  return true;
}

bool ShadowTexture::render(render::FfpDevice& dev, const ob::FLCamera& camera, const ob::Vec3& sun_dir, int extent,
                           const std::function<void(render::FfpDevice&)>& draw_casters) {
  if (!rt_.valid()) return false;
  const render::Matrix cam_view = camera.view();
  const render::Matrix cam_proj = camera.projection();
  if (!shadow_matrices(cam_view, camera.eye(), camera.dir(), sun_dir, extent, m_)) return false;
  dev.set_transform(ts::VIEW, m_.view);
  dev.set_transform(ts::PROJECTION, m_.proj);
  dev.set_render_target(&rt_);
  dev.clear(clear::TARGET, 0xFFFFFFFF, 1.0f, 0);
  dev.set_render_state(rs::ZENABLE, 0);
  dev.set_render_state(rs::LIGHTING, 0);
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  dev.set_render_state(rs::TEXTUREFACTOR, grey_);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::COLORARG1, ta::TFACTOR);
  dev.set_texture_stage_state(0, tss::COLOROP, top::SELECTARG1);
  if (draw_casters) draw_casters(dev);
  dev.set_render_target(nullptr);
  dev.set_render_state(rs::ZENABLE, 1);
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_render_state(rs::CULLMODE, cull::CCW);
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  dev.set_texture_stage_state(0, tss::COLOROP, top::MODULATE);
  dev.set_texture_stage_state(0, tss::COLORARG1, ta::TEXTURE);
  dev.set_texture_stage_state(0, tss::COLORARG2, ta::CURRENT);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  dev.set_render_state(rs::TEXTUREFACTOR, 0xFFFFFFFF);
  // tail: the camera's VIEW and PROJECTION again.
  dev.set_transform(ts::VIEW, cam_view);
  dev.set_transform(ts::PROJECTION, cam_proj);
  ++renders_;
  return true;
}

}  // namespace fc::sfx
