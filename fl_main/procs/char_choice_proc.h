// State 4 procedure. Character select/create (phase G2). Init, Update.
//
// ctor (0x158 bytes), (+4 Init, +8 Render
// Release Update).
//
// The proc owns one preview avatar per playable CHARACTER row (6 pointers
// builds an FLBasicBaseAvatar for every row whose flag is set), dressed with
// that character slot's equipment (slot index = avatar index, A-W2-08). The select
// screen shows the avatar of the selected character at (-0.6, -0.6, 0)
// the create screen the picked one at (1.4, -0.5, 0.4). The camera sits at
// (0, 0.8, -6) looking down +Z, FOV pi/4, near 0.1, far 150
// ambient 0.7 and one directional light (0, -1, 1).
// Rotation: 1/2 = +/-0.03 rad per frame, 3/4 = +/-0.06, 0 none;
// sets it to 2 on every mode switch, so the preview turns slowly by itself.
#pragma once

#include <array>
#include <memory>

#include "engine/render/ffp_state.h"
#include "fl_main/procs/proc.h"

namespace fc::objects {
class AvatarModelMng;
class BaseAvatar;
}  // namespace fc::objects
namespace fc::net {
struct GameGlobals;
}

namespace fc {

class FrontEnd;

class CharChoiceProc final : public Proc {
 public:
  CharChoiceProc();
  // `models` (the avatar model manager) and `globals` may be null: then the
  // proc runs without preview avatars (tests, --no-ui).
  CharChoiceProc(FrontEnd* front, objects::AvatarModelMng* models, const net::GameGlobals* globals);
  ~CharChoiceProc() override;
  const char* name() const override { return "CharChoiceProc"; }
  bool init() override;
  void update(float dt) override;
  void render(render::FfpDevice& device) override;
  void release() override;

  // the avatar to show (select mode: position only; create mode: too).
  void select(int avatar);
  // (0xFF = none).
  int selected() const { return selected_; }
  void set_rotation(int mode) { rotation_ = mode; }
  int rotation() const { return rotation_; }
  // 0 select screen, 1 create screen.
  void set_mode(int mode);
  int mode() const { return mode_; }
  // dress avatar `slot` with that character's equipment.
  void dress(int slot);

  // For tests and the scenario probes.
  const objects::BaseAvatar* avatar(int i) const;
  float yaw(int i) const { return yaw_[static_cast<std::size_t>(i)]; }
  // The view and projection the render uses.
  static render::Matrix view_matrix();
  static render::Matrix projection_matrix(float aspect);

  static constexpr float kSelectPos[3] = {-0.6f, -0.6f, 0.0f};
  static constexpr float kCreatePos[3] = {1.4f, -0.5f, 0.4f};

 private:
  bool build_avatars();
  void place(int i, const float pos[3]);
  void rotate(float frames, float step);
  int shown() const;                      // the avatar Render draws

  FrontEnd* front_ = nullptr;
  objects::AvatarModelMng* models_ = nullptr;
  const net::GameGlobals* g_ = nullptr;
  std::array<std::unique_ptr<objects::BaseAvatar>, 6> avatars_;
  std::array<float, 6> yaw_{};       // the rotation part of each avatar's world
  std::array<const float*, 6> pos_{};
  int rotation_ = 0;
  int selected_ = 0xFF;
  int mode_ = 0;
};

}  // namespace fc
