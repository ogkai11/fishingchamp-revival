// An avatar's look: body + clothing parts, the hair/glasses/bag/rod attached to the body's dummy
// nodes, and the animation set. Port of FLBasicBaseAvatar FL_OBJECTS\FLBasicBaseAvatar.cpp,
// whose layout is the shared base of every
// avatar (Animate, Render), plus the in-game rod of
// FLBaseAvatar behind fishing_mode (the original's).
//
// Assembly (what the original does, by address):
//   init body = a copy of the character's body model; find the
//                       dummies Dum_Hair, Dum_Glasses, Dum_Bag, Dum_Rod in its node table
//                       (_stricmp; all four must exist); SetAnimation(0 = "FB000", loop).
//   wear category 1..5 without an item use the CHARACTER defaults (head, top,
//        bottom, gloves, shoes); 1 hair (its own model at Dum_Hair),
//                       2..5 clothes (the part's mesh nodes replace the body's mesh
//                       nodes of the same name, skin remapped by bone name),
//                       6 glasses (Item\SunGlasses), 7 bag (Item\Bag),
//                       8 rod (ITEM model = the C0x_FS### rod in hand; in fishing
//                       mode also loads the ITEM s9c = C0x_FL### rod that plays the
//                       C0x_FB000 clips).
//   animate frames = seconds * 30 (the caller multiplies); if the body
//                       clip has stopped -> SetAnimation(SM000, loop); body advances; every
//                       attachment's world = node matrix(dummy) * avatar world.
//   render body, head, bag, glasses, rod.
#pragma once

#include <memory>
#include <string>

#include "engine/render/ffp_state.h"
#include "engine/render/model.h"
#include "fl_objects/avatar_model_mng.h"

namespace fc::objects {

class BaseAvatar {
 public:
  using InstancePtr = AvatarModelMng::InstancePtr;

  // `char_idx` is the CHARACTER row (0 = C01).
  // when `body_file` is given: the body is loaded from
  // Models\Character\<code>\<body_file> instead (the shop preview uses "C%02d_0002.i3d",
  // the body that carries the SM000..SM003 idle clips).
  bool init(AvatarModelMng& mng, int char_idx, std::string& error, const std::string& body_file = {});

  // wear `item_index` (row of ITEM.FOB) in `category`, or the default when
  // item_index < 0 (categories 1..5) / take it off (6..8).
  bool wear(int category, int item_index, std::string& error);
  // Wears the 5 CHARACTER defaults (hair, coat, pants, gloves, shoes): all 6 parts of a fresh
  // character (the body file supplies the face).
  bool wear_defaults(std::string& error);

  // (FLBaseAvatar SetAnimation): table name -> body, head and rod clips.
  bool set_animation(int anim_index, bool loop);
  // (FLBasicBaseAvatar): same, but refuses while a non-idle clip still plays.
  bool set_animation_guarded(int anim_index, bool loop);
  int animation() const { return anim_index_; }

  // (argument in frames).
  void animate(float frames);
  // G3: the in-game avatar animates through FLBaseAvatar, which has no SM000
  // fallback when a clip stops (the FSM picks the next clip itself). Default.
  void set_idle_fallback(bool on) { idle_fallback_ = on; }
  void animate_seconds(float seconds) { animate(seconds * assets::i3d::kFramesPerSecond); }
  // The body in its bind pose with every attachment placed on it (viewers).
  void apply_bind_pose();

  void draw(render::FfpDevice& dev) const;
  // World bounds of everything draw() shows (viewer framing, tests).
  render::Bounds bounds() const;

  void set_world(const render::Matrix& world) { world_ = world; }
  const render::Matrix& world() const { return world_; }
  // (FLBaseAvatar: fishing / casting mode). Off: the rod in hand is the static FS
  // model and the bag is shown; on: the animated FL rod, bag hidden.
  void set_fishing_mode(bool on);
  bool fishing_mode() const { return fishing_mode_; }

  int char_idx() const { return char_idx_; }
  render::ModelInstance* body() const { return body_.get(); }
  render::ModelInstance* head() const { return head_.get(); }
  render::ModelInstance* glasses() const { return glasses_.get(); }
  render::ModelInstance* bag() const { return bag_.get(); }
  render::ModelInstance* rod() const;  // the rod model currently shown (container +4)
  // The resource each clothing category (2..5) was last worn from (nullptr when none).
  const render::ModelResource* part_resource(int category) const;

  // Dummy node ids (Dum_Hair, Dum_Glasses, Dum_Bag, Dum_Rod).
  enum Dummy { kDumHair = 0, kDumGlasses = 1, kDumBag = 2, kDumRod = 3 };
  int dummy(Dummy d) const { return dummies_[d]; }

  // ---- G4a: the in-game FLBaseAvatar placement.
  // While the cork has landed the bag and rod matrices use the cast
  // world instead of the avatar world: the PB001/PA00x clips are authored in that frame.
  // nullptr = the avatar world (the default). The pointer must stay valid until reset.
  void set_cast_world(const render::Matrix* m) { cast_world_ = m; }
  // as placed by the last animate(): node(Dum_Bag) x W, node(Dum_Rod) x W.
  const render::Matrix& bag_matrix() const { return bag_m_; }
  const render::Matrix& rod_matrix() const { return rod_m_; }
  // The animated FL rod (container) and its dummies (_stricmp over the
  // FL rod's nodes: "Dum_rod_01" -> +8 (tip), "Dum_bait", "Dum_cork"); -1 = none.
  render::ModelInstance* rod_fl() const { return rod_fl_.get(); }
  enum RodDummy { kRodTip = 0, kRodBait = 1, kRodCork = 2 };
  int rod_dummy(RodDummy d) const { return rod_dummies_[d]; }

 private:
  bool wear_hair(bool equip, int item_index, std::string& error);
  bool wear_part(int category, const std::string& file, std::string& error);
  bool wear_glasses(bool equip, const std::string& file, std::string& error);
  bool wear_bag(bool equip, const std::string& file, std::string& error);
  bool wear_rod(bool equip, int item_index, std::string& error);
  render::Matrix attach_matrix(Dummy d) const;
  void place_attachments(float frames);

  AvatarModelMng* mng_ = nullptr;
  int char_idx_ = 0;
  std::array<int, 6> dummies_{-1, -1, -1, -1, -1, -1};
  InstancePtr body_;                    // container -> +8
  InstancePtr head_;                    // container
  bool head_is_default_ = true;         // container -> +8
  std::array<InstancePtr, 6> parts_{};  // categories 2..5 (in FLBaseAvatar)
  std::array<const render::ModelResource*, 6> part_res_{};
  InstancePtr glasses_;
  InstancePtr bag_;
  InstancePtr rod_fs_;                  // container (static rod)
  InstancePtr rod_fl_;                  // container (animated rod, fishing)
  std::array<int, 3> rod_dummies_{-1, -1, -1};  // container +8
  const render::Matrix* cast_world_ = nullptr;  // FLMyAvatar while (G4a)
  render::Matrix bag_m_, rod_m_;
  render::Matrix world_;
  int anim_index_ = -1;
  bool anim_loop_ = false;
  bool fishing_mode_ = false;
  bool idle_fallback_ = true;
};

}  // namespace fc::objects
