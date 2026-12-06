#include "fl_objects/sun_light.h"

#include <cmath>
#include <cstring>
#include <vector>

#include "engine/render/d3d9_enums.h"

namespace fc::objects {

int lamp_lightmap_index(float t) {
  if (t >= 20.5f && t < 24.0f) {
    if (t < 20.75f) return 0;
    if (t < 21.0f) return 1;
    if (t < 21.25f) return 2;
    if (t < 21.5f) return 3;
    return 4;
  }
  if (t >= 0.0f) {
    if (t < 5.25f) return 4;
    if (t < 5.5f) return 5;
    if (t < 5.75f) return 6;
    if (t < 6.0f) return 7;
    if (t < 6.15f) return 8;
  }
  return -1;
}

bool SunLight::init(const assets::Vfs& vfs, std::string& error) {
  std::vector<std::uint8_t> bytes;
  // CIGDFile::Open("SUN.INF")
  if (!vfs.read(assets::ArchiveId::Effect, "SUN.INF", bytes, error)) {
    error = "Initialize Sun Light FAILED! (Effect.IGD/SUN.INF: " + error + ")";
    return false;
  }
  return init_from_bytes(bytes.data(), bytes.size(), error);
}

bool SunLight::init_from_bytes(const std::uint8_t* data, std::size_t size, std::string& error) {
  // axis = normalize((0, 1, 0) * R((1, 0, 0), -67 degrees)).
  const Quat q = quat_axis_degrees({1, 0, 0}, -67.0f);
  axis_ = normalize(transform_coord({0, 1, 0}, quat_matrix(q)));
  // Defaults before the file: diffuse 1.0, ambient 0.7 (0x3F333333).
  for (auto& c : diffuse_table_) c = {1, 1, 1};
  for (auto& c : ambient_table_) c = {0.7f, 0.7f, 0.7f};
  if (size < 2 * 0x240) {
    error = "SUN.INF is shorter than 0x480 bytes";
    return false;
  }
  // Read(0x240), Read(0x240).
  std::memcpy(diffuse_table_.data(), data, 0x240);
  std::memcpy(ambient_table_.data(), data + 0x240, 0x240);
  auto raise = [](float& c) {
    const float v = c + 0.15f;
    c = v;
    if (0.6f < v) c = 0.6f;
  };
  for (int i = 0; i < 13; ++i) raise(ambient_table_[i].r), raise(ambient_table_[i].g), raise(ambient_table_[i].b);
  for (int i = 42; i < 48; ++i) raise(ambient_table_[i].r), raise(ambient_table_[i].g), raise(ambient_table_[i].b);
  set_time(0.0f);  // at the end (clock still 00:00 then)
  return true;
}

void SunLight::set_time(float t) {
  // angle16 = ftol(-(t + 24 - 6) * 2730.6667), rotation about the sun axis.
  const double a = -((static_cast<double>(t) + 24.0 - 6.0) * 2730.666748046875);
  const auto angle16 = static_cast<std::uint16_t>(ftol(a));
  const render::Matrix m = quat_matrix(quat_axis_angle16(axis_, angle16));
  const Vec3 v = transform_coord({1, 0, 0}, m);
  direction_ = {-v.x, -v.y, -v.z};
  const double two_t = static_cast<double>(t) + static_cast<double>(t);
  const double fl = std::floor(two_t);
  const int i = ftol(fl) % 48;
  const int j = i == 47 ? 0 : i + 1;
  const float frac = static_cast<float>(two_t) - static_cast<float>(fl);
  auto lerp = [frac](const Rgb& p, const Rgb& q) {
    return Rgb{(q.r - p.r) * frac + p.r, (q.g - p.g) * frac + p.g, (q.b - p.b) * frac + p.b};
  };
  const int ii = i < 0 ? i + 48 : i;
  diffuse_ = lerp(diffuse_table_[ii], diffuse_table_[j]);
  ambient_ = lerp(ambient_table_[ii], ambient_table_[j]);
}

std::uint32_t SunLight::ambient_argb() const {
  auto c = [](float v) { return static_cast<std::uint32_t>(ftol(v * 255.0f)) & 0xFF; };
  return (c(ambient_.r) << 16) | (c(ambient_.g) << 8) | c(ambient_.b);
}

render::Light SunLight::light() const {
  render::Light l;
  l.type = render::d3d9::light::DIRECTIONAL;
  l.diffuse = {diffuse_.r, diffuse_.g, diffuse_.b, 0};
  l.direction[0] = direction_.x;
  l.direction[1] = direction_.y;
  l.direction[2] = direction_.z;
  return l;
}

}  // namespace fc::objects
