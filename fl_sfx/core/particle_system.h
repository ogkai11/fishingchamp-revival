// LeParticleSys + LeParticle: the particle UPDATE math of the original, headless (no device, no
// vertex buffer). Phase A6; X1 draws what this produces. Spec: docs/formats/ptc.md §4.
//
// Original classes (Le3D\Particle, error strings):
//   LeParticle (0x4C bytes) ctor -> reset, Update
//                             UpdateColor, GetY
//   LeParticleSys base: Load (slot 7), SetCount
//                             SetPosition, GetPosition
//                             SetColorTimes, SetElapsed
//                             fill VB (position, colour per particle)
//   InitAll (slot 9) calls InitParticle (slot 11) for i < count.
// Three subclasses implement slots 10 (Update) and 11 (InitParticle); `EmitterKind` picks one:
//   kBasic fight + cooker: Update, Init
//   kExtended monster fish + aquarium: Update, Init
//              (the aquarium wrapper adds a frustum test before: render side)
//   kSnow FLSnow: Update, Init
//
// Determinism: the original calls the CRT rand(); callers pass the one MsvcRand that stands for
// it, so a given seed reproduces the original draw order. Float math stays in float: the D3D9
// device switches the x87 unit to 24-bit precision (no D3DCREATE_FPU_PRESERVE), ASSUMPTION A-A6-05.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "engine/assets/ptc.h"
#include "engine/core/msvc_rand.h"

namespace fc::sfx {

struct Vec3 {
  float x = 0, y = 0, z = 0;
};

// The 0x4C-byte particle, field for field (offsets in comments).
struct Particle {
  std::int32_t alive = 0;
  std::int32_t wobble = 0;
  float age = 0;
  float life = 0;
  float fade = 0;              // fade-out seconds after the life ends (0 = die at once)
  float gravity = 0;           // y acceleration
  float wobble_period = 0;     // seconds between direction flips
  float wobble_amp = 0;        // sign flips at each period
  float wobble_timer = 0;
  float unused_24 = 0;         // (only zeroed)
  std::int32_t color_index = 0;  // current colour key
  float fade_timer = 0;
  std::uint32_t color = 0xFFFFFFFFu;  // D3DCOLOR (the vertex colour)
  Vec3 velocity;
  Vec3 position;               // (the vertex position)

  // LeParticle::Update(dt, move). False when the particle died this step.
  bool update(float dt, bool move);
  // LeParticle::UpdateColor(n, times, colours): piecewise-linear colour keys.
  void update_color(std::int32_t n, const float* times, const assets::PtcColor* colors);
};

enum class EmitterKind { kBasic, kExtended, kSnow };

// MSVC _ftol (truncation): out-of-range and NaN give 0x80000000.
std::int32_t orig_ftol(float v);

class ParticleSystem {
 public:
  static constexpr float kNoKillHeight = -1.0f;

  explicit ParticleSystem(EmitterKind kind = EmitterKind::kBasic) : kind_(kind) {}

  EmitterKind kind() const { return kind_; }

  // field stores (the same values FLParticleData copies):
  // the definition and. Particles are allocated by set_count().
  void load(const assets::PtcDef& def);
  const assets::PtcDef& def() const { return def_; }

  // SetCount: 1..0x200, else nothing changes (the original logs line 0x1AA).
  // Fresh particles: all zero, colour 0xFFFFFFFF. Sets the live count to n.
  bool set_count(std::int32_t n);
  // Create (slot 1): SetCount as loaded. Then call init_all().
  bool create() { return set_count(count_); }

  void set_position(Vec3 p) { position_ = p; }
  Vec3 position() const { return position_; }
  void set_elapsed(float t) { elapsed_ = t; }
  float elapsed() const { return elapsed_; }
  void set_kill_height(float y) { kill_height_ = y; }  // (kExtended)
  float kill_height() const { return kill_height_; }
  // SetColorTimes(span): keys evenly over `span` seconds (only when > 1 key).
  void set_color_times(float span);
  const std::array<float, assets::kPtcMaxColors>& color_times() const { return times_; }

  void init_particle(std::int32_t i, MsvcRand& rnd);  // slot 11 of the kind
  void init_all(MsvcRand& rnd);
  void update(float dt, MsvcRand& rnd);                // slot 10 of the kind

  // Live particles (vertex count of the draw, "Number Zero").
  std::int32_t count() const { return count_; }
  std::span<const Particle> particles() const {
    return {particles_.data(), static_cast<std::size_t>(live())};
  }
  std::span<Particle> particles_mut() {
    return {particles_.data(), static_cast<std::size_t>(live())};
  }
  std::size_t capacity() const { return particles_.size(); }

 private:
  std::int32_t live() const {
    const auto cap = static_cast<std::int32_t>(particles_.size());
    return count_ < cap ? count_ : cap;
  }
  void remove(std::int32_t i);  // the memmove + count-- of the three Update functions
  void init_basic(Particle& p, MsvcRand& rnd);
  void init_extended(Particle& p, MsvcRand& rnd);
  void init_snow(Particle& p, MsvcRand& rnd);
  void update_basic(float dt, MsvcRand& rnd);
  void update_extended(float dt, MsvcRand& rnd);
  void update_snow(float dt, MsvcRand& rnd);

  EmitterKind kind_;
  assets::PtcDef def_;
  std::int32_t count_ = 0;
  float elapsed_ = 0;
  Vec3 position_;
  std::array<float, assets::kPtcMaxColors> times_{};
  float kill_height_ = kNoKillHeight;  // (kExtended only)
  std::vector<Particle> particles_;
};

// The callers' set-up sequences (what happens between Load and the first Update).
// (aquarium room load, per AQU particle entry): SetCount
// SetPosition(pos), SetColorTimes(water - pos.y), kill height = water.
void setup_aquarium_emitter(ParticleSystem& ps, Vec3 pos, float water_height);
// FLMonsterFish::Init: kill height 10.0.
inline constexpr float kMonsterKillHeight = 10.0f;

// Which update the client runs for a PTC file name (by the class that loads it):
// FIGHTPTC* / COOKER* -> kBasic, SNOW -> kSnow, MONSTER* and the aquarium files -> kExtended.
// FIRE / TWINKLE are loaded by no code (A-A6-01); they are simulated as kExtended.
EmitterKind emitter_kind_for(const char* ptc_name);

}  // namespace fc::sfx
