// State 1 procedure. Intro, then the automatic local login. Init, Update.
//
// ctor (0x518 bytes), (+4 Init, +8 Render
// Release Update).
// W2 ported the non-visual part of Update: three intro images fade in and out on a
// timer (time, image index, phase, alpha); after the third the proc
// connects the login socket and requests state 2.
// G2 adds the pictures: the ctor picks INTROPARAN.BMP (the default the command
// line parser sets), INTROBETO.BMP, INTROFISHINGON.BMP; each is loaded from IGD slot 2
// (Interface.IGD) when its turn comes and drawn by Render as
// a pre-transformed quad (XYZRHW|DIFFUSE|TEX1) with the alpha in the vertex colour. The camera
// and cursor objects of Init draw nothing here and are left out.
#pragma once

#include <array>
#include <memory>

#include "engine/render/texture.h"
#include "fl_main/procs/proc.h"

namespace fc::assets {
class Vfs;
}

namespace fc {

class FrontEnd;

class GameStartProc final : public Proc {
 public:
  GameStartProc() = default;
  explicit GameStartProc(FrontEnd* front) : front_(front) {}
  // With the pictures (G2): `vfs` and `device` may be null (then only the timer runs).
  GameStartProc(FrontEnd* front, const assets::Vfs* vfs, render::FfpDevice* device)
      : front_(front), vfs_(vfs), device_(device) {}
  const char* name() const override { return "GameStartProc"; }
  bool init() override;
  void update(float dt) override;
  void render(render::FfpDevice& device) override;
  void release() override;

  int image_index() const { return image_; }
  int phase() const { return phase_; }         // (0 fade in .. 4 next image)
  float alpha() const { return alpha_; }       // (0..255)
  bool connected() const { return connected_; }
  bool image_loaded() const { return texture_ != nullptr; }

  // The three file names (ctor).
  static constexpr std::array<const char*, 3> kImages = {"INTROPARAN.BMP", "INTROBETO.BMP", "INTROFISHINGON.BMP"};

 private:
  void load_image(int index);

  FrontEnd* front_ = nullptr;
  const assets::Vfs* vfs_ = nullptr;
  render::FfpDevice* device_ = nullptr;
  std::unique_ptr<render::Texture> texture_;
  float time_ = 0.0f;
  int image_ = 0;
  int phase_ = 0;
  float alpha_ = 0.0f;
  bool connected_ = false;
};

}  // namespace fc
