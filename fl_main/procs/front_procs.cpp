// The front procs GameStart and ServerChoice: W2's connection logic, G2's pictures and UI
// state. See the headers for the original addresses.
#include <format>

#include "engine/assets/image.h"
#include "engine/assets/vfs.h"
#include "engine/core/log.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "fl_main/front_end.h"
#include "fl_main/procs/game_start_proc.h"
#include "fl_main/procs/server_choice_proc.h"

namespace fc {

// GameStartProc::Init: the vertices (see render), the first
// picture (on IGD slot 2 = Interface.IGD).
bool GameStartProc::init() {
  if (device_ && vfs_) load_image(image_);
  return true;
}

// (texture manager) + (release): one picture at a time. A file that fails
// is logged like ("%s Load Failed.!") and the proc draws nothing for it.
void GameStartProc::load_image(int index) {
  texture_.reset();
  if (!device_ || !vfs_ || index < 0 || index >= static_cast<int>(kImages.size())) return;
  std::vector<std::uint8_t> bytes;
  std::string err;
  assets::Image img;
  auto tex = std::make_unique<render::Texture>();
  render::TextureDesc desc;
  if (!vfs_->read(assets::ArchiveId::Interface, kImages[static_cast<std::size_t>(index)], bytes, err) ||
      !assets::decode_image(bytes, img, err, kImages[static_cast<std::size_t>(index)])) {
    log::linef(R"(D:\LeDevelop\ProjectF\Game\fishingland\FL_MAIN\FLTextureMng.cpp(61): ERROR: {} Load Failed.!)",
               kImages[static_cast<std::size_t>(index)]);
    return;
  }
  desc.width = img.width;
  desc.height = img.height;
  if (!tex->create(device_->d3d(), desc, img.bgra.data(), img.width * 4, err)) {
    log::linef("{} Load Failed.! ({})", kImages[static_cast<std::size_t>(index)], err);
    return;
  }
  texture_ = std::move(tex);
}

// GameStartProc::Render (images 0..2): alpha blending on, SRCALPHA/INVSRCALPHA,
// stage 0 alpha = diffuse, FVF 0x144 (XYZRHW|DIFFUSE|TEX1), a 2-triangle strip. Images 0 and 1
// use the 512x256 quad at (256..768, 256..512), image 2 the 1024x256 quad at
// (0..1024, 256..512). The vertex colour is alpha << 24 | 0xFFFFFF (Update).
void GameStartProc::render(render::FfpDevice& dev) {
  using namespace render::d3d9;
  if (image_ >= 3 || !texture_) return;
  struct V {
    float x, y, z, rhw;
    std::uint32_t color;
    float u, v;
  };
  const std::uint32_t c = (static_cast<std::uint32_t>(static_cast<int>(alpha_)) << 24) | 0xFFFFFFu;  // ftol
  const float x0 = image_ == 2 ? 0.0f : 256.0f, x1 = image_ == 2 ? 1024.0f : 768.0f;
  const V quad[4] = {{x0, 512.0f, 0.0f, 1.0f, c, 0.0f, 1.0f},
                     {x0, 256.0f, 0.0f, 1.0f, c, 0.0f, 0.0f},
                     {x1, 512.0f, 0.0f, 1.0f, c, 1.0f, 1.0f},
                     {x1, 256.0f, 0.0f, 1.0f, c, 1.0f, 0.0f}};
  dev.set_render_state(rs::ALPHABLENDENABLE, 1);
  dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
  dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::DIFFUSE);
  dev.set_fvf(fvf::XYZRHW | fvf::DIFFUSE | 0x100 /* TEX1 */);
  dev.set_texture(0, texture_.get());
  dev.draw_primitive_up(pt::TRIANGLESTRIP, 2, quad, sizeof(V));
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
}

// GameStartProc::Release: camera, cursor, the current picture.
void GameStartProc::release() { texture_.reset(); }

// GameStartProc::Update. Each intro image: fade in (alpha += 1020/s, phase 0),
// hold (1), fade out (alpha -= 510/s, phase 2), black (3), next (4). The first image uses the
// thresholds 0.25 / 2.0 / 2.5 / 2.7 s, the others 0.25 / 1.0 / 1.5 / 1.7 s.
void GameStartProc::update(float dt) {
  const float t = dt + time_;
  time_ = t;
  if (image_ == 0) {
    phase_ = t < 0.25f ? 0 : t < 2.0f ? 1 : t < 2.5f ? 2 : t < 2.7f ? 3 : 4;
  } else {
    phase_ = t < 0.25f ? 0 : t < 1.0f ? 1 : t < 1.5f ? 2 : t < 1.7f ? 3 : 4;
  }
  switch (phase_) {
    case 0:
      alpha_ = dt * 1020.0f + alpha_;
      if (alpha_ > 255.0f) alpha_ = 255.0f;
      break;
    case 1:
      alpha_ = 255.0f;
      break;
    case 2:
      alpha_ = alpha_ - dt * 510.0f;
      if (alpha_ < 0.0f) alpha_ = 0.0f;
      break;
    case 3:
      alpha_ = 0.0f;
      break;
    case 4:
    default:
      // releases the current image; the next one is loaded.
      texture_.reset();
      time_ = 0.0f;
      alpha_ = 0.0f;
      ++image_;
      if (image_ <= 2) load_image(image_);
      if (image_ > 2 && !connected_) {
        if (front_ == nullptr) return;  // G1 skeleton (no session): stay on the intro
        if (front_->connect_login()) {
          connected_ = true;
          log::line("Connect To LogIn Server OK!");
          front_->request_state(2);
          front_->set_background_color(0);
          log::line("Set BackGround Color OK!");
        } else {
          log::line(
              "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_MAIN\\Procedure\\FLGameStartProc.cpp(230): ERROR: "
              "Connect To LogIn Server FAILED!");
        }
      }
      break;
  }
}

// ServerChoiceProc::Init: cursor (G3), UI state 2 (the Map
// Select manager), BGM (S1).
bool ServerChoiceProc::init() {
  if (front_) front_->request_ui_state(2);
  return true;
}

// ServerChoiceProc::Update (cursor and UI parts: U1/G2).
void ServerChoiceProc::update(float dt) {
  if (waiting_ != 0) {
    if (30.0f < wait_time_) {
      wait_time_ = 0.0f;
      if (front_) front_->ui_broadcast(0x2089000, 2, 0x3A, 0);
    }
    wait_time_ = dt + wait_time_;
  }
}

}  // namespace fc
