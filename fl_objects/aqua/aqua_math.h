// The engine math the aquarium fish use (statically linked engine code).
//
// FLAquaFish (FL_OBJECTS\Aquarium\FLAquaFish.cpp) calls a small set of vector, matrix,
// quaternion, Bezier and intersection helpers of the engine. They are ported here one by one
// with their address, so the fish code can be a line-by-line port.
//
// Conventions of the original (proven from the code at the addresses):
//   * Matrices are D3D-style row-major 4x4 floats (16 floats + a dirty flag that the
//     port does not need). Row 0 is the "right" axis, row 1 "up", row 2 "forward" (the fish
//     swims along +row 2), row 3 the translation. Points are row vectors: p' = p * M.
//   * Every result is stored as a 32-bit float. The original computes on the x87 stack; under
//     Direct3D 9 the x87 runs in 24-bit (single) precision, so float arithmetic is the closest
//     match (ASSUMPTION A-L1-03).
#pragma once

#include <array>
#include <cstdint>

namespace fc::aqua {

struct Vec3 {
  float x = 0.0f, y = 0.0f, z = 0.0f;
};

// a + b.
Vec3 add(const Vec3& a, const Vec3& b);
// a - b.
Vec3 sub(const Vec3& a, const Vec3& b);
// (s, v) / (v, s): v * s.
Vec3 scale(const Vec3& v, float s);
Vec3 neg(const Vec3& v);
// a x b.
Vec3 cross(const Vec3& a, const Vec3& b);
float length(const Vec3& v);
float length_sq(const Vec3& v);
// divides by |v| only when |v| > 0; a zero vector stays zero.
Vec3 normalize(const Vec3& v);
// a - b|.
float distance(const Vec3& a, const Vec3& b);

// Plane a*x + b*y + c*z + d = 0 (16 bytes, LePlane).
struct Plane {
  float a = 0.0f, b = 0.0f, c = 0.0f, d = 0.0f;
  // The wall check evaluates z*c + x*a + y*b + d in this order.
  float distance(const Vec3& p) const { return p.z * c + p.x * a + p.y * b + d; }
};
// n = normalize((p2 - p1) x (p3 - p1)), d = -(n. p1).
Plane plane_from_points(const Vec3& p1, const Vec3& p2, const Vec3& p3);

struct Quat {
  float x = 0.0f, y = 0.0f, z = 0.0f, w = 1.0f;
};
// (axis * sin(angle/2), cos(angle/2)) for an angle in radians.
Quat quat_axis_angle(const Vec3& axis, float angle);
// the same for a 16-bit angle (65536 = one turn): half = (a >> 1) * 2pi/65536.
Quat quat_axis_angle_u16(const Vec3& axis, std::uint16_t angle);

struct Mat4 {
  std::array<float, 16> m{};  // row-major

  // constructor: all zero (not identity).
  static Mat4 zero() { return Mat4{}; }
  static Mat4 identity();
  // identity with the diagonal (sx, sy, sz).
  static Mat4 scaling(float sx, float sy, float sz);
  // rotation matrix of a quaternion. The engine writes m01 = xy - wz (the
  // transpose of D3DXMatrixRotationQuaternion), kept as is.
  static Mat4 from_quat(const Quat& q);

  Vec3 right() const { return {m[0], m[1], m[2]}; }
  Vec3 up() const { return {m[4], m[5], m[6]}; }
  Vec3 forward() const { return {m[8], m[9], m[10]}; }
  Vec3 translation() const { return {m[12], m[13], m[14]}; }
  void set_right(const Vec3& v) { m[0] = v.x, m[1] = v.y, m[2] = v.z, m[3] = 0.0f; }
  void set_up(const Vec3& v) { m[4] = v.x, m[5] = v.y, m[6] = v.z, m[7] = 0.0f; }
  void set_forward(const Vec3& v) { m[8] = v.x, m[9] = v.y, m[10] = v.z, m[11] = 0.0f; }
  void set_translation(const Vec3& v) { m[12] = v.x, m[13] = v.y, m[14] = v.z; }

  // this = this * RotationY(angle) (radians, D3DX layout).
  void post_rotate_y(float angle);
  // this = this * RotationX(degrees * pi/180) (D3DX layout).
  void post_rotate_x_degrees(int degrees);
  // (axis = row 0), (row 1), (row 2): rotates the frame about
  // one of its own axes. R = from_quat(quat_axis_angle(axis, -angle)) (identity when angle is
  // 0); forward' = normalize(forward * R); right = normalize((up * R) x forward');
  // up = normalize(forward' x right). The translation is kept.
  void rotate_about_own_axis(int axis_row, float angle);
};

Mat4 mul(const Mat4& a, const Mat4& b);
// the point v * M (with the translation row).
Vec3 transform_coord(const Vec3& v, const Mat4& m);

// point of the Bezier curve of degree n (control points P[0..n]) at t:
// sum C(n,i) (1-t)^(n-i) t^i P[i] (binomials from integer factorials).
Vec3 bezier_point(const Vec3* control, float t, int degree);
// normalized tangent of the cubic Bezier at t:
// P0*(-3+6t-3t^2) + P1*(3-12t+9t^2) + P2*(6t-9t^2) + P3*(3t^2), summed in that order.
Vec3 bezier_tangent(const Vec3* control, float t);

// the ray origin + u*dir (u >= 0) against the segment a..b in the XZ plane.
// On a hit, writes the point a + (b-a)*s (exactly a when s == 0, b when s == 1) and s.
bool ray_segment_xz(const Vec3& origin, const Vec3& dir, const Vec3& a, const Vec3& b, Vec3* hit,
                    float* s_out);
// the ray against a plane. Returns -1 when dir is parallel (nothing written),
// otherwise writes origin + dir*t and returns 0 when t < 0, 1 when t >= 0.
int ray_plane(const Vec3& origin, const Vec3& dir, const Plane& plane, Vec3* hit, float* t_out);
// side of point c relative to the ray (a, dir) in XZ:
// v = (c.x-a.x)*dir.z - (c.z-a.z)*dir.x; 1 when v > 1e-4, -1 when v < -1e-4, else 0.
int side_of_ray_xz(const Vec3& a, const Vec3& dir, const Vec3& c);

// World AABB {min, max} of the 8 local box corners transformed by m.
struct Aabb {
  Vec3 min, max;
};
Aabb transformed_aabb(const std::array<Vec3, 8>& corners, const Mat4& m);
// The 8 corners of a local box (the model's bound box, of the bound object).
std::array<Vec3, 8> box_corners(const Vec3& lo, const Vec3& hi);

}  // namespace fc::aqua
