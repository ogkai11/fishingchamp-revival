// The sun and the world clock's lighting (FL_MAIN, MainGame). Phase R3.
//
//   init (+ SUN.INF, Effect.IGD): the sun's rotation axis is (0, 1, 0)
//          turned -67 degrees about X; SUN.INF holds 48 diffuse and 48 ambient colours (one per
//          half hour, 2 x 0x240 bytes); ambient entries 0..12 (00:00-06:00) and 42..47
//          (21:00-23:30) become min(c + 0.15, 0.6).
//   time (direction) + (colours), run when the clock changes
//          (sets the MainGame flag acts on it):
//            direction = -(1, 0, 0) * R(axis, angle16), angle16 = ftol(-(t + 24 - 6) * 65536/24)
//            diffuse/ambient = lerp(table[i], table[i+1], frac), i = floor(2t) % 48
//          The diffuse goes to light 0 (directional), the ambient to
//          D3DRS_AMBIENT (ftol(c * 255) per channel).
//   lamps: street lamps are on when t < 6.15 or t >= 20.5; their ground light map
//          is LIGHTMAP00n.TGA with n (0..4 in the evening, 4 at night, 5..8 at
//          dawn).
// t = hour + minute / 60.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "engine/assets/vfs.h"
#include "engine/render/ffp_state.h"
#include "fl_objects/le3d_math.h"

namespace fc::objects {

struct Rgb {
  float r = 0, g = 0, b = 0;
};

// the clock as float hours.
inline float clock_hours(int hour, int minute) {
  return static_cast<float>(static_cast<double>(minute) * 0.016666668 + static_cast<double>(hour));
}

// index of the street-lamp light map for time t, or -1 (lamps off, the original
// returns NULL).
int lamp_lightmap_index(float t);

inline bool lamps_on(float t) { return t < 6.15f || t >= 20.5f; }

class SunLight {
 public:
  // sets the defaults, reads SUN.INF from Effect.IGD. False when it is missing.
  bool init(const assets::Vfs& vfs, std::string& error);
  // Same, from the bytes of SUN.INF (tests).
  bool init_from_bytes(const std::uint8_t* data, std::size_t size, std::string& error);

  // for time t (hours).
  void set_time(float t);

  const Vec3& axis() const { return axis_; }
  const Vec3& direction() const { return direction_; }  // light 0 direction
  const Rgb& diffuse() const { return diffuse_; }
  const Rgb& ambient() const { return ambient_; }
  // D3DRS_AMBIENT value (with alpha 0).
  std::uint32_t ambient_argb() const;
  // Light 0 as set (directional, diffuse from the table).
  render::Light light() const;

  const std::array<Rgb, 48>& diffuse_table() const { return diffuse_table_; }
  const std::array<Rgb, 48>& ambient_table() const { return ambient_table_; }

 private:
  Vec3 axis_;
  Vec3 direction_{0, 0, 1};
  Rgb diffuse_{1, 1, 1};
  Rgb ambient_{0, 0, 0};
  std::array<Rgb, 48> diffuse_table_{};
  std::array<Rgb, 48> ambient_table_{};
};

}  // namespace fc::objects
