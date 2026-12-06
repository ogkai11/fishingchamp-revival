#include "fl_2dui/fight/tension_view.h"

#include <cmath>
#include <format>

#include "engine/assets/image.h"
#include "engine/assets/vfs.h"
#include "engine/render/ffp_device.h"

namespace fc::ui::fight {
namespace {

// D3D9 numbers used by the original's draw code.
constexpr std::uint32_t kRsCullMode = 0x16, kRsLighting = 0x89, kRsAlphaBlend = 0x1B, kRsSrcBlend = 0x13,
                        kRsDestBlend = 0x14, kRsAlphaTest = 0x0F, kRsTextureFactor = 0x3C;
constexpr std::uint32_t kTssAlphaOp = 4, kTssAlphaArg1 = 5, kTssAlphaArg2 = 6;
constexpr std::uint32_t kSampAddressU = 1, kSampAddressV = 2, kSampAddressW = 3;
constexpr std::uint32_t kBlendSrcAlpha = 5, kBlendInvSrcAlpha = 6, kTopModulate = 4, kTaCurrent = 1,
                        kTaTexture = 2, kTaTFactor = 3, kAddrWrap = 1, kAddrClamp = 3;
constexpr std::uint32_t kFvfXyzrhwTex1 = 0x104, kTriangleFan = 6, kWorld = 0x100;

// Status wobble positions and face wobble positions (both 30 frames).
constexpr float kStatusWobble[30][2] = {
    {513, 256}, {512, 253}, {511, 259}, {512, 255}, {512, 256}, {513, 256}, {511, 257}, {513, 255},
    {511, 255}, {512, 256}, {510, 256}, {513, 258}, {511, 257}, {512, 255}, {512, 256}, {512, 255},
    {513, 254}, {509, 258}, {513, 257}, {512, 256}, {511, 255}, {511, 254}, {513, 253}, {510, 257},
    {512, 256}, {511, 257}, {511, 254}, {513, 258}, {513, 256}, {512, 256}};
constexpr float kFaceWobble[30][2] = {
    {421, 292}, {420, 289}, {419, 295}, {420, 291}, {420, 292}, {421, 292}, {419, 293}, {421, 291},
    {419, 291}, {420, 292}, {418, 292}, {421, 294}, {419, 293}, {420, 291}, {420, 292}, {420, 291},
    {421, 290}, {417, 294}, {421, 293}, {420, 292}, {419, 291}, {419, 290}, {421, 289}, {418, 293},
    {420, 292}, {419, 293}, {419, 290}, {421, 294}, {421, 292}, {420, 292}};

// Bar geometry: base quad x 276 (0x438A0000), y 114 (0x42E40000), w 473 (0x43EC8000), h 2.
constexpr float kBarX = 276.0f, kBarY = 114.0f, kBarW = 473.0f, kBarH = 2.0f, kBarRight = 749.0f;
constexpr float kHudFrame = 0.033f;

bool load(ID3D11Device* device, const assets::Vfs& vfs, const std::string& name, render::Texture& out,
          std::vector<std::string>& warnings) {
  std::vector<std::uint8_t> bytes;
  std::string err;
  if (!vfs.read(assets::ArchiveId::Interface, name, bytes, err)) {
    warnings.push_back(name + " Load File FAILED! (" + err + ")");  // "%s Load File FAILED!"
    return false;
  }
  assets::Image img;
  if (!assets::decode_image(bytes, img, err, name)) {
    warnings.push_back("CTexture Load Fail! - " + name + " (" + err + ")");
    return false;
  }
  if (!device) return true;  // logic-only runs: geometry without textures
  render::TextureDesc d;
  d.width = img.width;
  d.height = img.height;
  if (!out.create(device, d, img.bgra.data(), img.width * 4, err)) {
    warnings.push_back("CTexture Load Fail! - " + name + " (" + err + ")");
    return false;
  }
  return true;
}

// the screen quarter of a point (1 right-top, 2 left-top, 3 left-bottom, 4 right-bottom).
int quarter(float x, float y) {
  if (512.0f < x) return 384.0f < y ? 4 : 1;
  return y <= 384.0f ? 2 : 3;
}

}  // namespace

bool TensionView::create(ID3D11Device* device, const assets::Vfs& vfs, std::vector<std::string>& warnings) {
  bool ok = load(device, vfs, "TB_BASE_000.TGA", base_, warnings);
  ok = load(device, vfs, "TB_CONTROL_LINE.TGA", line_, warnings) && ok;
  ok = load(device, vfs, "TB_ROUND_000.TGA", round_tex_, warnings) && ok;
  // load "%03d" files until the first failure or the cap.
  for (arr_count_ = 0; arr_count_ < 2; ++arr_count_) {
    if (!load(device, vfs, std::format("TB_ARR_{:03}.TGA", arr_count_), arr_[static_cast<std::size_t>(arr_count_)], warnings)) break;
  }
  for (fish_count_ = 0; fish_count_ < 16; ++fish_count_) {  // 0..7, 8..15 (FIX6)
    if (!load(device, vfs, std::format("TB_FISH_{:03}.TGA", fish_count_), fish_[static_cast<std::size_t>(fish_count_)], warnings)) break;
  }
  for (combo_count_ = 0; combo_count_ < 5; ++combo_count_) {
    if (!load(device, vfs, std::format("TB_COMBO_{:03}.TGA", combo_count_), combo_tex_[static_cast<std::size_t>(combo_count_)], warnings)) break;
  }
  // the four line quads, built once.
  for (int i = 0; i < 4; ++i) {
    Quad& q = bar_lines_[static_cast<std::size_t>(i)];
    const Quad uvq = build(kBarX, kBarY, kBarW, kBarH);  // uv of the base quad
    for (int v = 0; v < 4; ++v) {
      float y;
      if ((i & 1) == 0) y = (v % 3 == 0 ? 114.0f : 112.0f) - static_cast<float>(i / 2 + i / 2);
      else y = static_cast<float>(i / 3 + i / 3) + (v % 3 == 0 ? 118.0f : 116.0f);
      Vertex& vx = q[static_cast<std::size_t>(v)];
      vx.x = v / 2 == 0 ? kBarX : kBarRight;
      vx.y = y;
      vx.z = 0.0f;
      vx.rhw = 1.0f;
      vx.u = uvq[static_cast<std::size_t>(v)].u;
      vx.v = uvq[static_cast<std::size_t>(v)].v;
    }
    bar_alpha_[static_cast<std::size_t>(i)] = i / 2 != 0 ? 50 : 100;
  }
  bar_base_ = build(kBarX, kBarY, kBarW, kBarH);
  round_ = build(384.0f, 256.0f, 128.0f, 128.0f);  // x 384, y 256, 128 x 128
  created_ = true;
  return ok;
}

TensionView::TensionView() {
  bar_base_ = build(kBarX, kBarY, kBarW, kBarH);
  round_ = build(384.0f, 256.0f, 128.0f, 128.0f);
}

// (pre-transformed branch).
TensionView::Quad TensionView::build(float x, float y, float w, float h) {
  Quad q;
  q[0] = {x, y + h, 0.0f, 1.0f, 0.0f, 1.0f};
  q[1] = {x, y, 0.0f, 1.0f, 0.0f, 0.0f};
  q[2] = {x + w, y, 0.0f, 1.0f, 1.0f, 0.0f};
  q[3] = {x + w, y + h, 0.0f, 1.0f, 1.0f, 1.0f};
  return q;
}

// (every part's Generate, in order: status, bar, arrow, face, round, combo).
void TensionView::generate(const TensionSnapshot& s) {
  snap_ = s;
  if (!s.running || !s.enabled) return;
  // Status leaves x = 512, y = 384 - h/2; the wobble table only on
  // the frame its 0.033 s timer fired (the timer then reads 0) and not while pulsing.
  if (s.status_enabled) {
    float x = 512.0f, y = 384.0f - s.status_h * 0.5f;
    if (s.status_pulse == 0 && s.status_wobble_t == 0.0f) {
      x = kStatusWobble[s.status_wobble_frame % 30][0];
      y = kStatusWobble[s.status_wobble_frame % 30][1];
    }
    status_ = build(x, y, s.status_w, s.status_h);
    for (int i = 0; i < 4; ++i) {  // x - w, the uvs mirrored
      status_mirror_[static_cast<std::size_t>(i)] = status_[static_cast<std::size_t>(i)];
      status_mirror_[static_cast<std::size_t>(i)].x -= s.status_w;
    }
    status_mirror_[0].u = status_[3].u, status_mirror_[0].v = status_[3].v;
    status_mirror_[1].u = status_[2].u, status_mirror_[1].v = status_[2].v;
    status_mirror_[2].u = status_[1].u, status_mirror_[2].v = status_[1].v;
    status_mirror_[3].u = status_[0].u, status_mirror_[3].v = status_[0].v;
  }
  if (s.bar_enabled) bar_base_ = build(kBarX, kBarY, kBarW, kBarH);
  if (s.arrow_active) arrow_ = build(s.arrow_x, s.arrow_y, 45.0f, 45.0f);
  if (s.face_enabled) {  // on the face; position as leaves it
    float x = 512.0f - s.face_w * 0.5f, y = 384.0f - s.face_h * 0.5f;
    if (s.face_zoom == 0 && s.face_wobble_t == 0.0f) {
      x = kFaceWobble[s.face_wobble_frame % 30][0];
      y = kFaceWobble[s.face_wobble_frame % 30][1];
    }
    face_ = build(x, y, s.face_w, s.face_h);
  }
  // Round: no rebuild (the quad changes only in Animate / FightingReset).
  if (s.combo_enabled) {
    const float q = s.arrow_progress + 0.1f;
    combo_size_ = 128.0f - q * 83.0f;
    target_x_ = static_cast<int>(s.user_gee * 1.5f + 100.0f);  // ftol(obj * 1.5 + 100)
    const float off = (1.0f - q) * 42.0f;
    combo_x_ = s.arrow_x - off;
    combo_y_ = s.arrow_y - off;
    if (combo_hit_) {
      Spark sp;
      sp.q = arrow_;  // the arrow's quad (system)
      sp.pos_x = combo_x_;
      sp.pos_y = combo_y_;
      sp.gee = combo_gee_;
      const float x = combo_x_, y = combo_y_;
      const float tx = static_cast<float>(target_x_), ty = static_cast<float>(target_y_);
      sp.p[0] = {x, y};
      const int qtr = quarter(x, y);
      switch (qtr) {
        case 1:
          sp.p[1] = {x, (ty - y) * 0.5f + y};
          sp.p[2] = {(tx - x) * 0.3f + x, (ty - y) * 0.7f + y};
          break;
        case 2:
          sp.p[1] = {(tx - x) * 0.3f + x, y - (ty - y) * 0.3f};
          sp.p[2] = {(tx - x) * 0.7f + x, (ty - y) * 0.2f + y};
          break;
        case 3:
          sp.p[1] = {x, y - (ty - y) * 0.6f};
          sp.p[2] = {(tx - x) * 0.8f + x, y};
          break;
        default:
          sp.p[1] = {x - (tx - x) * 0.3f, y - (ty - y) * 0.6f};
          sp.p[2] = {x - (tx - x) * 0.7f, (ty - y) * 0.7f + y};
          break;
      }
      sp.p[3] = {tx, ty};
      sparks_.push_back(sp);
      combo_hit_ = false;
      pending_.combo_text = true;
      pending_.combo_quarter = qtr;
      pending_.combo_text_x = x;
      pending_.combo_text_y = y - 25.0f;
    }
    combo_ring_ = build(combo_x_, combo_y_, combo_size_, combo_size_);
  }
}

void TensionView::combo(int count) {
  combo_hit_ = true;
  combo_count_hits_ = count;
  if (count < 6) combo_gee_ = 2.0f;
  else if (count < 11) combo_gee_ = 3.0f;
  else if (count < 16) combo_gee_ = 4.0f;
  else combo_gee_ = 5.0f;
}

void TensionView::reset_round() {  // x 384, y 256, the quad rebuilt unturned
  round_ = build(384.0f, 256.0f, 128.0f, 128.0f);
}

TensionViewEvents TensionView::animate(float dt, double knob_step) {
  TensionViewEvents out = pending_;
  pending_ = {};
  if (!snap_.running || !snap_.enabled) return out;
  bar_flags_ = true;
  // Round: turn the three local corners in place, then the quad about
  // = vertex 3 = the centre (512, 384).
  if (knob_step != 0.0) {
    const float a = static_cast<float>(knob_step);
    const float c = std::cos(a), sn = std::sin(a);  // rows (c, s), (-s, c)
    const float cx = round_[3].x, cy = round_[3].y;
    for (int i = 0; i < 3; ++i) {
      auto& p = round_local_[static_cast<std::size_t>(i)];
      const float x = p[0] * c + p[1] * -sn;  // row vector times the matrix
      const float y = p[0] * sn + p[1] * c;
      p = {x, y};
      round_[static_cast<std::size_t>(i)].x = x + cx;
      round_[static_cast<std::size_t>(i)].y = y + cy;
    }
  }
  // Combo: bursts first, then the sparks.
  for (auto it = bursts_.begin(); it != bursts_.end();) {
    it->t += dt;
    if (kHudFrame <= it->t) {
      it->t = 0;
      it->frame += 1;
      if (4 < it->frame) {
        it = bursts_.erase(it);
        continue;
      }
    }
    ++it;
  }
  for (auto it = sparks_.begin(); it != sparks_.end();) {
    it->t += dt;
    if (1.0f <= it->t) {
      out.gee_arrivals.push_back(it->gee);
      it = sparks_.erase(it);
      continue;
    }
    if (0.9f <= it->t && it->burst) {
      it->burst = false;
      Burst b;
      b.q = it->q;
      const float x = static_cast<float>(target_x_), y = 100.0f;  // 0x42C80000
      b.q[0].x = x, b.q[0].y = y + 64.0f;
      b.q[1].x = x, b.q[1].y = y;
      b.q[2].x = x + 64.0f, b.q[2].y = y;
      b.q[3].x = x + 64.0f, b.q[3].y = y + 64.0f;
      bursts_.push_back(b);
    }
    // cubic Bezier (Bernstein form) of the four control points.
    const float t = it->t, u = 1.0f - t;
    const float w[4] = {u * u * u, 3.0f * t * u * u, 3.0f * t * t * u, t * t * t};
    float px = 0, py = 0;
    for (int i = 0; i < 4; ++i) {
      px += w[i] * it->p[static_cast<std::size_t>(i)][0];
      py += w[i] * it->p[static_cast<std::size_t>(i)][1];
    }
    it->pos_x = px;
    it->pos_y = py;
    it->q[0].x = px, it->q[0].y = py + 45.0f;
    it->q[1].x = px, it->q[1].y = py;
    it->q[2].x = px + 45.0f, it->q[2].y = py;
    it->q[3].x = px + 45.0f, it->q[3].y = py + 45.0f;
    ++it;
  }
  return out;
}

// the pre-transformed branch (drawn flag checked by the caller).
void TensionView::draw_base(render::FfpDevice& dev, const Quad& q, const render::Texture* tex) const {
  if (tex == nullptr || !tex->valid()) return;
  dev.set_transform(kWorld, render::Matrix::identity());
  dev.set_render_state(kRsLighting, 0);
  dev.set_render_state(kRsAlphaBlend, 1);
  dev.set_render_state(kRsSrcBlend, kBlendSrcAlpha);
  dev.set_render_state(kRsDestBlend, kBlendInvSrcAlpha);
  dev.set_texture_stage_state(0, kTssAlphaOp, kTopModulate);
  dev.set_texture_stage_state(0, kTssAlphaArg1, kTaCurrent);
  dev.set_texture_stage_state(0, kTssAlphaArg2, kTaTexture);
  dev.set_sampler_state(0, kSampAddressU, kAddrClamp);
  dev.set_sampler_state(0, kSampAddressV, kAddrClamp);
  dev.set_sampler_state(0, kSampAddressW, kAddrClamp);
  dev.set_fvf(kFvfXyzrhwTex1);
  dev.set_texture(0, tex);
  dev.draw_primitive_up(kTriangleFan, 2, q.data(), sizeof(Vertex));
  dev.set_sampler_state(0, kSampAddressU, kAddrWrap);
  dev.set_sampler_state(0, kSampAddressV, kAddrWrap);
  dev.set_sampler_state(0, kSampAddressW, kAddrWrap);
  dev.set_render_state(kRsLighting, 1);
  dev.set_render_state(kRsAlphaTest, 0);
}

void TensionView::draw(render::FfpDevice& dev) const {
  if (!created_ || !snap_.visible) return;
  // A list of quads drawn with the status / combo state block (CULLMODE none).
  auto draw_extra = [&](const Quad& q, const render::Texture* tex) {
    if (tex == nullptr || !tex->valid()) return;
    dev.set_transform(kWorld, render::Matrix::identity());
    dev.set_render_state(kRsCullMode, 1);
    dev.set_render_state(kRsLighting, 0);
    dev.set_render_state(kRsAlphaBlend, 1);
    dev.set_render_state(kRsSrcBlend, kBlendSrcAlpha);
    dev.set_render_state(kRsDestBlend, kBlendInvSrcAlpha);
    dev.set_texture_stage_state(0, kTssAlphaOp, kTopModulate);
    dev.set_texture_stage_state(0, kTssAlphaArg1, kTaCurrent);
    dev.set_texture_stage_state(0, kTssAlphaArg2, kTaTexture);
    dev.set_sampler_state(0, kSampAddressU, kAddrClamp);
    dev.set_sampler_state(0, kSampAddressV, kAddrClamp);
    dev.set_sampler_state(0, kSampAddressW, kAddrClamp);
    dev.set_fvf(kFvfXyzrhwTex1);
    dev.set_texture(0, tex);
    dev.draw_primitive_up(kTriangleFan, 2, q.data(), sizeof(Vertex));
    dev.set_sampler_state(0, kSampAddressU, kAddrWrap);
    dev.set_sampler_state(0, kSampAddressV, kAddrWrap);
    dev.set_sampler_state(0, kSampAddressW, kAddrWrap);
    dev.set_render_state(kRsCullMode, 3);
    dev.set_render_state(kRsLighting, 1);
    dev.set_render_state(kRsAlphaBlend, 0);
  };
  // Status.
  if (snap_.status_visible) {
    draw_base(dev, status_, &base_);
    draw_extra(status_mirror_, &base_);
  }
  // Bar: the four TFACTOR lines (after the first Animate), then the base line.
  if (snap_.bar_visible) {
    if (bar_flags_ && line_.valid()) {
      for (std::size_t i = 0; i < bar_lines_.size(); ++i) {
        dev.set_transform(kWorld, render::Matrix::identity());
        dev.set_render_state(kRsLighting, 0);
        dev.set_render_state(kRsAlphaBlend, 1);
        dev.set_render_state(kRsSrcBlend, kBlendSrcAlpha);
        dev.set_render_state(kRsDestBlend, kBlendInvSrcAlpha);
        dev.set_sampler_state(0, kSampAddressU, kAddrClamp);
        dev.set_sampler_state(0, kSampAddressV, kAddrClamp);
        dev.set_sampler_state(0, kSampAddressW, kAddrClamp);
        dev.set_fvf(kFvfXyzrhwTex1);
        dev.set_texture(0, &line_);
        dev.set_texture_stage_state(0, kTssAlphaOp, kTopModulate);
        dev.set_texture_stage_state(0, kTssAlphaArg1, kTaTFactor);
        dev.set_texture_stage_state(0, kTssAlphaArg2, kTaTexture);
        dev.set_render_state(kRsTextureFactor, static_cast<std::uint32_t>(bar_alpha_[i]) << 24 | 0xFFFFFFu);
        dev.draw_primitive_up(kTriangleFan, 2, bar_lines_[i].data(), sizeof(Vertex));
        dev.set_sampler_state(0, kSampAddressU, kAddrWrap);
        dev.set_sampler_state(0, kSampAddressV, kAddrWrap);
        dev.set_sampler_state(0, kSampAddressW, kAddrWrap);
        dev.set_render_state(kRsLighting, 1);
        dev.set_render_state(kRsAlphaBlend, 0);
      }
    }
    draw_base(dev, bar_base_, &line_);
  }
  if (snap_.round_visible) draw_base(dev, round_, &round_tex_);
  if (snap_.arrow_visible) {
    const int i = snap_.arrow_side != 0 ? 1 : 0;
    draw_base(dev, arrow_, i < arr_count_ ? &arr_[static_cast<std::size_t>(i)] : nullptr);
  }
  if (snap_.face_visible && snap_.face_sprite >= 0 && snap_.face_sprite < fish_count_) {
    draw_base(dev, face_, &fish_[static_cast<std::size_t>(snap_.face_sprite)]);
  }
  if (snap_.combo_visible) {  // the ring (set by its Generate), sparks, bursts
    if (snap_.combo_enabled && combo_count_ > 0) draw_base(dev, combo_ring_, &combo_tex_[0]);
    if (combo_count_ > 1) {
      for (const Spark& s : sparks_) draw_extra(s.q, &combo_tex_[1]);
    }
    for (const Burst& b : bursts_) {
      if (b.frame >= 0 && b.frame < combo_count_) draw_extra(b.q, &combo_tex_[static_cast<std::size_t>(b.frame)]);
    }
  }
  dev.set_render_state(kRsAlphaBlend, 0);  // the base draw leaves blending on; the next pass sets its own
}

}  // namespace fc::ui::fight
