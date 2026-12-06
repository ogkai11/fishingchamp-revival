#include "fl_objects/cork_window.h"

#include <algorithm>
#include <cmath>

#include "engine/assets/vfs.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "engine/render/model.h"
#include "fl_objects/scene_texture.h"

namespace fc::objects {
namespace {

using namespace render::d3d9;

constexpr float kWaterY = -0.2f;
constexpr float kTargetScale = 0.7f;
constexpr float kTargetDrop = 0.2f;
constexpr float kEyeDistance = 1.0f;
constexpr float kDayFrom = 6.99f, kDayTo = 19.51f;
constexpr float kBackHalfW = 0.5f, kBackZ = -0.9f;  // quad, local x / z (0xBF666666)
constexpr float kBackTop = 0.6f, kBackBottom = -0.8f;  // 0.6 / - 0.8
constexpr float kBackU = 0.4f;              // 0x3ECCCCCD
constexpr float kPlaneHalfX = 0.27f;        // quad, x -+ 0.27
constexpr float kPlaneHalfZ = 0.2f;         //               z -+ 0.2 (around the cork)
constexpr std::uint32_t kFvfBackdrop = fvf::XYZ | fvf::DIFFUSE | fvf::TEX1;  // 0x142
constexpr std::uint32_t kFvfSprite = fvf::XYZRHW | fvf::TEX1;                // 0x104

Vec3 translation(const render::Matrix& m) { return {m.m[3][0], m.m[3][1], m.m[3][2]}; }

// the rotation part (translation zeroed).
render::Matrix rotation_part(const render::Matrix& m) {
  render::Matrix r = m;
  r.m[3][0] = r.m[3][1] = r.m[3][2] = 0.0f;
  r.m[0][3] = r.m[1][3] = r.m[2][3] = 0.0f;
  r.m[3][3] = 1.0f;
  return r;
}

std::uint8_t channel(float c) {  // (_ftol) of c * 255
  return static_cast<std::uint8_t>(static_cast<std::int32_t>(c * 255.0f) & 0xFF);
}

}  // namespace

CorkWindowCamera cork_window_camera(const render::Matrix& cast_world, const Vec3& cork, float half_height) {
  CorkWindowCamera c;
  // the target keeps the cork's x / z, y = h * 0.7 - 0.2.
  c.target = {cork.x, half_height * kTargetScale - kTargetDrop, cork.z};
  render::Matrix m = cast_world;  // with the target as translation
  set_translation(m, c.target);
  const render::Matrix w = rotation_x(kCorkWindowTilt * 0.017453292519943295f) * m;
  const Vec3 row2{w.m[2][0], w.m[2][1], w.m[2][2]};
  c.eye = c.target + row2 * kEyeDistance;
  const float eye[3] = {c.eye.x, c.eye.y, c.eye.z};
  const float at[3] = {c.target.x, c.target.y, c.target.z};
  const float up[3] = {0.0f, 1.0f, 0.0f};
  c.view = render::look_at_lh(eye, at, up);
  return c;
}

render::Matrix cork_window_projection() {
  // m00 = cot(fov / 2) * aspect, m11 = cot(fov / 2) == D3DX's fov-LH with 1 / aspect.
  return render::perspective_fov_lh(kCorkWindowFov, 1.0f / kCorkWindowAspect, kCorkWindowNear, kCorkWindowFar);
}

std::uint32_t cork_window_colour(float game_hour, bool aquarium, const Rgb& ambient) {
  if (aquarium || (kDayFrom < game_hour && game_hour < kDayTo)) return 0xFFFFFFFFu;
  return 0xFF000000u | (static_cast<std::uint32_t>(channel(ambient.r)) << 16) |
         (static_cast<std::uint32_t>(channel(ambient.g)) << 8) | channel(ambient.b);
}

std::array<CorkWindow::Vertex, 4> cork_window_water_plane(const render::Matrix& cast_world, const Vec3& cork,
                                                         std::uint32_t colour) {
  // each corner is (cork x -+ 0.27, -0.2, cork z -+ 0.2) minus the cork
  // model's translation, turned by the cast world's rotation, plus the
  // translation again.
  const render::Matrix r = rotation_part(cast_world);
  const float dx[4] = {-kPlaneHalfX, -kPlaneHalfX, kPlaneHalfX, kPlaneHalfX};
  const float dz[4] = {-kPlaneHalfZ, kPlaneHalfZ, -kPlaneHalfZ, kPlaneHalfZ};
  const float uv[4][2] = {{0.0f, 1.0f}, {0.0f, 0.0f}, {kBackU, 1.0f}, {kBackU, 0.0f}};
  std::array<CorkWindow::Vertex, 4> out{};
  for (int i = 0; i < 4; ++i) {
    const Vec3 p = transform_coord({dx[i], kWaterY - cork.y, dz[i]}, r) + cork;
    out[static_cast<std::size_t>(i)] = {p.x, p.y, p.z, colour, uv[i][0], uv[i][1]};
  }
  return out;
}

bool CorkWindow::create(ID3D11Device* device, const assets::Vfs& vfs, std::string& error) {
  proj_ = cork_window_projection();
  set_frame_pos(frame_x_, frame_y_);
  // CORKMINIWINDOW.TGA (Interface.IGD).
  if (!device) return true;  // logic-only runs
  return load_archive_texture(device, vfs, assets::ArchiveId::Interface, "CORKMINIWINDOW.TGA", TexLoad::OneLevel,
                              sprite_tex_, error);
}

// (+ on the sprite).
void CorkWindow::set_frame_pos(int x, int y) {
  frame_x_ = x;
  frame_y_ = y;
  viewport_.x = static_cast<std::uint32_t>(std::max(0, x + 2));
  viewport_.y = static_cast<std::uint32_t>(std::max(0, y + 10));
  viewport_.width = 0x4D;
  viewport_.height = 0xA1;
  viewport_.min_z = 0.0f;
  viewport_.max_z = 1.0f;
  // (X + 2 - 1, Y + 10 - 1), size 78 x 162
  // quad: (x, y+h) uv(0,1), (x, y) uv(0,0), (x+w, y) uv(1,0), (x+w, y+h) uv(1,1).
  const float sx = static_cast<float>(x) + 2.0f - 1.0f, sy = static_cast<float>(y) + 10.0f - 1.0f;
  const float sw = 78.0f, sh = 162.0f;
  sprite_ = {SpriteVertex{sx, sy + sh, 0.0f, 1.0f, 0.0f, 1.0f}, SpriteVertex{sx, sy, 0.0f, 1.0f, 0.0f, 0.0f},
             SpriteVertex{sx + sw, sy, 0.0f, 1.0f, 1.0f, 0.0f}, SpriteVertex{sx + sw, sy + sh, 0.0f, 1.0f, 1.0f, 1.0f}};
}

void CorkWindow::update(const Input& in) {
  if (!visible_) return;
  // (start): the water frame, the cork position at the water line.
  cork_ = in.cork;
  water_ = in.water;
  if (!cork_) return;
  const Vec3 cp = translation(cork_->world());
  cork_pos_ = {cp.x, kWaterY, cp.z};
  if (height_of_ != cork_) {  // of the cork model: half its height (A-G4B-09)
    height_of_ = cork_;
    render::Bounds b;
    half_height_ = cork_->bounds(b) && !b.empty() ? (b.max[1] - b.min[1]) * 0.5f : 0.0f;
  }
  colour_ = cork_window_colour(in.game_hour, in.aquarium, in.ambient);
  const render::Matrix r = rotation_part(in.cast_world);
  plane_ = cork_window_water_plane(in.cast_world, cp, colour_);  // (A-G4C-01)
  // The backdrop: turned by the cast world's rotation, moved to the cork model.
  const float local[4][3] = {{-kBackHalfW, 0.7f, kBackZ}, {-kBackHalfW, 0.1f, kBackZ},
                             {kBackHalfW, 0.7f, kBackZ}, {kBackHalfW, 0.1f, kBackZ}};
  const float uv[4][2] = {{0.0f, 0.0f}, {0.0f, 1.0f}, {kBackU, 0.0f}, {kBackU, 1.0f}};
  for (int i = 0; i < 4; ++i) {
    Vec3 p = transform_coord({local[i][0], local[i][1], local[i][2]}, r) + cp;
    p.y = cork_pos_.y + ((i % 2) == 0 ? kBackTop : kBackBottom);
    back_[static_cast<std::size_t>(i)] = {p.x, p.y, p.z, colour_, uv[i][0], uv[i][1]};
  }
  cam_ = cork_window_camera(in.cast_world, cp, half_height_);
}

void CorkWindow::draw(render::FfpDevice& dev) const {
  if (!visible_ || !cork_) return;
  const render::Viewport saved_vp = dev.get_viewport();  // GetViewport
  const render::Matrix saved_view = dev.get_transform(ts::VIEW);
  const render::Matrix saved_proj = dev.get_transform(ts::PROJECTION);
  dev.set_viewport(viewport_);                            // the clear rect == the viewport
  dev.clear(clear::TARGET | clear::ZBUFFER, 0x00000000u, 1.0f, 0);
  dev.set_transform(ts::VIEW, cam_.view);
  dev.set_transform(ts::PROJECTION, proj_);
  cork_->draw(dev);  // the cork model (4)
  // the backdrop.
  if (water_ && water_->valid()) {
    dev.set_transform(ts::WORLD, render::Matrix::identity());
    dev.set_render_state(rs::LIGHTING, 0);
    dev.set_render_state(rs::ALPHABLENDENABLE, 1);
    dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
    dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
    dev.set_texture_stage_state(0, tss::ALPHAOP, top::MODULATE);
    dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
    dev.set_texture_stage_state(0, tss::ALPHAARG2, ta::DIFFUSE);
    // The water pass leaves camera-space texture coordinates on stage 0 in our device; the
    // backdrop uses its own uv (A-G4B-09).
    dev.set_texture_stage_state(0, tss::TEXCOORDINDEX, 0);
    dev.set_texture_stage_state(0, tss::TEXTURETRANSFORMFLAGS, ttff::DISABLE);
    dev.set_fvf(kFvfBackdrop);
    dev.set_texture(0, water_);
    dev.draw_primitive_up(pt::TRIANGLESTRIP, 2, back_.data(), sizeof(Vertex));
    dev.set_render_state(rs::LIGHTING, 1);
    dev.set_render_state(rs::ALPHABLENDENABLE, 0);
    // on the window itself (3D branch): the water plane
    // with the same states as the backdrop; it ends with LIGHTING 1 and ALPHATESTENABLE 0
    // and leaves the blend on (A-G4C-01).
    dev.set_transform(ts::WORLD, render::Matrix::identity());
    dev.set_render_state(rs::LIGHTING, 0);
    dev.set_render_state(rs::ALPHABLENDENABLE, 1);
    dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
    dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
    dev.set_texture_stage_state(0, tss::ALPHAOP, top::MODULATE);
    dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
    dev.set_texture_stage_state(0, tss::ALPHAARG2, ta::DIFFUSE);
    dev.set_fvf(kFvfBackdrop);
    dev.set_texture(0, water_);
    dev.draw_primitive_up(pt::TRIANGLESTRIP, 2, plane_.data(), sizeof(Vertex));
    dev.set_render_state(rs::LIGHTING, 1);
    dev.set_render_state(rs::ALPHATESTENABLE, 0);
  }
  // The chemilight on the cork is not ported (A-G4A-06).
  // the sprite (pre-transformed branch), still in the small viewport.
  if (sprite_tex_.valid()) {
    dev.set_transform(ts::WORLD, render::Matrix::identity());
    dev.set_render_state(rs::LIGHTING, 0);
    dev.set_render_state(rs::ALPHABLENDENABLE, 1);
    dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
    dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
    dev.set_texture_stage_state(0, tss::ALPHAOP, top::MODULATE);
    dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::CURRENT);
    dev.set_texture_stage_state(0, tss::ALPHAARG2, ta::TEXTURE);
    dev.set_sampler_state(0, samp::ADDRESSU, taddr::CLAMP);
    dev.set_sampler_state(0, samp::ADDRESSV, taddr::CLAMP);
    dev.set_sampler_state(0, samp::ADDRESSW, taddr::CLAMP);
    dev.set_fvf(kFvfSprite);
    dev.set_texture(0, &sprite_tex_);
    dev.draw_primitive_up(pt::TRIANGLEFAN, 2, sprite_.data(), sizeof(SpriteVertex));
    dev.set_sampler_state(0, samp::ADDRESSU, taddr::WRAP);
    dev.set_sampler_state(0, samp::ADDRESSV, taddr::WRAP);
    dev.set_sampler_state(0, samp::ADDRESSW, taddr::WRAP);
    dev.set_render_state(rs::LIGHTING, 1);
    dev.set_render_state(rs::ALPHATESTENABLE, 0);
  }
  dev.set_viewport(saved_vp);
  dev.set_transform(ts::VIEW, saved_view);
  dev.set_transform(ts::PROJECTION, saved_proj);
}

}  // namespace fc::objects
