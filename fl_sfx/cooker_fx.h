// The cooker smoke (phase X1): FL_SFX's cooker particle object (FLCookerPtc, MainGame
// three LeParticleSys of 0x408 bytes), drawn at the cooker next to the avatar.
//
// init: for i = 0..2: copies COOKER%03d (FLParticleData) into
//      system i, Create, position (0, y, 0) with y = 0.1, 0.1, 0.73
//      (0x3DCCCCCD, 0x3F3AE148): the cooker's own space.
// update (MainGame update, every frame while the map has cookers):
//      Update(dt) of all three.
// draw (MainGame render, WORLD = the cooker's matrix, only for the first
//      visible cooker within 15 units of the avatar): states
//      systems 0 and 1 only (the loop stops at 2), texture, POINTSIZE = system
#pragma once

#include <array>
#include <vector>

#include "engine/core/msvc_rand.h"
#include "engine/render/ffp_state.h"
#include "fl_sfx/core/particle_system.h"
#include "fl_sfx/particle_draw.h"

namespace fc::render {
class FfpDevice;
}

namespace fc::sfx {

class ParticleData;

class CookerFx {
 public:
  static constexpr std::array<float, 3> kSystemY = {0.1f, 0.1f, 0.73f};
  static constexpr int kDrawn = 2;

  void init(const ParticleData& data);
  void update(float dt);
  // with WORLD = `cooker_world`.
  void draw(render::FfpDevice& dev, const render::Matrix& cooker_world);

  bool ready() const { return data_ != nullptr; }
  int live(int i) const { return systems_[static_cast<std::size_t>(i)].count(); }
  int draws() const { return draws_; }
  const ParticleSystem& system(int i) const { return systems_[static_cast<std::size_t>(i)]; }

 private:
  const ParticleData* data_ = nullptr;
  std::array<ParticleSystem, 3> systems_{ParticleSystem{EmitterKind::kBasic}, ParticleSystem{EmitterKind::kBasic},
                                         ParticleSystem{EmitterKind::kBasic}};
  MsvcRand rnd_;
  std::vector<PointVertex> scratch_;
  int draws_ = 0;
};

}  // namespace fc::sfx
