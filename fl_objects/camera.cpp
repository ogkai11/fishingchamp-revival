#include "fl_objects/camera.h"

#include <algorithm>
#include <cmath>

namespace fc::objects {

FLCamera::FLCamera() = default;

void FLCamera::set_projection(float fov) {
  fov_ = fov;
  znear_ = kNear;
  zfar_ = far_override_ > 0 ? far_override_ : kFar;
}

// the yaw that looks along `v` (dot with (0, 0, 1), acos; the sign comes
// from (0,0,1) x v . y = -v.x).
static float yaw_from(const Vec3& v) {
  return static_cast<float>(std::acos(std::clamp(static_cast<double>(v.z), -1.0, 1.0)));
}

void FLCamera::update(const Vec3& target, const Vec3& aux) {
  switch (mode_) {
    case 0:
      target_ = target;
      height0_ = kHeight0;
      set_projection(fov0_);
      break;
    case 1: {
      aux_dir_ = aux;
      target_ = target + aux_dir_ * aux1_;
      const float a = yaw_from(aux_dir_);
      yaw1_ = (-aux_dir_.x > 0.0f ? -a : a) + yaw1_base_;
      set_projection(fov1_);
      break;
    }
    case 2: {
      target_ = target;
      height2_ = kHeight2;
      const float a = yaw_from(aux);
      constexpr float kPi = 3.1415927f;
      yaw2_ = -aux.x > 0.0f ? kPi - a : a + kPi;
      set_projection(fov2_);
      break;
    }
    default:
      return;  // the original skips the projection and the view as well (view only)
  }
  compute_view();
}

void FLCamera::zoom(bool out) {
  auto step = [&](int& n) { n = std::clamp(n + (out ? 2 : -2), 0, 40); };
  switch (mode_) {
    case 0:
      step(zoom0_);
      fov0_ = 0.785f - static_cast<float>(zoom0_) * 0.009600001f;
      pitch0_ = 0.75f - static_cast<float>(zoom0_) * 0.0185f;
      set_projection(fov0_);
      break;
    case 1:
      step(zoom1_);
      fov1_ = 0.785f - static_cast<float>(zoom1_) * 0.008875f;
      pitch1_ = 0.825f - static_cast<float>(zoom1_) * 0.017625f;
      set_projection(fov1_);
      break;
    case 2: {
      step(zoom2_);
      const float n = static_cast<float>(zoom2_);
      fov2_ = 0.43f - n * 0.00050000026f;
      pitch2_ = 0.619f - n * 0.005500001f;
      dist2_ = 20.0f - n * 0.28075f;
      set_projection(fov2_);
      break;
    }
    default: break;
  }
  compute_view();
}

void FLCamera::rotate(float delta) {
  if (mode_ == 0) yaw0_ += delta;
  else if (mode_ == 1) {
    yaw1_base_ += delta;
    yaw1_ += delta;
  } else if (mode_ == 2) yaw2_ += delta;
  compute_view();
}

void FLCamera::follow(const Vec3& p) {
  const Vec3 delta = p - target_;
  target_ = p;
  eye_ = eye_ + delta;
}

void FLCamera::set_yaw(float y) {
  if (mode_ == 0) yaw0_ = y;
  else if (mode_ == 1) yaw1_ = y;
  else yaw2_ = y;
  compute_view();
}
void FLCamera::set_pitch(float p) {
  if (mode_ == 0) pitch0_ = p;
  else if (mode_ == 1) pitch1_ = p;
  else pitch2_ = p;
  compute_view();
}
void FLCamera::set_distance(float d) {
  if (mode_ == 0) dist0_ = d;
  else if (mode_ == 1) dist1_ = d;
  else dist2_ = d;
  compute_view();
}
float FLCamera::yaw() const { return mode_ == 0 ? yaw0_ : mode_ == 1 ? yaw1_ : yaw2_; }
float FLCamera::pitch() const { return mode_ == 0 ? pitch0_ : mode_ == 1 ? pitch1_ : pitch2_; }
float FLCamera::distance() const { return mode_ == 0 ? dist0_ : mode_ == 1 ? dist1_ : dist2_; }

void FLCamera::compute_view() {
  float pitch = 0, yaw = 0, dist = 0, height = 0;
  if (mode_ == 0) {
    pitch = pitch0_, yaw = yaw0_, dist = dist0_, height = height0_;
  } else if (mode_ == 1) {
    pitch = pitch1_, yaw = yaw1_, dist = dist1_, height = 0.0f;
  } else if (mode_ == 2) {
    pitch = pitch2_, yaw = yaw2_, dist = dist2_, height = height2_;
  }
  const render::Matrix m = rotation_x(pitch) * rotation_y(yaw);  // identity * RotX * RotY
  const Vec3 row2{m.m[2][0], m.m[2][1], m.m[2][2]};
  Vec3 aim = target_;
  aim.y += height + 0.0f;
  eye_ = aim - row2 * dist;
  dir_ = row2;
}

render::Matrix FLCamera::view() const {
  const Vec3 up{0, 1, 0};
  const Vec3 z = dir_;
  const Vec3 x = normalize(cross(up, z));
  const Vec3 y = normalize(cross(z, x));
  render::Matrix v;
  v.m[0][0] = x.x, v.m[0][1] = y.x, v.m[0][2] = z.x, v.m[0][3] = 0;
  v.m[1][0] = x.y, v.m[1][1] = y.y, v.m[1][2] = z.y, v.m[1][3] = 0;
  v.m[2][0] = x.z, v.m[2][1] = y.z, v.m[2][2] = z.z, v.m[2][3] = 0;
  v.m[3][0] = -dot(x, eye_), v.m[3][1] = -dot(y, eye_), v.m[3][2] = -dot(z, eye_), v.m[3][3] = 1;
  return v;
}

render::Matrix FLCamera::projection() const {
  const double half = static_cast<double>(fov_) * 0.5;
  const float cot = static_cast<float>(std::cos(half) / std::sin(half));
  const float q = zfar_ / (zfar_ - znear_);
  render::Matrix p;
  p.m[0][0] = cot * aspect_;
  p.m[1][1] = cot;
  p.m[2][2] = q;
  p.m[2][3] = 1.0f;
  p.m[3][2] = -(q * znear_);
  p.m[3][3] = 0.0f;
  return p;
}

std::array<Plane, 6> FLCamera::frustum() const {
  const render::Matrix c = view() * projection();
  auto col = [&](int i) { return std::array<float, 4>{c.m[0][i], c.m[1][i], c.m[2][i], c.m[3][i]}; };
  const auto c0 = col(0), c1 = col(1), c2 = col(2), c3 = col(3);
  auto mk = [](const std::array<float, 4>& a, const std::array<float, 4>& b, float s) {
    Plane p{a[0] + s * b[0], a[1] + s * b[1], a[2] + s * b[2], a[3] + s * b[3]};
    const float l = std::sqrt(p.a * p.a + p.b * p.b + p.c * p.c);
    if (l > 0) p = {p.a / l, p.b / l, p.c / l, p.d / l};
    return p;
  };
  return {mk(c3, c0, 1), mk(c3, c0, -1), mk(c3, c1, 1), mk(c3, c1, -1), mk(c2, c2, 0), mk(c3, c2, -1)};
}

}  // namespace fc::objects
