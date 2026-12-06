#include "fl_sfx/core/particle_system.h"

#include <cctype>
#include <cmath>
#include <cstring>

namespace fc::sfx {
namespace {

// Constants of the original (float, read from the exe).
constexpr float kRandScale = 3.0518509e-05f;   // (0x38000100), ~1/32767
constexpr float kTwoPi = 6.2831855f;
constexpr float kDegToRad = 0.017453292f;
constexpr float kHalf = 0.5f;
constexpr float kOne = 1.0f;
constexpr float k255 = 255.0f;
constexpr float kMinusOne = -1.0f;
constexpr float kSnowFloor = -0.2f;            // (0xBE4CCCCD)
constexpr std::int32_t kFadeCutoff = 10;

float rnd01(MsvcRand& r) { return static_cast<float>(r.rand()) * kRandScale; }

}  // namespace

std::int32_t orig_ftol(float v) {
  if (!(v > -2147483649.0f && v < 2147483648.0f)) return INT32_MIN;  // x87 integer indefinite
  return static_cast<std::int32_t>(v);
}

// LeParticle::Update(float dt, int move)
bool Particle::update(float dt, bool move) {
  const float next = dt + age;
  if (next < life) {
    age = next;
  } else {
    if (fade <= 0.0f) {
      age = 0;
      fade_timer = 0;
      alive = 0;
      return false;
    }
    fade_timer = dt + fade_timer;
    const std::int32_t v = orig_ftol((kOne - fade_timer / fade) * k255);
    const std::uint32_t b = static_cast<std::uint32_t>(v) & 0xFFu;
    color = 0xFF000000u | (b << 16) | (b << 8) | b;  // ((v | ~0xFF) << 8 | b) << 8 | b
    if (v < kFadeCutoff) fade = 0;  // dies on the next step
  }
  if (!move) return true;
  // (vel * dt) then (pos += ...)
  const Vec3 step{velocity.x * dt, velocity.y * dt, velocity.z * dt};
  position.x = step.x + position.x;
  position.y = step.y + position.y;
  position.z = step.z + position.z;
  position.y = gravity * kHalf * (dt * dt) + position.y;
  if (wobble != 0) {
    wobble_timer = dt + wobble_timer;
    if (wobble_timer > wobble_period) {
      wobble_amp = wobble_amp * kMinusOne;
      wobble_timer = 0;
    }
    position.x = wobble_period * dt * wobble_amp + position.x;
  }
  velocity.y = dt * gravity + velocity.y;
  return true;
}

// LeParticle::UpdateColor(int n, float* times, BYTE* colors)
void Particle::update_color(std::int32_t n, const float* times, const assets::PtcColor* colors) {
  std::int32_t cur = color_index;
  std::int32_t next = cur + 1;
  if (age > times[next]) {  // stay when age <= key
    color_index = next;
    if (next + 1 >= n) {  // past the last key: hold it, step the index back
      color = colors[next].packed();
      color_index = next - 1;
      return;
    }
    cur = next;
    next = next + 1;
  }
  // t = (age - cur * times[1]) / times[1]
  const float t = (age - static_cast<float>(cur) * times[1]) / times[1];
  auto lerp = [t](std::uint8_t a, std::uint8_t b) {
    const std::int32_t diff = std::int32_t{b} - std::int32_t{a};
    return static_cast<std::uint8_t>(
        orig_ftol(static_cast<float>(diff) * t + static_cast<float>(a)) & 0xFF);
  };
  const auto& c0 = colors[cur];
  const auto& c1 = colors[next];
  const std::uint32_t r0 = lerp(c0.b0, c1.b0), r1 = lerp(c0.b1, c1.b1), r2 = lerp(c0.b2, c1.b2);
  color = r0 | (r1 << 8) | (r2 << 16);
}

void ParticleSystem::load(const assets::PtcDef& def) {
  def_ = def;
  count_ = def.count;  // is written straight by the reader
}

bool ParticleSystem::set_count(std::int32_t n) {
  if (n < 1 || n > assets::kPtcMaxParticles) return false;
  count_ = n;
  particles_.assign(static_cast<std::size_t>(n), Particle{});
  return true;
}

void ParticleSystem::set_color_times(float span) {
  const std::int32_t n = def_.color_count;
  if (n <= 1) return;
  times_.fill(0.0f);
  for (std::int32_t i = 1; i < n; ++i) {
    times_[static_cast<std::size_t>(i)] =
        span / static_cast<float>(n - 1) + times_[static_cast<std::size_t>(i - 1)];
  }
}

void ParticleSystem::init_all(MsvcRand& rnd) {
  for (std::int32_t i = 0; i < count_; ++i) init_particle(i, rnd);
}

void ParticleSystem::init_particle(std::int32_t i, MsvcRand& rnd) {
  if (i < 0 || static_cast<std::size_t>(i) >= particles_.size()) return;  // x64 guard
  Particle& p = particles_[static_cast<std::size_t>(i)];
  switch (kind_) {
    case EmitterKind::kBasic: init_basic(p, rnd); break;
    case EmitterKind::kExtended: init_extended(p, rnd); break;
    case EmitterKind::kSnow: init_snow(p, rnd); break;
  }
}

void ParticleSystem::update(float dt, MsvcRand& rnd) {
  switch (kind_) {
    case EmitterKind::kBasic: update_basic(dt, rnd); break;
    case EmitterKind::kExtended: update_extended(dt, rnd); break;
    case EmitterKind::kSnow: update_snow(dt, rnd); break;
  }
}

void ParticleSystem::remove(std::int32_t i) {
  // rep movsd of (count - i - 1) * 0x13 dwords, then --count
  const std::int32_t n = live();
  if (i + 1 < n) {
    std::memmove(&particles_[static_cast<std::size_t>(i)],
                 &particles_[static_cast<std::size_t>(i) + 1],
                 sizeof(Particle) * static_cast<std::size_t>(n - i - 1));
  }
  --count_;
}

namespace {

// The shared spawn of all three InitParticle versions
// direction in a cone around +y, speed, base velocity, spawn box around the emitter.
void spawn_motion(Particle& p, const assets::PtcDef& d, Vec3 emitter, MsvcRand& rnd) {
  const float yaw = rnd01(rnd) * kTwoPi;                                         // [+14h]
  const float pitch = rnd01(rnd) * static_cast<float>(d.spread_deg) * kDegToRad;  // fimul
  p.velocity.y = std::cos(pitch);
  const float s = std::sin(pitch);
  p.velocity.x = std::cos(yaw) * s;
  p.velocity.z = std::sin(yaw) * s;
  const float speed = rnd01(rnd) * d.speed_range + d.speed_min;
  p.velocity.x = speed * p.velocity.x;
  p.velocity.y = speed * p.velocity.y;
  p.velocity.z = speed * p.velocity.z;
  p.velocity.x = d.base_velocity.x + p.velocity.x;
  p.velocity.y = d.base_velocity.y + p.velocity.y;
  p.velocity.z = d.base_velocity.z + p.velocity.z;
  p.position.y = emitter.y;
  const float rx = rnd01(rnd);
  p.position.x = (rx + rx - kOne) * d.spread_x + emitter.x;
  const float rz = rnd01(rnd);
  p.position.z = (rz + rz - kOne) * d.spread_z + emitter.z;
}

// Wobble block.
void spawn_wobble(Particle& p, const assets::PtcDef& d, MsvcRand& rnd) {
  if (d.wobble == 0) {
    p.wobble = 0;
    return;
  }
  const float freq = rnd01(rnd) * static_cast<float>(d.wobble_freq_range) +
                     static_cast<float>(d.wobble_freq_min);  // fimul, fiadd
  const float amp = rnd01(rnd) * d.wobble_amp_range + d.wobble_amp_min;
  p.wobble = 1;
  p.wobble_period = kOne / (freq + freq);
  p.wobble_amp = amp;
}

}  // namespace

// (FLFightPtc / cooker): no fade, no wobble, white.
void ParticleSystem::init_basic(Particle& p, MsvcRand& rnd) {
  p.age = 0;
  p.alive = 1;
  p.gravity = def_.gravity;
  p.life = rnd01(rnd) * def_.life_range + def_.life_min;
  spawn_motion(p, def_, position_, rnd);
  p.color = 0xFFFFFFFFu;
}

// (monster fish, aquarium): + fade, type 3 offset, wobble, colour keys.
void ParticleSystem::init_extended(Particle& p, MsvcRand& rnd) {
  p.age = 0;
  p.alive = 1;
  p.gravity = def_.gravity;
  p.life = rnd01(rnd) * def_.life_range + def_.life_min;
  p.fade = rnd01(rnd) * def_.fade_range + def_.fade_min;
  spawn_motion(p, def_, position_, rnd);
  if (def_.type == 3) {  // pos += vel once
    p.position.x = p.velocity.x + p.position.x;
    p.position.y = p.velocity.y + p.position.y;
    p.position.z = p.velocity.z + p.position.z;
  }
  spawn_wobble(p, def_, rnd);
  if (def_.color_count == 0) {
    p.color = 0xFFFFFFFFu;
    return;
  }
  p.color_index = 0;
  p.color = def_.colors[0].packed();
}

// (FLSnow): basic + wobble.
void ParticleSystem::init_snow(Particle& p, MsvcRand& rnd) {
  p.age = 0;
  p.alive = 1;
  p.gravity = def_.gravity;
  p.life = rnd01(rnd) * def_.life_range + def_.life_min;
  spawn_motion(p, def_, position_, rnd);
  p.color = 0xFFFFFFFFu;
  spawn_wobble(p, def_, rnd);
}

void ParticleSystem::update_basic(float dt, MsvcRand& rnd) {
  if (def_.duration > 0.0f) elapsed_ = dt + elapsed_;
  for (std::int32_t i = 0; i < live(); ++i) {
    Particle& p = particles_[static_cast<std::size_t>(i)];
    if (p.update(dt, true)) continue;
    if (def_.loop == 0 || def_.duration < elapsed_) {
      remove(i);  // the next particle moved into slot i is skipped this frame (i++), as
    } else {
      init_particle(i, rnd);
    }
  }
}

void ParticleSystem::update_extended(float dt, MsvcRand& rnd) {
  const bool move = def_.type != 3;
  if (def_.duration > 0.0f) elapsed_ = dt + elapsed_;
  for (std::int32_t i = 0; i < live(); ++i) {
    Particle& p = particles_[static_cast<std::size_t>(i)];
    if (p.position.y > kill_height_) p.life = 0;
    if (!p.update(dt, move)) {
      if (def_.loop != 0 && elapsed_ <= def_.duration) {
        init_particle(i, rnd);
      } else {
        remove(i);
        continue;
      }
    }
    if (def_.color_count > 1) {
      particles_[static_cast<std::size_t>(i)].update_color(def_.color_count, times_.data(),
                                                           def_.colors.data());
    }
  }
}

// (no elapsed counting; particles under y = -0.2 die)
void ParticleSystem::update_snow(float dt, MsvcRand& rnd) {
  for (std::int32_t i = 0; i < live(); ++i) {
    Particle& p = particles_[static_cast<std::size_t>(i)];
    const bool alive = p.update(dt, true);
    if (p.position.y < kSnowFloor || !alive) {
      if (def_.loop == 0 || def_.duration < elapsed_) {
        remove(i);
      } else {
        init_particle(i, rnd);
      }
    }
  }
}

void setup_aquarium_emitter(ParticleSystem& ps, Vec3 pos, float water_height) {
  ps.set_count(ps.count());
  ps.set_position(pos);
  ps.set_color_times(water_height - pos.y);
  ps.set_kill_height(water_height);
}

EmitterKind emitter_kind_for(const char* ptc_name) {
  auto starts = [ptc_name](const char* prefix) {
    for (std::size_t i = 0; prefix[i] != 0; ++i) {
      if (ptc_name[i] == 0 ||
          std::toupper(static_cast<unsigned char>(ptc_name[i])) != prefix[i]) {
        return false;
      }
    }
    return true;
  };
  if (starts("FIGHTPTC") || starts("COOKER")) return EmitterKind::kBasic;
  if (starts("SNOW")) return EmitterKind::kSnow;
  return EmitterKind::kExtended;  // MONSTER*, AQ_*, FIRE, TWINKLE
}

}  // namespace fc::sfx
