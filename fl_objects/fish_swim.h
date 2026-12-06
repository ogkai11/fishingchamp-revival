// The hooked fish swimming during the fight (phase G4c): FLFish (avatar)
// in its "hooked" state (enter, update, exit). The line end
// (line modes 3/4) is this fish's position, so the line follows it. Headless: the
// FGTWAVE ring sprites are CkWave records and the FIGHTPTC burst is the headless
// `sfx::ParticleSystem` (X1 draws particles; FishingVisuals draws the rings).
//
// Original (FishingChamp.exe, docs/fishing.md "G4c"):
//   at the bite: the swim frame (= the fish matrix)
//             = RotY(angle between +Z and the avatar's forward -(row 2), sign of its x)
//             at the cast point (x, -0.2, z); fish 94 has its own branch (boss lane)
//   enter: t, the alarm cleared, (level roll), start
//             = target, alarm period, last level, level
//             FGTWAVE000..009 loaded (Effect.IGD)
//   update: t += dt; the motion (the boss circle);
//             the splash; the tutorial hints (phase L7)
//   LeCAlarm (LeCommon Alarm(): one shot; re-armed with the next frame):
//             when it fires, then (true -> FIGHTPTC burst: reset
//             data, create; failure); then the transition
//             while, else the sway: ((sin(fx t) ax, 0,
//             sin(fz t) az)), y = the fish's current y, fish
//   srand(time(0)); level rank - (rand() & 1 ? 2 : 0), 0..10;
//             old level
//   then by level (table): ax / az and fx / fz
//             (rand() % 40 - 20) * 0.01 + base; target ((sin 0 ax,
//             0, sin 0 az)) = the frame's origin; t = 0; transition
//   only when no burst runs: period * 2 / 32767 - 1 +
//             {5, 6, 7, 7.1, 7.2}[size group - 1]; burst flags when the level is
//             not 0 and changed (returns 1)
//   t > 1: t = 0, else x / z = lerp(t), y kept
//   while the burst runs: at the fish (y = -0.18) a new FGTWAVE ring when
//             (size by group: 0.62 / 0.75 / 1.0), every 0.3 s
//             again; the particles follow the fish and update; none left
//             (<= 0) -> stop. Every ring ticks; finished
//             rings are removed
//   exit: alarm cleared, the burst stopped, the rings ended and freed
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "engine/assets/ptc.h"
#include "engine/core/msvc_rand.h"
#include "fl_objects/fishing_visuals.h"
#include "fl_objects/le3d_math.h"
#include "fl_sfx/core/particle_system.h"

namespace fc::objects {

inline constexpr int kFightPtcCount = 14;               // FIGHTPTC000..013
inline constexpr float kSwimSplashY = -0.18f;           // 0xBE3851EC
inline constexpr float kSwimRingEvery = 0.3f;
inline constexpr float kSwimTransition = 1.0f;
inline constexpr float kSwimFirstPeriod = 1.0f;

// What FLFish knows about the hooked fish (fishing::FishOnHook).
struct SwimFish {
  int fish_id = -1;
  int size_group = 1;   // (1..5)
  int size_rank = 1;    // (1..10)
  int motion = 0;       // (0 sway, 1 boss circle)
};

// (the normal branch): the swim frame for an avatar world and the cast
render::Matrix swim_frame(const render::Matrix& avatar_world, const Vec3& cast_point);
// table: amplitude (x, z) and frequency base of a level 0..10.
struct SwimLevel {
  float ax, az, base;
};
SwimLevel swim_level(int level);
// table: the alarm period base of a size group 1..5 (0 = other: unchanged).
float swim_period_base(int size_group);
// table: the FGTWAVE ring half size of a size group.
float swim_ring_size(int size_group);
// the FIGHTPTC index of a burst.
int swim_ptc_index(int fish_id, int level);

class FishSwim {
 public:
  using PtcDefs = std::array<std::optional<assets::PtcDef>, kFightPtcCount>;

  // The FIGHTPTC records (MainGame's FLParticleData); a missing one = that
  // burst fails ("Initialize Fighting Particle FAILED").
  void set_ptc_def(int index, const assets::PtcDef& def) {
    if (index >= 0 && index < kFightPtcCount) defs_[static_cast<std::size_t>(index)] = def;
  }
  void set_frame(const render::Matrix& frame) { frame_ = frame; }
  const render::Matrix& frame() const { return frame_; }

  // `wall_time` = time(NULL) srand (A-G4A-04).
  void enter(const SwimFish& fish, std::uint32_t wall_time);
  void exit();
  bool active() const { return active_; }
  const SwimFish& fish() const { return fish_; }

  // `pos` = the fish matrix's translation
  // x / z are set, y is kept (moves it afterwards).
  void update(float dt, std::uint32_t wall_time, Vec3& pos);

  // ---- what is drawn / probed
  const std::vector<CkWave>& rings() const { return rings_; }
  bool burst() const { return burst_; }
  const sfx::ParticleSystem* particles() const { return burst_ ? &ptc_ : nullptr; }
  int level() const { return level_; }
  int last_level() const { return last_level_; }
  float period() const { return period_; }
  float t() const { return t_; }
  bool transition() const { return transition_; }
  float amp_x() const { return amp_x_; }
  float amp_z() const { return amp_z_; }
  float freq_x() const { return freq_x_; }
  float freq_z() const { return freq_z_; }
  int bursts() const { return bursts_; }          // bursts started (probe)
  int rolls() const { return rolls_; }            // level rolls since the enter
  int rings_started() const { return rings_started_; }
  const MsvcRand& rng() const { return rng_; }

 private:
  void roll_level(std::uint32_t wall_time);
  bool roll_period();
  void start_burst();
  void sway(Vec3& pos);
  void transition_step(Vec3& pos);
  void splash(float dt, const Vec3& pos);

  PtcDefs defs_;
  render::Matrix frame_;
  SwimFish fish_;
  bool active_ = false;           // FLFish state
  MsvcRand rng_;                  // the CRT rand() (A-G4C-02)
  float t_ = 0.0f;
  int level_ = 0;
  int last_level_ = -1;
  float amp_x_ = 0.0f, amp_z_ = 0.0f;
  float freq_x_ = 0.0f, freq_z_ = 0.0f;
  Vec3 from_, to_;
  bool transition_ = false;
  float period_ = kSwimFirstPeriod;
  // LeCAlarm (A-G4C-03: the QPC clock is the sum of the frame times)
  bool alarm_on_ = false;
  float alarm_period_ = 0.0f;
  float alarm_start_ = 0.0f;
  float clock_ = 0.0f;
  // the burst
  bool burst_ = false;
  bool ring_due_ = false;
  float ring_timer_ = 0.0f;
  sfx::ParticleSystem ptc_{sfx::EmitterKind::kBasic};  // FLFightPtc
  std::vector<CkWave> rings_;
  int bursts_ = 0, rings_started_ = 0, rolls_ = 0;
};

}  // namespace fc::objects
