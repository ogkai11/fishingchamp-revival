// Small vector/matrix helpers of the Le3D library (statically linked into FishingChamp.exe,
// "Math helpers ", R02 §1.5), ported with their exact formulas. Used by the
// world scene (R3): camera, sun, sky, terrain, objects.
//
// Conventions are D3DX's: row vectors, v' = v * M, left-handed. render::Matrix has the same
// layout as D3DMATRIX.
#pragma once

#include <cmath>
#include <cstdint>

#include "engine/render/ffp_state.h"

namespace fc::objects {

struct Vec3 {
  float x = 0, y = 0, z = 0;
};

inline Vec3 operator+(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(const Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline float length_sq(const Vec3& a) { return dot(a, a); }
inline float length(const Vec3& a) { return std::sqrt(dot(a, a)); }
// normalise when the length is above 0 (otherwise unchanged).
inline Vec3 normalize(const Vec3& a) {
  const float l = length(a);
  return l > 0 ? Vec3{a.x / l, a.y / l, a.z / l} : a;
}

// v * M including the translation row (w = 1, no division).
inline Vec3 transform_coord(const Vec3& v, const render::Matrix& m) {
  return {v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0] + m.m[3][0],
          v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1] + m.m[3][1],
          v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2] + m.m[3][2]};
}

// D3DXMatrixRotationX.
inline render::Matrix rotation_x(float a) {
  render::Matrix r;
  const float s = std::sin(a), c = std::cos(a);
  r.m[1][1] = c;
  r.m[1][2] = s;
  r.m[2][1] = -s;
  r.m[2][2] = c;
  return r;
}
// D3DXMatrixRotationY.
inline render::Matrix rotation_y(float a) {
  render::Matrix r;
  const float s = std::sin(a), c = std::cos(a);
  r.m[0][0] = c;
  r.m[0][2] = -s;
  r.m[2][0] = s;
  r.m[2][2] = c;
  return r;
}
// set the translation row.
inline void set_translation(render::Matrix& m, const Vec3& t) {
  m.m[3][0] = t.x;
  m.m[3][1] = t.y;
  m.m[3][2] = t.z;
}

struct Quat {
  float x = 0, y = 0, z = 0, w = 1;
};
// rotation of `degrees` (an int in the original) about `axis`.
inline Quat quat_axis_degrees(const Vec3& axis, float degrees) {
  const double h = static_cast<double>(degrees) * 0.5 * 0.017453292519943295;
  const float s = static_cast<float>(std::sin(h));
  return {s * axis.x, s * axis.y, s * axis.z, static_cast<float>(std::cos(h))};
}
// rotation of a 16-bit binary angle (65536 = one turn) about `axis`; the half
// angle is (angle >> 1) * 2pi/65536.
inline Quat quat_axis_angle16(const Vec3& axis, std::uint16_t angle) {
  const double h = static_cast<double>(angle >> 1) * 9.587379924285257e-05;
  const float s = static_cast<float>(std::sin(h));
  return {s * axis.x, s * axis.y, s * axis.z, static_cast<float>(std::cos(h))};
}
// quaternion -> rotation matrix (D3DXMatrixRotationQuaternion).
inline render::Matrix quat_matrix(const Quat& q) {
  const float x2 = q.x + q.x, y2 = q.y + q.y, z2 = q.z + q.z;
  render::Matrix r;
  r.m[0][0] = 1.0f - (z2 * q.z + y2 * q.y);
  r.m[0][1] = y2 * q.x - z2 * q.w;
  r.m[0][2] = z2 * q.x + y2 * q.w;
  r.m[1][0] = y2 * q.x + z2 * q.w;
  r.m[1][1] = 1.0f - (z2 * q.z + x2 * q.x);
  r.m[1][2] = z2 * q.y - x2 * q.w;
  r.m[2][0] = z2 * q.x - y2 * q.w;
  r.m[2][1] = z2 * q.y + x2 * q.w;
  r.m[2][2] = 1.0f - (y2 * q.y + x2 * q.x);
  return r;
}

// MSVC ftol: truncation toward zero.
inline std::int32_t ftol(double v) { return static_cast<std::int32_t>(v); }

// A plane a*x + b*y + c*z + d (Le3D frustum planes, inside = positive).
struct Plane {
  float a = 0, b = 0, c = 0, d = 0;
  float distance(const Vec3& p) const { return a * p.x + b * p.y + c * p.z + d; }
};

}  // namespace fc::objects
