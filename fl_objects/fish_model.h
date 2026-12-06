// FIX3: FLFish's model (avatar, FLFish) - the caught fish in the avatar's raised hand
// while the S8 lift clips play (oracle_pangaea_result.png).
//
// Original (FishingChamp.exe, FL_OBJECTS\FLFish.cpp; docs/fishing.md "FIX3"):
//   FLFish's three states (ctor): 0 idle (enter), 1 hooked
//   the swim of G4c - it never loads the model, so the original
//   draws NO fish while it fights, 2 lifted (enter, update).
//   S8 enter: per size group (1..5) the avatar's lift clip 0x1E/0x20/0x22/0x24 and
//             the hold data: groups 1..3 direction = -(avatar world row 2); groups 4/5
//             2 and of the seated matrix. Then the rod
//             model, FLFish (state 2).
//   "Models\Fishes\" ("Fishes\") + FISH (the mesh
//             "F000400_H.i3d") when; failure logs "%s - Load Fish FAILED!".
//             of the node "dummy01" (_stricmp); * 0.01 (fish 0x44 in
//             state 7: * 0.04); clip by group: 1 "001", 2/3 "002", 4/5 "003" (fish 0x5E
//             "004"), looping (clip); for group 1, for groups 4/5 0.3 x
//             the x extent of the model box scaled.
//   per frame while seated, before FLFish's update: a loaded model and a lift group
//             (avatar) of 1..3 -> of the bag matrix.
//   state 2 update: clip += dt * 30 and the clip ended ->
//             unload, state 0.
//   the hold matrix (fish_hold_matrix below), then world = Scale x M on the model.
//   render (in the seated late pass, after the CKWAVE ring): model
//             +4, then the FGTWAVE rings, then the FIGHTPTC burst.
//   S8 exit: fish 0x5E -> (clip "005" plays to its end); others
//             -> unload + state 0; the rod; fish id -1.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "engine/render/model.h"
#include "fl_objects/aqua/aqua_math.h"

struct ID3D11Device;

namespace fc::data {
struct FishRecord;
}

namespace fc::objects {

class AvatarModelMng;

inline constexpr const char* kFishModelDir = "Models\\Fishes\\";
inline constexpr float kFishModelScale = 0.01f;
inline constexpr float kFishModelScale44 = 0.04f;     // (fish 0x44 in state 7)
inline constexpr float kFishLiftGroup1 = 0.05f;
inline constexpr float kFishLiftBoxFactor = 0.3f;
inline constexpr float kFishHoldRoll1 = 4.712389f;    // 0x4096CBE4 (3 pi / 2)
inline constexpr float kFishHoldHalfPi = 1.5707964f;  // 0x3FC90FDB
inline constexpr float kFishHoldDist4 = 0.9f;         // 0x3F666666
inline constexpr float kFishHoldDist5 = 3.0f;         // 0x40400000
inline constexpr int kFishSpecialClip = 0x5E;         // fish 94 ("004", then "005")
inline constexpr int kFishScale44 = 0x44;

// the model scale.
float fish_model_scale(int fish_id, float size, bool main_game);
// the looping clip of a lift group (nullptr for other groups: no clip set).
const char* fish_hold_clip(int group, int fish_id);

// The inputs.
struct FishHold {
  int group = 0;
  aqua::Vec3 dir;
  aqua::Vec3 pos;
  float scale = 0.0f;
  float lift = 0.0f;
  aqua::Vec3 dummy;             // groups 2/3: translation of node in the model
};
// M = identity; a = acos(dot((0,0,1), dir)); s = dir.x;
//   group 1:   yaw about M's row 1 by +a (s > 0) / -a (s < 0) / none; roll about row 2 by 3pi/2;
//              y + 0x7C
//   group 2/3: the same yaw; pitch about row 0 by pi/2; - (0, -dummy.z * scale, 0)
//   group 4:   yaw by a + pi/2 (s > 0) / pi/2 - a (s < 0); roll about row 2 by pi/2;
//              (-normalize(dir)) * 0.9, y + 0x7C
//   group 5: the yaw of group 4; + (-normalize(dir)) * 3
//   M.translation = pos; result = Scale(scale) x M. Other groups: the log line 0x34C and M with
//   only the translation (the stack's zero vector: the port uses (0, 0, 0)).
aqua::Mat4 fish_hold_matrix(const FishHold& h, bool* bad_group = nullptr);

// The model of FLFish and its state-2 data.
class FishModel {
 public:
  // (with). `main_game` = FLApp state 7. Logs like the original on failure.
  bool load(AvatarModelMng& models, ID3D11Device* device, const data::FishRecord* rec, int fish_id, float size,
            int group, bool main_game);
  void unload();
  bool loaded() const { return model_ != nullptr; }
  render::ModelInstance* model() const { return model_.get(); }

  // hold data.
  void set_dir(const aqua::Vec3& d) { hold_.dir = d; }
  void set_pos(const aqua::Vec3& p) { hold_.pos = p; }
  const FishHold& hold() const { return hold_; }
  int dummy_node() const { return dummy_node_; }

  // on -> clip "005".
  void set_play_once(bool on);
  bool play_once() const { return play_once_; }

  // Returns false when the play-once clip ended and the model was unloaded.
  bool update(float dt);
  void draw(render::FfpDevice& dev) const;

  int updates() const { return updates_; }
  int draws() const { return draws_; }  // frames the model was drawn (probes)
  const render::Matrix& world() const { return world_; }

 private:
  std::unique_ptr<render::ModelInstance> model_;
  FishHold hold_;
  int dummy_node_ = 0;
  bool play_once_ = false;
  int fish_id_ = -1;
  int updates_ = 0;
  mutable int draws_ = 0;
  render::Matrix world_;
};

}  // namespace fc::objects
