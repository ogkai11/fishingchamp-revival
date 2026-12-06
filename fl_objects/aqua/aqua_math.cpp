#include "fl_objects/aqua/aqua_math.h"

#include <cmath>

namespace fc::aqua {

Vec3 add(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 sub(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 scale(const Vec3& v, float s) { return {s * v.x, s * v.y, s * v.z}; }
Vec3 neg(const Vec3& v) { return {-v.x, -v.y, -v.z}; }

// x = a.y*b.z - a.z*b.y, y = a.z*b.x - b.z*a.x, z = a.x*b.y - a.y*b.x.
Vec3 cross(const Vec3& a, const Vec3& b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - b.z * a.x, a.x * b.y - a.y * b.x};
}

// sqrt(x*x + y*y + z*z).
float length(const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
float length_sq(const Vec3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }

// if (len > 0) v /= len (divides each component).
Vec3 normalize(const Vec3& v) {
  const float len = length(v);
  if (!(len > 0.0f)) return v;
  return {v.x / len, v.y / len, v.z / len};
}

float distance(const Vec3& a, const Vec3& b) { return length(sub(a, b)); }

// (through, which passes the three points in the same order).
Plane plane_from_points(const Vec3& p1, const Vec3& p2, const Vec3& p3) {
  const Vec3 e1 = sub(p2, p1);
  const Vec3 e2 = sub(p3, p1);
  const Vec3 n = normalize(cross(e1, e2));
  Plane p;
  p.a = n.x;
  p.b = n.y;
  p.c = n.z;
  p.d = -((p1.z * n.z + p1.y * n.y) + p1.x * n.x);
  return p;
}

Quat quat_axis_angle(const Vec3& axis, float angle) {
  const float half = angle * 0.5f;
  const float s = std::sin(half);
  return {s * axis.x, s * axis.y, s * axis.z, std::cos(half)};
}

Quat quat_axis_angle_u16(const Vec3& axis, std::uint16_t angle) {
  constexpr double kUnit = 9.587379924285257e-05;
  const float half = static_cast<float>(static_cast<double>(angle >> 1) * kUnit);
  const float s = std::sin(half);
  return {s * axis.x, s * axis.y, s * axis.z, std::cos(half)};
}

Mat4 Mat4::identity() {
  Mat4 r;
  r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1.0f;
  return r;
}

Mat4 Mat4::scaling(float sx, float sy, float sz) {
  Mat4 r = identity();
  r.m[0] = sx;
  r.m[5] = sy;
  r.m[10] = sz;
  return r;
}

// (stores read from the code: m01 = xy - wz, m02 = xz + wy, m10 = xy + wz, ...).
Mat4 Mat4::from_quat(const Quat& q) {
  const float x2 = q.x + q.x, y2 = q.y + q.y, z2 = q.z + q.z;
  const float wx = x2 * q.w, wy = y2 * q.w, wz = z2 * q.w;
  const float xx = x2 * q.x, xy = y2 * q.x, xz = z2 * q.x;
  const float yy = y2 * q.y, yz = z2 * q.y, zz = z2 * q.z;
  Mat4 r;
  r.m[0] = 1.0f - (zz + yy);
  r.m[1] = xy - wz;
  r.m[2] = xz + wy;
  r.m[4] = xy + wz;
  r.m[5] = 1.0f - (zz + xx);
  r.m[6] = yz - wx;
  r.m[8] = xz - wy;
  r.m[9] = yz + wx;
  r.m[10] = 1.0f - (yy + xx);
  r.m[15] = 1.0f;
  return r;
}

// out = a * b (row-major, row vectors).
Mat4 mul(const Mat4& a, const Mat4& b) {
  Mat4 r;
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) {
      r.m[i * 4 + j] = a.m[i * 4 + 0] * b.m[0 * 4 + j] + a.m[i * 4 + 1] * b.m[1 * 4 + j] +
                       a.m[i * 4 + 2] * b.m[2 * 4 + j] + a.m[i * 4 + 3] * b.m[3 * 4 + j];
    }
  }
  return r;
}

Vec3 transform_coord(const Vec3& v, const Mat4& m) {
  return {m.m[8] * v.z + m.m[0] * v.x + m.m[4] * v.y + m.m[12],
          m.m[9] * v.z + m.m[1] * v.x + m.m[5] * v.y + m.m[13],
          m.m[10] * v.z + m.m[2] * v.x + m.m[6] * v.y + m.m[14]};
}

// R = identity, R[0] = cos, R[2] = -sin, R[8] = sin, R[10] = cos; this *= R
void Mat4::post_rotate_y(float angle) {
  Mat4 r = identity();
  const float s = std::sin(angle), c = std::cos(angle);
  r.m[0] = c;
  r.m[2] = -s;
  r.m[8] = s;
  r.m[10] = c;
  *this = mul(*this, r);
}

// angle = degrees * qword (pi/180); R[5] = cos, R[6] = sin,
// R[9] = -sin, R[10] = cos; this *= R.
void Mat4::post_rotate_x_degrees(int degrees) {
  constexpr double kDegToRad = 0.017453292519943295;
  const double a = static_cast<double>(degrees) * kDegToRad;
  Mat4 r = identity();
  const float s = static_cast<float>(std::sin(a)), c = static_cast<float>(std::cos(a));
  r.m[5] = c;
  r.m[6] = s;
  r.m[9] = -s;
  r.m[10] = c;
  *this = mul(*this, r);
}

// (one body, the axis row differs).
void Mat4::rotate_about_own_axis(int axis_row, float angle) {
  Mat4 r = identity();
  if (angle != 0.0f) {  // skips the quaternion when equal
    const Vec3 axis{m[axis_row * 4 + 0], m[axis_row * 4 + 1], m[axis_row * 4 + 2]};
    r = from_quat(quat_axis_angle(axis, -angle));
  }
  const Vec3 fwd = normalize(transform_coord(forward(), r));
  set_forward(fwd);
  const Vec3 up_r = transform_coord(up(), r);
  const Vec3 rgt = normalize(cross(up_r, fwd));
  set_right(rgt);
  set_up(normalize(cross(fwd, rgt)));
}

namespace {
// n! (1 for 0).
int factorial(int n) {
  int r = 1;
  for (int i = 1; i <= n; ++i) r *= i;
  return r;
}
// n! / ((n-i)! * i!).
int binomial(int n, int i) { return factorial(n) / (factorial(n - i) * factorial(i)); }
}  // namespace

// The weight is computed on the x87 stack (pow) and stored as a float.
Vec3 bezier_point(const Vec3* control, float t, int degree) {
  Vec3 out;
  if (degree < 0) return out;
  const float s = 1.0f - t;
  for (int i = 0; i <= degree; ++i) {
    const double w = static_cast<double>(binomial(degree, i)) * std::pow(static_cast<double>(s), degree - i) *
                     std::pow(static_cast<double>(t), i);
    const Vec3 term = scale(control[i], static_cast<float>(w));
    out = add(out, term);
  }
  return out;
}

// (constants 3.0, 6.0, 9.0, 12.0).
Vec3 bezier_tangent(const Vec3* control, float t) {
  const float t2 = t * t;
  const float a = t2 * 3.0f;  // 3t^2
  const float b = t * 6.0f;   // 6t
  const float c = t2 * 9.0f;  // 9t^2
  const Vec3 t3 = scale(control[3], a);
  const Vec3 t2v = scale(control[2], b - c);
  const Vec3 t1 = scale(control[1], (3.0f - t * 12.0f) + c);
  const Vec3 t0 = scale(control[0], (b - 3.0f) - a);
  return normalize(add(add(add(t0, t1), t2v), t3));
}

bool ray_segment_xz(const Vec3& origin, const Vec3& dir, const Vec3& a, const Vec3& b, Vec3* hit,
                    float* s_out) {
  const Vec3 v = sub(b, a);
  const float den = v.x * dir.z - v.z * dir.x;
  if (den == 0.0f) return false;
  const Vec3 w = sub(a, origin);
  const float s = (w.z * dir.x - w.x * dir.z) / den;
  const float u = (w.z * v.x - w.x * v.z) / den;
  if (u < 0.0f) return false;
  if (s < 0.0f) return false;
  if (s > 1.0f) return false;
  Vec3 p;
  if (s == 0.0f) {
    p = a;
  } else if (s == 1.0f) {
    p = b;
  } else {
    p = add(a, scale(v, s));
  }
  if (hit) *hit = p;
  if (s_out) *s_out = s;
  return true;
}

int ray_plane(const Vec3& origin, const Vec3& dir, const Plane& plane, Vec3* hit, float* t_out) {
  const float den = dir.z * plane.c + dir.y * plane.b + dir.x * plane.a;
  if (den == 0.0f) return -1;
  const float dot = origin.z * plane.c + origin.y * plane.b + origin.x * plane.a;
  const float t = (-plane.d - dot) / den;
  if (hit) *hit = add(origin, scale(dir, t));
  if (t_out) *t_out = t;
  return t < 0.0f ? 0 : 1;
}

// (thresholds 1e-4 and -1e-4).
int side_of_ray_xz(const Vec3& a, const Vec3& dir, const Vec3& c) {
  const float v = (c.x - a.x) * dir.z - (c.z - a.z) * dir.x;
  if (v > 9.999999747378752e-05f) return 1;
  if (v < -9.999999747378752e-05f) return -1;
  return 0;
}

Aabb transformed_aabb(const std::array<Vec3, 8>& corners, const Mat4& m) {
  std::array<Vec3, 8> t{};
  for (std::size_t i = 0; i < 8; ++i) t[i] = transform_coord(corners[i], m);
  Aabb box{t[0], t[0]};
  for (std::size_t i = 1; i < 8; ++i) {
    if (!(box.min.x <= t[i].x)) box.min.x = t[i].x;
    if (box.max.x < t[i].x) box.max.x = t[i].x;
    if (!(box.min.y <= t[i].y)) box.min.y = t[i].y;
    if (box.max.y < t[i].y) box.max.y = t[i].y;
    if (!(box.min.z <= t[i].z)) box.min.z = t[i].z;
    if (box.max.z < t[i].z) box.max.z = t[i].z;
  }
  return box;
}

std::array<Vec3, 8> box_corners(const Vec3& lo, const Vec3& hi) {
  return {Vec3{lo.x, lo.y, lo.z}, Vec3{hi.x, lo.y, lo.z}, Vec3{lo.x, hi.y, lo.z}, Vec3{hi.x, hi.y, lo.z},
          Vec3{lo.x, lo.y, hi.z}, Vec3{hi.x, lo.y, hi.z}, Vec3{lo.x, hi.y, hi.z}, Vec3{hi.x, hi.y, hi.z}};
}

}  // namespace fc::aqua
