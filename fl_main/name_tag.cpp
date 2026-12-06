#include "fl_main/name_tag.h"

#include <windows.h>

#include <format>

#include "engine/assets/vfs.h"
#include "engine/core/log.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "fl_2dui/text_renderer.h"
#include "fl_2dui/ui_renderer.h"
#include "fl_objects/base_avatar.h"
#include "fl_objects/camera.h"
#include "fl_objects/scene_texture.h"

namespace fc::fl_main {
namespace {

constexpr int kScreenW = 1024, kScreenH = 768;      // the viewport the tags are placed in
constexpr std::uint32_t kTextColor = 0xFFFF6969;
constexpr std::uint32_t kShadowColor = 0xFF5B0000;
constexpr float kHalfWidth = 0.51f;
constexpr float kTextUp = 30.0f;
constexpr float kAnchorUp = 0.5f;
constexpr float kSnap = 2.0f;

// "굴림체" as the exe stores it, read through the ANSI code page like CreateFontA.
std::wstring gulimche_face_ansi() {
  static const char kFace[] = "\xB1\xBC\xB8\xB2\xC3\xBC";
  wchar_t buf[32] = {};
  const int n = MultiByteToWideChar(CP_ACP, 0, kFace, -1, buf, 32);
  return n > 0 ? std::wstring(buf) : std::wstring(L"Arial");
}

std::int32_t ftol(float v) { return static_cast<std::int32_t>(v); }

}  // namespace

NameTags::NameTags() = default;
NameTags::~NameTags() = default;

bool NameTags::create(render::FfpDevice& dev, const assets::Vfs& vfs, std::string& error) {
  vfs_ = &vfs;
  device_ = dev.d3d();
  ui_ = std::make_unique<ui::UiRenderer>(dev);
  fonts_ = std::make_unique<ui::FontCache>(dev.d3d());
  ui::FontDesc d;
  d.face = gulimche_face_ansi();
  d.height = 12;
  d.width = 0;
  d.weight = 0;
  d.charset = 1;  // DEFAULT_CHARSET
  font_ = fonts_->get(d);
  if (!font_) {
    error = "name tag font";
    return false;
  }
  return true;
}

objects::Vec3 NameTags::anchor(const objects::BaseAvatar* body, const objects::Vec3& pos) {
  float h = 0.0f;
  if (body && body->body()) {
    const int id = body->dummy(objects::BaseAvatar::kDumHair);
    for (const auto& n : body->body()->model().nodes) {
      if (static_cast<int>(n.id) == id) {
        h = n.bind.m[3][1];  // node translation y
        break;
      }
    }
  }
  return {pos.x, pos.y + h + kAnchorUp, pos.z};
}

std::pair<float, float> NameTags::local_fixed(int kind, int zoom_step) {
  // x = 512.0 (0x44000000); y = 350 - zoom (0x15E) or zoom + 410 (0x19A) for kind 2.
  return {512.0f, static_cast<float>(kind == 2 ? zoom_step + 0x19A : 0x15E - zoom_step)};
}

const render::Texture* NameTags::emblem(const char* fmt, int n) {
  const std::string name = std::vformat(fmt, std::make_format_args(n));
  auto it = emblems_.find(name);
  if (it != emblems_.end()) return it->second.get();
  auto tex = std::make_unique<render::Texture>();
  std::string err;
  if (!objects::load_archive_texture(device_, *vfs_, assets::ArchiveId::Misc, name, objects::TexLoad::OneLevel, *tex, err)) {
    log::linef("Name tag emblem {} missing: {}", name, err);  // error lines
    tex.reset();
  }
  return emblems_.emplace(name, std::move(tex)).first->second.get();
}

void NameTags::draw(render::FfpDevice& dev, const objects::FLCamera& cam, const std::vector<NameTagEntry>& tags) {
  drawn_.clear();
  if (!ui_ || !font_) return;
  const render::Matrix vp = cam.view() * cam.projection();
  ui_->begin();
  const ui::Rect clip{0, 0, kScreenW, kScreenH};
  struct Quad {
    const render::Texture* tex;
    float x0, y0, x1, y1;
  };
  std::vector<Quad> emblems;
  for (const NameTagEntry& t : tags) {
    float x = 0, y = 0;
    if (t.fixed) {
      x = t.fixed_x;
      y = t.fixed_y;
    } else {
      const objects::Vec3& p = t.anchor;
      const float cx = p.x * vp.m[0][0] + p.y * vp.m[1][0] + p.z * vp.m[2][0] + vp.m[3][0];
      const float cy = p.x * vp.m[0][1] + p.y * vp.m[1][1] + p.z * vp.m[2][1] + vp.m[3][1];
      const float cw = p.x * vp.m[0][3] + p.y * vp.m[1][3] + p.z * vp.m[2][3] + vp.m[3][3];
      if (cw <= 0.0f) continue;  // behind the camera: not in view
      x = (cx / cw + 1.0f) * static_cast<float>(kScreenW) * 0.5f;
      y = (1.0f - cy / cw) * static_cast<float>(kScreenH) * 0.5f;
      // snap to the previous tag's position when within 2 px.
      if (x != last_x_ && std::abs(x - last_x_) <= kSnap) x = last_x_;
      if (y != last_y_ && std::abs(y - last_y_) <= kSnap) y = last_y_;
      last_x_ = x;
      last_y_ = y;
    }
    const std::wstring name = ui::cp949_to_wide(t.name_cp949);
    const float hw = static_cast<float>(font_->width(name)) * kHalfWidth;
    DrawnTag d;
    d.name_cp949 = t.name_cp949;
    d.top = ftol(y - kTextUp);
    d.left = ftol(x - hw);
    d.right = ftol(hw + x);
    d.bottom = ftol(y);
    if (d.right < -64 || d.left > kScreenW + 64 || d.bottom < -32 || d.top > kScreenH + 32) continue;
    // the shadow, then the name.
    font_->draw(*ui_, d.left + 1, d.top + 1, name, kShadowColor, clip);
    font_->draw(*ui_, d.left, d.top, name, kTextColor, clip);
    // the grade and level emblem quads (drawn after the text pass).
    const bool small_icon = t.grade - 1 < 7;
    const float left = static_cast<float>(d.left), top = static_cast<float>(d.top), right = static_cast<float>(d.right);
    emblems.push_back({emblem("EM_GRADE_{:03d}.TGA", t.grade), left - 29.0f, small_icon ? top - 1.0f : top - 8.0f,
                       left - 3.0f, small_icon ? top + 12.0f : top + 18.0f});
    emblems.push_back({emblem("EM_LEVEL_{:03d}.TGA", t.level), right + 3.0f, top - 1.0f, right + 29.0f, top + 12.0f});
    drawn_.push_back(std::move(d));
  }
  ui_->end();
  // ALPHABLEND on, ALPHATEST on (GREATER 9), SRCALPHA / INVSRCALPHA, no stage-1
  // texture, FVF 0x104 (XYZRHW | TEX1), a 2-triangle strip of 0x18-byte vertices. The sampler
  // is not set there: LINEAR (the scene's) matches RE\oracle\oracle_bots.png best (level
  // emblem RMSE 10.5 vs 23 point-sampled / 31 as a blended sprite, A-L6C-07).
  using namespace render::d3d9;
  struct V {
    float x, y, z, rhw, u, v;
  };
  dev.set_render_state(rs::ALPHABLENDENABLE, 1);
  dev.set_render_state(rs::ALPHATESTENABLE, 1);
  dev.set_render_state(rs::ALPHAFUNC, cmp::GREATER);
  dev.set_render_state(rs::ALPHAREF, 9);
  dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
  dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
  dev.set_render_state(rs::LIGHTING, 0);
  dev.set_render_state(rs::FOGENABLE, 0);
  dev.set_render_state(rs::ZENABLE, 0);
  dev.set_texture_stage_state(0, tss::COLOROP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::COLORARG1, ta::TEXTURE);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  dev.set_sampler_state(0, samp::MAGFILTER, texf::LINEAR);
  dev.set_sampler_state(0, samp::MINFILTER, texf::LINEAR);
  dev.set_sampler_state(0, samp::MIPFILTER, texf::NONE);
  dev.set_texture(1, nullptr);
  dev.set_fvf(fvf::XYZRHW | fvf::TEX1);
  for (const Quad& q : emblems) {
    if (!q.tex || !q.tex->valid()) continue;
    const V v[4] = {{q.x0, q.y0, 0, 1, 0, 0}, {q.x1, q.y0, 0, 1, 1, 0}, {q.x0, q.y1, 0, 1, 0, 1}, {q.x1, q.y1, 0, 1, 1, 1}};
    dev.set_texture(0, q.tex);
    dev.draw_primitive_up(pt::TRIANGLESTRIP, 2, v, sizeof(V));
  }
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  dev.set_render_state(rs::ALPHATESTENABLE, 0);
  dev.set_render_state(rs::ZENABLE, 1);
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_texture_stage_state(0, tss::COLOROP, top::MODULATE);
  dev.set_texture_stage_state(0, tss::COLORARG2, ta::DIFFUSE);
  dev.set_sampler_state(0, samp::MAGFILTER, texf::LINEAR);
  dev.set_sampler_state(0, samp::MINFILTER, texf::LINEAR);
  dev.set_sampler_state(0, samp::MIPFILTER, texf::LINEAR);
}

}  // namespace fc::fl_main
