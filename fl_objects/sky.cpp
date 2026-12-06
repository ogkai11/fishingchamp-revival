#include "fl_objects/sky.h"

#include <format>

#include "engine/core/log.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "fl_objects/scene_texture.h"

namespace fc::objects {
namespace {

using namespace render::d3d9;
constexpr const char* kSkyCpp = "D:\\LeDevelop\\LibSource\\Le3D\\Terrain\\LeSkyBox.cpp";

struct SkyVertex {  // FVF 0x102
  float x, y, z, u, v;
};

// (values traced from the stack stores).
constexpr std::array<SkyVertex, 16> kQuads = {{
    {-10, 3, 10, 0, 0}, {10, 3, 10, 1, 0}, {-10, -2, 10, 0, 1}, {10, -2, 10, 1, 1},
    {10, 3, 10, 0, 0}, {10, 3, -10, 1, 0}, {10, -2, 10, 0, 1}, {10, -2, -10, 1, 1},
    {10, 3, -10, 0, 0}, {-10, 3, -10, 1, 0}, {10, -2, -10, 0, 1}, {-10, -2, -10, 1, 1},
    {-10, 3, -10, 0, 0}, {-10, 3, 10, 1, 0}, {-10, -2, -10, 0, 1}, {-10, -2, 10, 1, 1},
}};

}  // namespace

bool SkyBox::create(ID3D11Device* device, const assets::Vfs& vfs, std::string& error) {
  device_ = device;
  vfs_ = &vfs;
  // SKY_STAR_01_001.TGA (D3DXCreateTextureFromFileInMemory).
  std::string e;
  if (!load_archive_texture(device, vfs, assets::ArchiveId::Misc, "SKY_STAR_01_001.TGA",
                            TexLoad::FullChain, star_, e)) {
    fc::log::linef("{}({}): SKY_STAR_01_001.TGA {}", kSkyCpp, 0x97, e);
    warnings_.push_back("missing texture " + e);
  }
  // CONSTELLATION0n.TXT, n = 1..4, one per side.
  for (int side = 0; side < 4; ++side) {
    const std::string name = std::format("CONSTELLATION0{}.TXT", side + 1);
    std::vector<std::uint8_t> bytes;
    if (!vfs.read(assets::ArchiveId::Misc, name, bytes, e)) {
      fc::log::linef("{}({}): {}", kSkyCpp, 0x131, name);
      warnings_.push_back("missing file Misc.IGD/" + name);
      continue;
    }
    std::size_t pos = 0;
    for (int row = 0; row < 30; ++row) {  // 0x1E lines (CIGDFile::GetString)
      std::string line;
      while (pos < bytes.size() && bytes[pos] != '\n') line.push_back(static_cast<char>(bytes[pos++]));
      if (pos < bytes.size()) ++pos;
      for (int col = 0; col < 0x78 && col < static_cast<int>(line.size()); ++col) {
        const int d = line[col] - '0';
        if (d < 1 || d > 3) continue;  // '0' = no star (other characters do not occur)
        const float c = static_cast<float>(col) * 0.83f;
        float x = 0, z = 0;
        if (side == 0) x = c - 50.0f, z = 50.0f;
        else if (side == 1) x = 50.0f, z = 50.0f - c;
        else if (side == 2) x = 50.0f - c, z = -50.0f;
        else x = -50.0f, z = c - 50.0f;
        stars_[side][d - 1].push_back({x, 12.0f - static_cast<float>(row) * 0.3f, z});
      }
    }
  }
  // one XYZ point buffer per side and level.
  for (int s = 0; s < 4; ++s) {
    for (int l = 0; l < 3; ++l) {
      if (stars_[s][l].empty()) continue;
      auto vb = std::make_unique<render::VertexBuffer>();
      if (!vb->create(device, static_cast<std::uint32_t>(stars_[s][l].size() * sizeof(Vec3)),
                      stars_[s][l].data(), e)) {
        error = "star buffer: " + e;
        return false;
      }
      star_vb_[s][l] = std::move(vb);
    }
  }
  if (!quads_.create(device, sizeof(kQuads), kQuads.data(), e)) {
    error = "sky buffer: " + e;
    return false;
  }
  for (std::size_t i = 0; i < kQuads.size(); ++i) {
    fade_[i] = {kQuads[i].x, kQuads[i].y, kQuads[i].z, 0, kQuads[i].u, kQuads[i].v};
  }
  write_fade_alpha();
  return true;
}

void SkyBox::write_fade_alpha() {
  const std::uint32_t c = (static_cast<std::uint32_t>(ftol(fade_alpha_)) << 24) | 0xFFFFFFu;
  for (FadeVertex& v : fade_) v.color = c;
}

bool SkyBox::load_sky(bool next, std::string& error) {
  int idx = sky_index_;
  int slot = current_;
  if (next) {
    if (++idx > 4) idx = 1;
    slot = current_ == 0 ? 1 : 0;
  }
  const std::string name = std::format("SKY_0{}.BMP", idx);
  auto tex = std::make_unique<render::Texture>();
  std::string e;
  if (!load_archive_texture(device_, *vfs_, assets::ArchiveId::Misc, name, TexLoad::FullChain, *tex, e)) {
    fc::log::linef("{}({}): {}", kSkyCpp, 0x202, name);
    warnings_.push_back("missing texture " + e);
    error = e;
    return false;
  }
  sky_[slot] = std::move(tex);
  return true;
}

void SkyBox::choose_sky(int hour, std::string& error) {
  if (hour >= 5 && hour <= 6) sky_index_ = 1;
  else if (hour >= 7 && hour <= 19) sky_index_ = 2;
  else if (hour >= 20 && hour <= 21) sky_index_ = 3;
  else sky_index_ = 4;
  current_ = 0;
  fading_ = false;
  fade_alpha_ = 0;
  reset_pending_ = false;
  load_sky(false, error);
}

bool SkyBox::set_clock(int hour, int minute, std::string& error) {
  switch (hour) {
    case 0: case 1: case 2: case 3: case 0x17: star_mode_ = 1; break;
    case 4: case 0x16: star_mode_ = 2; break;
    case 5: case 0x15: star_mode_ = 3; break;
    default: star_mode_ = 0; break;
  }
  if (fading_) return true;
  if (hour == 4 || hour == 6 || hour == 0x13 || hour == 0x15) fading_ = true;
  if (fading_) {
    fade_alpha_ = 0;
    fade_timer_ = 0;
    switch (minute) {
      case 0: fade_alpha_ = 0; break;
      case 0xF: fade_alpha_ = 150.0f; break;
      case 0x1E:
      case 0x2D: hour = hour + 1; [[fallthrough]];
      default: fading_ = false; break;
    }
  }
  bool ok = true;
  if (reset_pending_) {
    choose_sky(hour, error);
    ok = sky_[current_] != nullptr;
  }
  if (fading_ && !sky_[current_ == 0 ? 1 : 0]) ok = load_sky(true, error) && ok;
  return ok;
}

void SkyBox::update(float dt) {
  twinkle_timer_ += dt;
  if (0.03f < twinkle_timer_) {
    twinkle_timer_ = 0;
    twinkle_size_ += twinkle_step_;
    if (15.0f <= twinkle_size_) twinkle_step_ = -0.1f;
    else if (twinkle_size_ <= 7.0f) twinkle_step_ = 0.1f;
  }
  if (!fading_) return;
  fade_timer_ += dt;
  if (!(1.0f < fade_timer_)) return;
  fade_alpha_ += 2.0f;
  if (255.0f <= fade_alpha_) {
    fading_ = false;
    if (++sky_index_ > 4) sky_index_ = 1;
    sky_[current_].reset();
    current_ = current_ == 0 ? 1 : 0;
  }
  write_fade_alpha();
  fade_timer_ = 0;
}

// (+ fade, stars)
void SkyBox::draw(render::FfpDevice& dev, const Vec3& eye) const {
  render::Matrix world;  // row 3 = eye
  set_translation(world, eye);
  dev.set_render_state(rs::ZENABLE, 0);
  dev.set_transform(ts::WORLD, world);
  dev.set_render_state(rs::LIGHTING, 0);
  // Every side is drawn: the original skips the sides its test finds outside the view,
  // which only removes invisible draws.
  for (int side = 0; side < 4; ++side) {
    dev.set_fvf(fvf::XYZ | fvf::TEX1);
    dev.set_stream_source(0, &quads_, 0, sizeof(SkyVertex));
    dev.set_texture(0, sky_[current_].get());
    dev.draw_primitive(pt::TRIANGLESTRIP, static_cast<std::uint32_t>(side * 4), 2);
    if (fading_) {
      dev.set_render_state(rs::ALPHABLENDENABLE, 1);
      dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
      dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
      dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
      dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::DIFFUSE);
      dev.set_fvf(fvf::XYZ | fvf::DIFFUSE | fvf::TEX1);
      dev.set_texture(0, sky_[current_ == 0 ? 1 : 0].get());
      dev.draw_primitive_up(pt::TRIANGLESTRIP, 2, &fade_[static_cast<std::size_t>(side) * 4], sizeof(FadeVertex));
      dev.set_render_state(rs::ALPHABLENDENABLE, 0);
    }
  }
  if (star_mode_ != 0) {
    dev.set_render_state(rs::LIGHTING, 0);
    dev.set_render_state(rs::ALPHABLENDENABLE, 1);
    dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
    dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
    dev.set_texture_stage_state(0, tss::ALPHAOP, top::MODULATE);
    dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::CURRENT);
    dev.set_texture_stage_state(0, tss::ALPHAARG2, ta::TEXTURE);
    dev.set_render_state(rs::POINTSPRITEENABLE, 1);
    dev.set_render_state(rs::POINTSCALEENABLE, 0);
    dev.set_render_state(rs::POINTSIZE_MIN, render::float_bits(6.1f));   // 0x40C33333
    dev.set_render_state(rs::POINTSIZE_MAX, render::float_bits(15.0f));  // 0x41700000
    dev.set_render_state(rs::ALPHATESTENABLE, 0);
    dev.set_fvf(fvf::XYZ);
    dev.set_texture(0, &star_);
    for (int side = 0; side < 4; ++side) {
      for (int level = 0; level < 3; ++level) {
        const std::size_t n = stars_[side][level].size();
        if (n == 0) continue;
        const float size = level == 0 ? 6.1f : level == 1 ? 7.0f : twinkle_size_;
        dev.set_render_state(rs::POINTSIZE, render::float_bits(size));
        if (star_mode_ <= level + 1) {
          dev.set_stream_source(0, star_vb_[side][level].get(), 0, sizeof(Vec3));
          dev.draw_primitive(pt::POINTLIST, 0, static_cast<std::uint32_t>(n));
        }
      }
    }
    dev.set_render_state(rs::LIGHTING, 1);
    dev.set_render_state(rs::ALPHABLENDENABLE, 0);
    dev.set_render_state(rs::POINTSPRITEENABLE, 0);
    dev.set_render_state(rs::POINTSCALEENABLE, 0);
    dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
    dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  }
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_render_state(rs::ZENABLE, 1);
  dev.set_texture(0, nullptr);
  dev.set_transform(ts::WORLD, render::Matrix::identity());
}

}  // namespace fc::objects
