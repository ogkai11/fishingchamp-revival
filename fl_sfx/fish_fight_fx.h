// The hooked fish's fight effects (phase X1): FLFightPtc sparks and the FGTWAVE splash rings at the
// fish, driven by the part of FLFish (FL_OBJECTS\FLFish.cpp, avatar) that picks them.
//
// FLFish fields used here (ctor):
//   fish id, size group 1..5, size rank 1..10 (at the bite)
//   previous / current "activity" 0..10 alarm period 1.0 at
//   "spawn a ring now", particles on, ring timer,
//   FLFightPtc (LeParticleSys), ring list (FL_SFX objects)
// FLFish::Update (every frame while the avatar is seated): the state
//   function of table (state for every normal fish; the
//   monster fish), then.
// (state 0): on the LeCAlarm (srand(time)
//   (rand() odd ? 2 : 0), clamped 0..10; the sway amplitudes), then
//   only while the particles are off: - 1 + {5, 6, 7, 7.1, 7.2}[group - 1];
//   SetElapsed(0) (8), the record
//   Create (SetCount + vertex buffer). The record:
//   fish 0x43 -> 10; fish 40..63, 0x4C, 0x55 -> 11; 0x44 -> 12; 0x5E -> 13; else - 1.
// while -> a new FGTWAVE ring (textures "FGTWAVE"
//   from Effect.IGD) of half size 0.62 / 0.75 / 1.0 group 1 / 2 / 3..5,
//   placed at the fish (the ring's own y -0.197); every 0.3 s
//   another ring; the system's position = the fish with y = -0.18 (0xBE3851EC), Update(dt);
//   no live particle -> release. Then every ring ticks (10 frames at 10/s)
//   and finished rings are deleted.
// (draw, from the avatar's late pass): the rings, then the
//   particles (states, texture).
//
// Every FIGHTPTC file has loop 1 and duration 0, so once on, the sparks respawn for good
// is cleared only when a system has no particle (never, with these files) or Create fails.
// In the game G4c simulates the burst (FishingVisuals::fight_particles) and X1 draws it through
// draw_external() (A-X1-03); this class's own FLFish port runs only for `front fx fight`.
//
// (the ring draw, shared with G4a's CKWAVE): WORLD = I, LIGHTING 0, blend
// SRCALPHA / INVSRCALPHA, alpha = TEXTURE x DIFFUSE, FVF 0x102 strip of the ring quad.
#pragma once

#include <array>
#include <cstdint>
#include <list>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "engine/core/msvc_rand.h"
#include "engine/render/texture.h"
#include "fl_objects/fishing_visuals.h"
#include "fl_objects/le3d_math.h"
#include "fl_sfx/core/particle_system.h"
#include "fl_sfx/particle_draw.h"

struct ID3D11Device;

namespace fc::assets {
class Vfs;
}

namespace fc::sfx {

class ParticleData;

// the FIGHTPTC record for a fish id and the activity.
int fight_ptc_index(int fish_id, int activity);
// the next alarm period for a size group (r in [0, 1]).
float fight_alarm_period(int size_group, float r);
// the ring half size of a size group (0 = not set, default).
float fight_wave_size(int size_group);

// The seam with G4c (fish swim + FIGHTPTC scheduling, headless, exposed through FishingVisuals):
// when another module simulates FLFish's fight particles and rings, X1 only DRAWS them with the
// original's point-sprite path and ring draw
// WorldEffects::set_fight_source() switches FishFightFx's own FLFish port off.
struct FightParticles {
  const ParticleSystem* system = nullptr;  // a live FLFightPtc (LeParticleSys)
  int record = -1;                         // its FIGHTPTC index: picks the texture
                                           // -1 = by the record's texture name (G4c's bursts)
};
struct FightSource {
  std::vector<FightParticles> systems;
  std::vector<const objects::CkWave*> rings;  // FGTWAVE rings (list)
};

class FishFightFx {
 public:
  static constexpr float kWaveInterval = 0.3f;
  static constexpr float kFishY = -0.18f;       // 0xBE3851EC
  static constexpr float kFirstPeriod = 1.0f;

  bool create(ID3D11Device* device, const assets::Vfs& vfs, const ParticleData* data);

  // (the bite): the size classes of the fish now on the hook.
  void set_fish(int fish_id, int size_group, int size_rank);
  // for one frame. `wall_time` stands for time(NULL) (srand).
  void update(float dt, const objects::Vec3& fish, std::uint32_t wall_time);
  // (rings, then the particles).
  void draw(render::FfpDevice& dev) const;
  // for systems and rings simulated elsewhere (the G4c seam above).
  void draw_external(render::FfpDevice& dev, const FightSource& src) const;

  // Debug: start the sparks of record `index` now (as would).
  void force(int index, int size_group);
  void stop();

  bool active() const { return active_; }
  bool forced() const { return forced_; }  // started by force() (debug): runs while seated
  int index() const { return index_; }
  int activity() const { return cur_; }
  int live_particles() const { return active_ ? ps_.count() : 0; }
  int rings() const { return static_cast<int>(waves_.size()); }
  const ParticleSystem& system() const { return ps_; }
  nlohmann::json json() const;

 private:
  void start(int index);
  void draw_ring(render::FfpDevice& dev, const objects::CkWave& w) const;
  void draw_system(render::FfpDevice& dev, const ParticleSystem& ps, int record) const;

  const ParticleData* data_ = nullptr;
  std::array<render::Texture, objects::kWaveFrames> wave_tex_;
  std::array<bool, objects::kWaveFrames> wave_ok_{};
  ParticleSystem ps_{EmitterKind::kBasic};
  MsvcRand rnd_;                            // the CRT rand() / the particles
  int fish_id_ = -1;
  int group_ = 0;
  int rank_ = 0;
  int prev_ = 0, cur_ = 0;
  float period_ = kFirstPeriod;
  float alarm_period_ = kFirstPeriod;
  float alarm_t_ = 0;                       // LeCAlarm
  bool alarm_on_ = false;
  bool spawn_ring_ = false;
  bool active_ = false;
  float ring_t_ = 0;
  int index_ = -1;                          // FLFightPtc
  bool forced_ = false;
  objects::Vec3 pos_;
  std::list<objects::CkWave> waves_;
  mutable std::vector<PointVertex> scratch_;
};

}  // namespace fc::sfx
