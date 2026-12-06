// Snow (phase X1): FLSnow (FL_SFX\FLSnow.cpp, 0x404 bytes) at MainGame.
//
// (WeatherNotify): types 4..6 with on = 1 create the
//      FLSnow: Load(Effect.IGD, "SNOW.PTC"), Create (+4), SetCount
//      on != 1 deletes it. (Type 7 is the fog, R3's WorldScene::set_fog.)
// (MainGame update): position = (avatar x, 5.0, avatar z) (0x40A00000), then
//      Update(dt) (no elapsed counting; under y -0.2 a flake respawns).
// (MainGame render, after the tension HUD and the screen effects)
//      states (WORLD = I, additive point sprites, texture
//      SnowParticle01.bmp), fill + draw, restore.
#pragma once

#include <vector>

#include "engine/core/msvc_rand.h"
#include "engine/render/texture.h"
#include "fl_sfx/core/particle_system.h"
#include "fl_sfx/particle_draw.h"

struct ID3D11Device;

namespace fc::assets {
class Vfs;
}

namespace fc::sfx {

class Snow {
 public:
  static constexpr float kHeight = 5.0f;

  // (types 4..6, on): false when SNOW.PTC or its texture is missing (logged).
  bool start(ID3D11Device* device, const assets::Vfs& vfs);
  void stop() { on_ = false; }  // (types 4..6, off): delete
  bool on() const { return on_; }

  void update(float dt, float avatar_x, float avatar_z);
  void draw(render::FfpDevice& dev);

  int live() const { return on_ ? ps_.count() : 0; }

 private:
  bool on_ = false;
  bool loaded_ = false;
  ParticleSystem ps_{EmitterKind::kSnow};
  render::Texture tex_;
  bool tex_ok_ = false;
  MsvcRand rnd_;
  std::vector<PointVertex> scratch_;
};

}  // namespace fc::sfx
