// FLOtherAvatar (FL_OBJECTS\FLOtherAvatar.cpp, ctor, 0x1060
// bytes): another player or an NPC fisher as the MainGame updates it every frame (phase L6c).
//
// The network handlers (fl_network/handlers/presence_handlers.*, L6) keep the record the original
// handlers write; this class is the object those handlers call virtually, with the per-frame
// update they leave to it: walking at 3.191 / 5.176 units/s on the ground, stopping within 0.3,
// turning towards a chair and sitting down, and the fishing clips by animation id.
//
// FSM (table, stride 0x20, built by the ctor; request, tick
// (old), begin(new), update(current) once per frame):
//   0 stand begin (clip 0 loop, parts 1/0/0/0) update (chair
//             pending, state 1)
//   1 move begin (clip 2 run / 1 walk, loop) update
//             0 stop -> emote 3 when else state 0; 1 walk; 2 turn, then sit; 3 nothing
//   2 seated begin (parts 0) update (clip ends:
//             6 -> 7 loop + parts 0/1/1/1; 0x11 -> 6; 0x1A -> 6; 1, 2, 0x13 -> 6; 0x1E..0x25 -> 6)
//   3 cast begin (turn to the cork
//             parts 0/1/1/1, CKWAVE) update (8/9/10 ->
//             clip end -> 0xC loop; landed -> turn back; else the clip
//             frame reaches the table -> landed; 0xD end -> 0xC loop; 0x11 -> world =
//             state 2)
//   4 bite begin (clip 0xE, parts 0/1/1/1) update
//             (0xE end -> 0xF loop; 0x10 / 0x13 end -> state 2; 0x12 end: 2 -> state 5,
//             3 -> clip 0x13 + parts 0)
//   5 hook begin (clip 0x14 / 0x16 / 0x18 by the fish direction, parts 0/0/0/1,
//             ends -> state 6)
//   6 fight begin (parts 0/0/0/1, clip 0x14 / 0x16 / 0x18)
//             update (clip end -> 0x15 / 0x17 / 0x19; 1 -> state 8, 2 -> state 2)
//   8 caught begin (clip 0x1E / 0x20 / 0x22 / 0x24 by the size class, parts 0,
//             rand() % 3 == 0 ? the first : the second clip of the class)
//   7, 9..13  (jump, emotes, collection: not reached by the relayed messages; begin only)
// Virtual (state 0), (fish),
// (strike), (finish), (put on a chair)
// (take a chair: turn, then sit), (move), (ready),
// (cast), (bite), (hook), (fight),
// (state 8), (run).
#pragma once

#include <cstdint>

#include "engine/core/msvc_rand.h"
#include "engine/render/ffp_state.h"
#include "fl_objects/le3d_math.h"
#include "fl_objects/my_avatar.h"

namespace fc::objects {

// The model behind the FSM: MyAvatarBody (SetAnimation, playing, the clip
// frame, the animated rod) plus the part switches.
class OtherAvatarBody : public MyAvatarBody {
 public:
  // visibility and FLFishLine +0.
  virtual void set_parts(bool bag, bool cork, bool bait, bool line) { (void)bag, (void)cork, (void)bait, (void)line; }
  // only the cork and the line go off.
  virtual void hide_cork_and_line() {}
  // (state 3 begin): CKWAVE at the cork
  // (state 3 end).
  virtual void cork_wave(const Vec3& cork) { (void)cork; }
  virtual void cork_wave_end() {}
};

class OtherAvatar {
 public:
  enum State : int { kStand = 0, kMove = 1, kSeated = 2, kCast = 3, kBite = 4, kHook = 5, kFight = 6, kJump = 7, kCaught = 8 };
  enum Sub : int { kStop = 0, kMoving = 1, kTurning = 2, kEmote = 3 };

  struct Config {
    GroundFn ground;                  // attribute (fl_main::walk_sample)
    OtherAvatarBody* body = nullptr;
    int kind = 0;                     // (AddPC avatar slot - 1)
    std::uint32_t seed = 1;           // rand() (A-L6C-05)
  };

  explicit OtherAvatar(Config cfg);

  // on the identity matrix; the FSM starts in state 0
  // (at creation). Also the AddPC water-tile flag (tile attribute / 100 == 4).
  void place(const Vec3& p);

  // ---- per frame (the FSM tick; the caller animates)
  void update(float dt);

  // ---- what the handlers call (FLMoveFishingPacket)
  void move_to(const Vec3& target, int mode);         // (MoveNotify)
  void move_complete(const Vec3& p, int mode);        // (MoveCompleteNotify)
  void take_chair(const render::Matrix& chair);       // (TakeChairNotify)
  void sit_on_chair(const render::Matrix& chair);     // (PCStateNotify)
  void set_step(int step) { line_mode_ = step; }
  void ready();
  void cast();
  void set_cork(const Vec3& c) { cork_ = c; }
  void bite();
  void hook();
  void fight();
  void caught_state();
  void set_fish(int fish, float size);                // (the avatar part)
  void strike(int flag);
  void motion(int motion, int arg);
  void finish(bool caught);
  void rise(const render::Matrix& chair);

  // ---- observers
  int state() const { return pending_ >= 0 ? pending_ : state_; }
  int sub() const { return sub_; }
  int animation() const { return anim_; }
  int line_mode() const { return line_mode_; }
  bool seated() const { return seated_; }
  bool cork_landed() const { return landed_; }
  bool running() const { return run_; }
  bool chair_pending() const { return chair_pending_; }
  bool tile_flag() const { return tile_flag_; }
  int result() const { return result_; }
  int fish() const { return fish_; }
  int size_class() const { return size_class_; }  // FLFish (FIX3: from the bite size)
  float fish_size() const { return fish_size_; }  // FLFish
  const render::Matrix& world() const { return world_; }
  const render::Matrix& cast_world() const { return cast_world_; }
  const render::Matrix& saved() const { return saved_; }
  const Vec3& target() const { return target_; }
  const Vec3& cork() const { return cork_; }
  Vec3 position() const { return {world_.m[3][0], world_.m[3][1], world_.m[3][2]}; }
  Vec3 forward() const;  // -(row 2)
  int fight_dir() const { return fight_dir_; }

  // the clip frame at which the cork has landed, [style 0..2 + kind * 4].
  static float landing_frame(int kind, int style);

  static constexpr float kWalkSpeed = 3.191f;
  static constexpr float kRunSpeed = 5.176f;
  static constexpr float kArriveSq = 0.09f;
  static constexpr float kTurnSpeed = 9.42f;   // rad/s
  static constexpr int kBossFish = 0x5E;

 private:
  void request(int s);
  bool in_state(int s) const;
  void begin(int s);
  void run_update(float dt);
  void set_anim(int id, bool loop);
  bool playing() const;              // on the body
  void parts(bool bag, bool cork, bool bait, bool line);
  void face(const Vec3& dir);
  void turn_to_cork();
  void turn_back(float dt);
  void stand_up_pose();
  void s1_update(float dt);
  void s3_cast_step(int style, float dt);
  void set_position(const Vec3& p) {
    world_.m[3][0] = p.x;
    world_.m[3][1] = p.y;
    world_.m[3][2] = p.z;
  }

  Config cfg_;
  MsvcRand rng_;
  int state_ = -1;
  int pending_ = kStand;
  render::Matrix world_, saved_, cast_world_;
  Vec3 target_, cork_;
  int sub_ = kStop;
  int turn_dir_ = 0;
  float turn_total_ = 0;
  float turn_done_ = 0;
  bool run_ = false;
  bool emote_on_stop_ = false;
  bool chair_pending_ = false;
  bool seated_ = false;
  bool landed_ = false;
  bool tile_flag_ = false;
  int line_mode_ = 6;
  int result_ = 0;
  int strike_ = 0;            // 2 hooked, 3 missed
  int size_class_ = 1;        // (FLFish; FIX3: set by the bite size, A-L6C-04)
  float fish_size_ = 0.0f;    // FLFish (BiteFishNotify size)
  int fight_dir_ = 1;         // FLFish (A-L6C-04)
  int anim_ = -1;
  int fish_ = -1;
};

}  // namespace fc::objects
