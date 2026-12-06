#include "fl_objects/fish_swim.h"

#include <cmath>

#include "fl_objects/my_avatar.h"

namespace fc::objects {
namespace {

constexpr float kRandScale = 3.0518509e-05f;
constexpr float kFreqStep = 0.01f;

// cases (level 0..10): and the frequency base.
constexpr SwimLevel kLevels[11] = {
    {0.3f, 0.15f, 0.78f}, {0.4f, 0.3f, 1.23f},  {0.5f, 0.4f, 1.43f},  {0.6f, 0.45f, 1.69f},
    {0.7f, 0.5f, 1.86f},  {0.8f, 0.6f, 2.05f},  {1.0f, 0.7f, 2.22f},  {1.4f, 0.9f, 2.45f},
    {1.6f, 1.1f, 2.72f},  {1.8f, 1.3f, 3.01f},  {2.1f, 1.6f, 3.38f},
};

}  // namespace

render::Matrix swim_frame(const render::Matrix& avatar_world, const Vec3& cast_point) {
  render::Matrix m;
  const Vec3 d = forward_of(avatar_world);  // row 2, negated
  const Vec3 z{0.0f, 0.0f, 1.0f};
  const float c = dot(d, z);
  const float angle = std::acos(c);         // (_CIacos)
  const float s = d.x * z.z - d.z * z.x;
  if (0.0f < s) MyAvatar::rotate_about_up(m, angle);
  else if (s != 0.0f) MyAvatar::rotate_about_up(m, -angle);
  set_translation(m, cast_point);
  return m;
}

SwimLevel swim_level(int level) {
  if (level < 0 || level > 10) return {0.0f, 0.0f, 0.0f};
  return kLevels[level];
}

float swim_period_base(int size_group) {
  switch (size_group) {
    case 1: return 5.0f;
    case 2: return 6.0f;
    case 3: return 7.0f;
    case 4: return 7.1f;
    case 5: return 7.2f;
    default: return 0.0f;
  }
}

float swim_ring_size(int size_group) {
  switch (size_group) {
    case 1: return 0.62f;  // 0x3F1EB852
    case 2: return 0.75f;  // 0x3F400000
    case 3: case 4: case 5: return 1.0f;
    default: return -1.0f;  // the size is not set (the ctor's)
  }
}

int swim_ptc_index(int fish_id, int level) {
  if (fish_id == 0x43) return 10;
  if ((fish_id >= 0x28 && fish_id <= 0x3F) || fish_id == 0x55 || fish_id == 0x4C) return 11;
  if (fish_id == 0x44) return 12;
  if (fish_id == 0x5E) return 13;
  return level - 1;
}

void FishSwim::enter(const SwimFish& fish, std::uint32_t wall_time) {
  fish_ = fish;
  active_ = true;
  t_ = 0.0f;
  alarm_on_ = false;
  alarm_period_ = 0.0f;
  alarm_start_ = 0.0f;
  roll_level(wall_time);
  from_ = to_;
  period_ = kSwimFirstPeriod;
  last_level_ = -1;
  level_ = 0;
  rings_.clear();
  rolls_ = 0;
}

void FishSwim::exit() {
  alarm_on_ = false;
  if (burst_) burst_ = false;
  for (CkWave& w : rings_) w.end();
  rings_.clear();
  active_ = false;
}

void FishSwim::roll_level(std::uint32_t wall_time) {
  ++rolls_;
  rng_.srand(wall_time);                     // srand(time(0))
  const int r = rng_.rand() & 1;             // rand() & 0x80000001 (rand() >= 0)
  last_level_ = level_;
  level_ = fish_.size_rank + (r != 0 ? -2 : 0);
  if (level_ < 0) level_ = 0;
  else if (level_ > 10) level_ = 10;
  if (level_ <= 10) {
    const SwimLevel& lv = kLevels[level_];
    amp_x_ = lv.ax;
    amp_z_ = lv.az;
    freq_x_ = static_cast<float>(rng_.rand() % 40 - 20) * kFreqStep + lv.base;
    freq_z_ = static_cast<float>(rng_.rand() % 40 - 20) * kFreqStep + lv.base;
  }
  // the target = sin(0) * amplitude in the frame = the frame's origin.
  const Vec3 off{std::sin(0.0f) * amp_x_, 0.0f, std::sin(0.0f) * amp_z_};
  t_ = 0.0f;
  transition_ = true;
  to_ = transform_coord(off, frame_);
}

bool FishSwim::roll_period() {
  if (burst_) return false;
  ring_due_ = false;
  burst_ = false;
  const float base = swim_period_base(fish_.size_group);
  if (base != 0.0f) {
    const float r = static_cast<float>(rng_.rand()) * kRandScale;
    period_ = r + r - 1.0f + base;
  }
  if (level_ != 0 && level_ != last_level_) {
    ring_due_ = true;
    burst_ = true;
    return true;
  }
  return false;
}

// reset (elapsed 0), the data of the type
// create (SetCount + the vertex buffer).
void FishSwim::start_burst() {
  ptc_.set_elapsed(0.0f);
  const int type = swim_ptc_index(fish_.fish_id, level_);
  const assets::PtcDef* def = nullptr;
  if (type >= 0 && type < kFightPtcCount && defs_[static_cast<std::size_t>(type)]) {
    def = &*defs_[static_cast<std::size_t>(type)];
  }
  if (!def) {  // "Initialize Fighting Particle FAILED"
    burst_ = false;
    return;
  }
  ptc_ = sfx::ParticleSystem{sfx::EmitterKind::kBasic};
  ptc_.load(*def);
  if (!ptc_.create()) {
    burst_ = false;
    return;
  }
  ++bursts_;
}

void FishSwim::transition_step(Vec3& pos) {
  if (t_ > kSwimTransition) {
    t_ = 0.0f;
    transition_ = false;
    return;
  }
  pos.x = (to_.x - from_.x) * t_ + from_.x;
  pos.z = (to_.z - from_.z) * t_ + from_.z;
}

void FishSwim::sway(Vec3& pos) {
  const Vec3 off{std::sin(freq_x_ * t_) * amp_x_, 0.0f, std::sin(freq_z_ * t_) * amp_z_};
  from_ = transform_coord(off, frame_);
  from_.y = pos.y;                       // matrix's y
  pos = from_;
}

void FishSwim::splash(float dt, const Vec3& pos) {
  if (burst_) {
    const Vec3 at{pos.x, kSwimSplashY, pos.z};
    if (ring_due_) {
      CkWave w;  // FGTWAVE (textures in FishingVisuals)
      const float size = swim_ring_size(fish_.size_group);
      if (size >= 0.0f) w.begin(size);
      else w.begin(0.0f);
      w.place(at.x, at.z);
      rings_.push_back(w);
      ++rings_started_;
      ring_due_ = false;
    }
    if (ring_timer_ > kSwimRingEvery) {
      ring_due_ = true;
      ring_timer_ = 0.0f;
    }
    ring_timer_ = dt + ring_timer_;
    ptc_.set_position({at.x, at.y, at.z});
    ptc_.update(dt, rng_);
    if (ptc_.count() <= 0) burst_ = false;
  }
  for (std::size_t i = 0; i < rings_.size();) {
    if (rings_[i].tick(dt)) {
      ++i;
      continue;
    }
    rings_[i].end();
    rings_.erase(rings_.begin() + static_cast<std::ptrdiff_t>(i));
  }
}

void FishSwim::update(float dt, std::uint32_t wall_time, Vec3& pos) {
  if (!active_) return;
  clock_ += dt;
  t_ = dt + t_;
  if (fish_.motion == 0) {
    // LeCAlarm: armed with when off; Alarm() fires once and switches itself off.
    if (!alarm_on_) {
      alarm_period_ = period_;
      alarm_on_ = true;
      alarm_start_ = clock_;
    }
    if (!(clock_ - alarm_start_ < alarm_period_)) {
      alarm_on_ = false;
      roll_level(wall_time);
      if (roll_period()) start_burst();
    }
    if (transition_) transition_step(pos);
    else sway(pos);
  }
  // motion 1 (the boss circle around MainGame) is the boss lane (A-G4C-02).
  splash(dt, pos);
}

}  // namespace fc::objects
