// FLMyAvatar, the local player (FL_OBJECTS\FLMyAvatar.cpp, ctor):
// standing, walking, turning and sitting down (phase G3). The seated fishing states S2..S13 are
// GCORE's headless FishingCore (fl_objects/fishing/fishing_core.h); this class hands over to it
// when the sit turn ends (`enter_seated`) and takes the avatar back when the core returns to S0.
//
// FSM (table, stride 0x20; request, tick (old),
// begin(new), update(new) in one call):
//   S0 standing begin (animation 0 FB000 loop, visibility 1/0/0/0,
//                                  cursor mode 1)
//                 update (sit request and S1; collection
//                                  click: L-lanes)
//   S1 moving begin (animation 2 FM002 when running else 1 FM001)
//                 update, switch
//                   0 stop:  MoveCompleteReq(position, 0); sit request -> 2; else S0
//                   1 walk: arrived when dx^2 + dz^2 < 0.09: a picked chair sends
//                            TakeChairReq (position = chair), otherwise stop. Else step
//                            dt * 3.191 (walk) or dt * 5.176 (run) along -Z; the
//                            terrain / height mesh gives the height, tile attribute 1 or 400
//                            stops; the camera follows. Running: every 7 +- 2 s a 47 %
//                            chance to stop and play animation 3
//                   2 turn: 9.42 rad/s towards the direction chose; a sit
//                            request then seats the avatar: camera mode 1 looking
//                            along -Z, S2 (FishingCore::enter_seated)
//                   3 emote: animation 3 until it stops, then S0
//   S2..S13       FishingCore (GCORE).
//
// Click to move (MainGame pick): the target is the picked
// chair's position (set) or the picked ground point. Closer than 0.09: a chair
// sends TakeChairReq at once, a point does nothing. Otherwise: MoveCompleteReq(position, 0) if a
// walk is running and the new target differs, turn, MoveReq(position,
// target, run + 1), S1.
// TakeChairReply for every status; 1
// turn to the chair's +Z (the avatar then looks along the chair's +Z: chair matrix turned 180),
// RiseChairNotify chair matrix turned 180
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "engine/core/msvc_rand.h"
#include "engine/render/ffp_state.h"
#include "engine/render/model.h"
#include "fl_objects/camera.h"
#include "fl_objects/fishing/anim_port.h"
#include "fl_objects/fishing/fishing_core.h"
#include "fl_objects/le3d_math.h"

namespace fc::objects {

// What the move step asks the map at a point (attribute; the
// fields of fl_main::WalkSample).
struct GroundInfo {
  bool on_height_mesh = false;
  int tile = -1;
  float y = 0;
  bool blocked = false;
  bool cooking_area = false;
};
using GroundFn = std::function<GroundInfo(float x, float y, float z)>;

// The messages the avatar sends (Send* functions; fl_main wires them to fl_network).
class MyAvatarNet {
 public:
  virtual ~MyAvatarNet() = default;
  // MoveReq(from, to, mode = run + 1): refused (false, nothing sent) when any x or z
  // is negative.
  virtual bool move(const Vec3& from, const Vec3& to, int mode) = 0;
  // MoveCompleteReq(position, flag != 0 ? 3 : 0): refused when x or z < 0.
  virtual bool move_complete(const Vec3& pos, bool flag) = 0;
  // TakeChairReq(seat).
  virtual void take_chair(int seat) = 0;
};

// The avatar's model as the FSM sees it (FLBaseAvatar SetAnimation playing).
class MyAvatarBody {
 public:
  virtual ~MyAvatarBody() = default;
  virtual void set_animation(int id, bool loop) = 0;
  virtual bool playing() const = 0;
  virtual float frame() const = 0;
  // on the rod: the animated fishing rod while seated.
  virtual void set_fishing_mode(bool on) { (void)on; }
  // +4: the avatar holds a rod (TakeChairReq is only sent with one).
  virtual bool has_rod() const { return true; }
};

// A chair as the avatar uses it (MainGame chair list; object world matrix).
struct ChairTarget {
  int seat = -1;
  int object = -1;        // FLM object index
  render::Matrix world;   // on object
};

class MyAvatar {
 public:
  enum State : int { kStand = 0, kWalk = 1, kSeated = 2 };
  enum Sub : int { kStop = 0, kMoving = 1, kTurning = 2, kEmote = 3 };

  struct Config {
    GroundFn ground;
    MyAvatarNet* net = nullptr;
    MyAvatarBody* body = nullptr;
    FLCamera* camera = nullptr;
    fishing::FishingCore* core = nullptr;  // null: seating ends in S2 without the fishing core
    std::uint32_t seed = 1;                // stands in for srand(time(NULL)) (A-G3-03)
  };

  explicit MyAvatar(Config cfg);

  // tail: position = (spawn x, terrain height, spawn z)
  // matrix otherwise identity; camera.
  void spawn(const Vec3& position);

  // ---- per frame (avatar -> FSM tick)
  // `dt` seconds. `in` is the fishing core's input (only used while seated).
  void update(float dt, const fishing::FrameInput& in, fishing::Events& ev);

  // ---- MainGame mouse handler pieces
  // (message 3, left button down): `pick` is the MainGame target search
  // (it calls set_ground_target / set_chair_target); then when allowed.
  void lbutton_down(int x, int y, const std::function<bool()>& pick);
  void set_ground_target(const Vec3& p);
  void set_chair_target(const ChairTarget& chair);
  void clear_pick();                               // (0) at the search start
  void set_cooking_click(bool on) { cook_click_ = on; }
  void force_stop() { sub_ = kStop; }
  // start walking to the chosen target.
  void start_move();

  // ---- network events
  void on_take_chair_reply(int status);
  void on_rise_chair(const ChairTarget& chair, fishing::Events& ev);
  // (S7, the rise after a lost boss fight / a broken rod): the core's arc step
  // (kAvatarStep) moves the avatar back along its world row 2 unless the ground there is blocked
  // (no height mesh and tile < 0, attribute 1 or 400), camera follows.
  void rise_step(float step);
  // Ctrl while standing toggles walk/run.
  void toggle_run();
  // LUI: the standing activity states of the fishing core (avatar virtuals
  // S10 bait collecting, S11 cooking), requested from S0 by the bait and
  // cooking handlers. The core runs them like the seated states and hands S0 back.
  void start_activity(int state, int a, int b = 0);
  bool in_activity() const { return activity_; }
  bool cooking_click() const { return cook_click_; }

  // ---- observers
  int state() const;                 // FSM state 0..13 (FsmProbe)
  int sub() const { return sub_; }
  bool seated() const { return seated_; }
  bool busy() const;
  bool can_click_move() const;
  Vec3 position() const { return {world_.m[3][0], world_.m[3][1], world_.m[3][2]}; }
  Vec3 forward() const;              // -(row 2)
  const render::Matrix& world() const { return world_; }
  const Vec3& target() const { return target_; }
  const Vec3& click_point() const { return click_point_; }
  bool chair_picked() const { return chair_pick_; }
  const ChairTarget& chair() const { return chair_; }
  int seat() const { return seat_; }
  bool running() const { return run_; }
  bool cooking_area() const { return cooking_; }
  int moves_sent() const { return moves_sent_; }
  float turn_total() const { return turn_total_; }

  // ---- G4a: the cast frame
  const render::Matrix& seated_world() const { return saved_; }
  const render::Matrix& cast_world() const { return cast_world_; }
  // (S3 begin, kTurnToCork 1): turn to the cast point
  void turn_to_cast_point(const Vec3& p);
  void restore_cast_world() { world_ = cast_world_; }
  // True while FLBaseAvatar places the rod and bag on the cast world (seated and set).
  bool cast_world_active() const;

  // turn a matrix about its own up axis (row 1) by -angle (quaternion),
  // translation kept. Exposed for tests.
  static void rotate_about_up(render::Matrix& m, float angle);

 private:
  void request(int s) { pending_ = s; }
  void run_fsm(float dt, const fishing::FrameInput& in, fishing::Events& ev);
  void s0_begin();
  void s0_update();
  void s1_begin();
  void s1_update(float dt, fishing::Events& ev);
  void face(const Vec3& dir);
  void seat_down(fishing::Events& ev);  // the branch of S1 case 2
  void camera_follow(const Vec3& p) const;
  void set_position(const Vec3& p) {
    world_.m[3][0] = p.x;
    world_.m[3][1] = p.y;
    world_.m[3][2] = p.z;
  }
  bool core_active() const;

  Config cfg_;
  MsvcRand rng_;
  int state_ = kStand;   // FSM current (S0/S1; S2+ belong to the core)
  int pending_ = kStand; // first tick runs S0 begin
  bool started_ = false;

  render::Matrix world_;
  render::Matrix saved_;
  Vec3 target_;
  Vec3 last_target_;
  Vec3 click_point_;
  int sub_ = kStop;
  int turn_dir_ = 0;          // 1 = positive, 2 = negative, 0 = done
  float turn_total_ = 0;
  float turn_done_ = 0;
  bool sit_request_ = false;
  bool chair_pick_ = false;
  bool seated_ = false;
  bool run_ = false;
  float emote_t_ = 0;
  float emote_delay_ = 0;
  bool cooking_ = false;
  bool cook_click_ = false;
  bool activity_ = false;     // LUI: S9..S13 run by the core while standing
  bool wait_chair_ = false;
  bool chair_replied_ = false;
  int line_mode_ = 6;
  int seat_ = -1;
  ChairTarget chair_;
  render::Matrix cast_world_; // (G4a)
  int moves_sent_ = 0;
  int cursor_x_ = 0, cursor_y_ = 0;

  // (writes): walk, run speed (units / s).
  static constexpr float kWalkSpeed = 3.191f;
  static constexpr float kRunSpeed = 5.176f;
  static constexpr float kArriveSq = 0.09f;      // (also length test)
  static constexpr float kTurnSpeed = 9.42f;     // rad/s
  static constexpr float kEmoteBase = 7.0f;
};

// AnimationPort of GCORE over the real models: the avatar clips through MyAvatarBody
// (FLBaseAvatar SetAnimation) and the cork model (avatar
// Cork_00x.i3d playing the Cork_Ani_00x clips).
// The cork is looked up on every call because wearing another float replaces the model.
class MyAvatarAnimPort final : public fishing::AnimationPort {
 public:
  using CorkSource = std::function<render::ModelInstance*()>;
  explicit MyAvatarAnimPort(MyAvatarBody* body, CorkSource cork = {}) : body_(body), cork_(std::move(cork)) {}
  void set_cork_source(CorkSource cork) { cork_ = std::move(cork); }
  void play_avatar(int anim_id, bool loop) override {
    if (body_) body_->set_animation(anim_id, loop);
  }
  bool avatar_playing() const override { return body_ && body_->playing(); }
  float avatar_frame() const override { return body_ ? body_->frame() : 0.0f; }
  // a missing clip leaves the cork without a clip and returns false.
  bool play_cork(const std::string& clip, bool loop) override {
    render::ModelInstance* c = cork();
    return c && c->set_animation(clip, loop);
  }
  bool cork_has_clip() const override {
    const render::ModelInstance* c = cork();
    return c && c->clip_index() >= 0;
  }
  bool cork_playing() const override {
    const render::ModelInstance* c = cork();
    return c && c->playing();
  }
  float cork_frame() const override {
    const render::ModelInstance* c = cork();
    return c && c->clip_index() >= 0 ? c->clip_time().frame : 0.0f;
  }

 private:
  render::ModelInstance* cork() const { return cork_ ? cork_() : nullptr; }
  MyAvatarBody* body_;
  CorkSource cork_;
};

}  // namespace fc::objects
