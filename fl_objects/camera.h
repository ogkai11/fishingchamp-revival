// FLCamera (FL_OBJECTS, ctor) on top of the Le3D camera (LeCamera, ctor):
// the third-person camera of the main game. Phase R3.
//
// Three presets, one per mode (SetMode):
//
//   mode FOV (rad) distance pitch (rad) aim height yaw source update target
//   0 0.785 10.2 0.75 1.75 (rotate) the avatar position
//   1 0.785 15.8 0.825 0 avatar + aux * 5.3, yaw from aux
//   2 0.43 20.0 0.619 0.85 avatar, yaw from aux
//
// (R02 §5.7 calls them "walk", "cast" and "fight"; the names are a guess, the numbers are not.)
// Each update sets the projection (FOV of the mode, near 0.1, far 100: pushes
// 0x42C80000) and computes the view
//   M = RotationX(pitch) * RotationY(yaw) (multiplied)
//   dir = row 2 of M = (cos p sin y, -sin p, cos p cos y)
//   aim = target + (0, height, 0)
//   eye = aim - dir * distance -> Le3D camera
//   look direction = dir -> Le3D camera
// The view matrix is a look-along-direction matrix with up (0, 1, 0), the projection
// D3DXMatrixPerspectiveFovLH-equivalent with aspect = height / width
// Zoom steps a counter 0..40 by 2 and narrows FOV and pitch (mode 0/1) or FOV,
// pitch and distance (mode 2).
#pragma once

#include <array>

#include "engine/render/ffp_state.h"
#include "fl_objects/le3d_math.h"

namespace fc::objects {

class FLCamera {
 public:
  // (presets) + (Le3D camera: eye (500, 10, 300), FOV pi/4, near 0.1,
  // far 150 until the first update).
  FLCamera();

  void set_mode(int mode) { mode_ = mode; }
  int mode() const { return mode_; }

  // follow `target` (the avatar). `aux` is the mode 1 offset direction
  // or the mode 2 look point; it also sets the yaw of modes 1 and 2.
  void update(const Vec3& target, const Vec3& aux = {});
  // zoom step (out = true: counter += 2, up to 40).
  void zoom(bool out);
  // add to the yaw of the current mode (mouse drag), then recompute the view.
  void rotate(float delta);
  // (G3, the walking avatar): move the target to `p` and the Le3D eye by the same
  // offset; the view direction is kept.
  void follow(const Vec3& p);

  // Direct access for tools (fc_viewer --cam): yaw/pitch/distance/height of the current mode.
  void set_yaw(float yaw);
  void set_pitch(float pitch);
  void set_distance(float d);
  float yaw() const;
  float pitch() const;
  float distance() const;
  // the mode-0 zoom step 0..40 (L6c: the local name tag).
  int zoom0_step() const { return zoom0_; }

  void set_aspect(float height_over_width) { aspect_ = height_over_width; }
  // argument overrides (tools only).
  void set_far(float zf) { far_override_ = zf; }

  const Vec3& eye() const { return eye_; }        // Le3D
  const Vec3& dir() const { return dir_; }        // Le3D
  const Vec3& target() const { return target_; }  // FLCamera
  float fov() const { return fov_; }              // Le3D
  float znear() const { return znear_; }
  float zfar() const { return zfar_; }

  render::Matrix view() const;
  render::Matrix projection() const;
  // The 6 frustum planes of view * projection (left, right, bottom, top, near, far), inside >= 0
  // (Le3D keeps them; we derive them from the matrices).
  std::array<Plane, 6> frustum() const;

  // Preset values, exposed for tests.
  static constexpr float kFov0 = 0.785f, kDist0 = 10.2f, kPitch0 = 0.75f, kHeight0 = 1.75f;
  static constexpr float kFov1 = 0.785f, kDist1 = 15.8f, kPitch1 = 0.825f, kAux1 = 5.3f;
  static constexpr float kFov2 = 0.43f, kDist2 = 20.0f, kPitch2 = 0.619f, kHeight2 = 0.85f;
  static constexpr float kNear = 0.1f;   // 0x3DCCCCCD
  static constexpr float kFar = 100.0f;  // 0x42C80000

 private:
  void compute_view();
  void set_projection(float fov);

  int mode_ = 0;
  int zoom0_ = 0;
  float fov0_ = kFov0, dist0_ = kDist0, pitch0_ = kPitch0, yaw0_ = 0, height0_ = 0;
  int zoom1_ = 0;
  float fov1_ = kFov1, dist1_ = kDist1, pitch1_ = kPitch1, yaw1_base_ = 0, yaw1_ = 0;
  float aux1_ = kAux1;
  Vec3 aux_dir_;
  int zoom2_ = 0;
  float fov2_ = kFov2, dist2_ = kDist2, pitch2_ = kPitch2, yaw2_ = 0, height2_ = 0;

  Vec3 target_;
  Vec3 eye_{500.0f, 10.0f, 300.0f};
  Vec3 dir_{0, 0, 1};
  float fov_ = 0.7853982f, znear_ = 0.1f, zfar_ = 150.0f;
  float aspect_ = 0.75f;
  float far_override_ = 0;
};

}  // namespace fc::objects
