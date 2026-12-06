#include "fl_objects/my_avatar.h"

#include <cmath>

#include "fl_objects/fishing/fishing_tables.h"
#include "fl_objects/fishing_visuals.h"

namespace fc::objects {
namespace {

constexpr float kPi = 3.14159265f;  // 0x40490FDB

Vec3 row2(const render::Matrix& m) { return {m.m[2][0], m.m[2][1], m.m[2][2]}; }

}  // namespace

MyAvatar::MyAvatar(Config cfg) : cfg_(std::move(cfg)), rng_(cfg_.seed) {
  // * (1/32767) * 4 - 2.
  emote_delay_ = static_cast<float>(rng_.rand()) * 3.0518509e-05f * 4.0f - 2.0f;
}

// quaternion of -angle about the matrix's own row 1, applied to the
// rotation rows, translation kept.
void MyAvatar::rotate_about_up(render::Matrix& m, float angle) {
  if (angle == 0.0f) return;
  const Vec3 up = normalize(Vec3{m.m[1][0], m.m[1][1], m.m[1][2]});
  const float h = -angle * 0.5f;
  const float s = std::sin(h);
  const Quat q{up.x * s, up.y * s, up.z * s, std::cos(h)};
  const render::Matrix r = quat_matrix(q);
  render::Matrix rot = m;
  rot.m[3][0] = rot.m[3][1] = rot.m[3][2] = 0;
  rot = rot * r;
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) m.m[i][j] = rot.m[i][j];
  }
}

Vec3 MyAvatar::forward() const {
  const Vec3 z = row2(world_);
  return {-z.x, -z.y, -z.z};
}

void MyAvatar::camera_follow(const Vec3& p) const {
  if (cfg_.camera) cfg_.camera->follow(p);
}

bool MyAvatar::core_active() const {
  return cfg_.core && (cfg_.core->state() != fishing::kStand || cfg_.core->pending_state() >= 0) && (seated_ || activity_);
}

int MyAvatar::state() const {
  if (core_active()) return cfg_.core->pending_state() >= 0 ? cfg_.core->pending_state() : cfg_.core->state();
  return state_;
}

bool MyAvatar::busy() const {
  if (activity_ && cfg_.core) return cfg_.core->busy();  // LUI: while S10 / S11 run
  if (!cfg_.core || !seated_) return false;
  if (cfg_.core->tension_running()) return true;
  const int s = cfg_.core->state();
  return s == fishing::kCast || s == fishing::kBite;
}

bool MyAvatar::can_click_move() const { return !(wait_chair_ && !chair_replied_); }

void MyAvatar::spawn(const Vec3& position) {
  world_ = render::Matrix{};
  set_position(position);
  saved_ = world_;
  target_ = last_target_ = click_point_ = position;
  if (cfg_.camera) {
    cfg_.camera->update(position, forward());
  }
}

// ---------------------------------------------------------------- FSM driver

void MyAvatar::update(float dt, const fishing::FrameInput& in, fishing::Events& ev) {
  if (core_active()) {
    const int before = cfg_.core->state();
    const bool landed_before = cfg_.core->cork_landed();
    const int anim_before = cfg_.core->anim();
    cfg_.core->update(in, ev);
    // the click that reels the floating cork in (anim 0xC) copies back.
    if (in.lbutton_up && anim_before == fishing::tables::anim::kCorkFloat) restore_cast_world();
    // while a cast clip (8..11) plays after the landing frame,
    // the body turns back to the chair's direction at 0.26 rad/s (the rod stays).
    if (landed_before && cfg_.core->state() == fishing::kCast && anim_before >= 8 && anim_before <= 0xB) {
      turn_back_step(world_, saved_, dt);
    }
    // (impatience clip ends during the bite).
    if (landed_before && !cfg_.core->cork_landed()) restore_cast_world();
    if (cfg_.core->state() == fishing::kStand && before != fishing::kStand) {
      // The core ran S0 begin itself; the stand-up side already happened
      // in on_rise_chair or happens here for S7 (lost fight) -> S0.
      if (activity_) {  // LUI: the activity ended (S10/S11 -> S0 begin ran in the core)
        activity_ = false;
        state_ = kStand;
        pending_ = -1;
        return;
      }
      seated_ = false;
      state_ = kStand;
      pending_ = -1;
      if (cfg_.body) cfg_.body->set_fishing_mode(false);
    }
    return;
  }
  run_fsm(dt, in, ev);
}

void MyAvatar::run_fsm(float dt, const fishing::FrameInput& in, fishing::Events& ev) {
  (void)in;
  if (pending_ >= 0) {
    const int next = pending_;
    pending_ = -1;
    state_ = next;
    started_ = true;
    if (next == kStand) s0_begin();
    else if (next == kWalk) s1_begin();
  }
  if (state_ == kStand) s0_update();
  else if (state_ == kWalk) s1_update(dt, ev);
  // Handing over to the core happens inside s1_update (seat_down).
  if (pending_ == kSeated) pending_ = -1;
}

void MyAvatar::s0_begin() {
  line_mode_ = 6;
  if (cfg_.body) cfg_.body->set_animation(0, true);  // FB000
  // bait model shown, cork/aux/line hidden (G4a models).
}

// (the collection branch belongs to the bait/collection lanes)
void MyAvatar::s0_update() {
  if (sit_request_) {
    sub_ = kTurning;
    request(kWalk);
  }
}

void MyAvatar::s1_begin() {
  line_mode_ = 6;
  if (cfg_.body) cfg_.body->set_animation(run_ ? 2 : 1, true);
}

// turn so that -Z (y ignored) points along `dir`.
void MyAvatar::face(const Vec3& d) {
  const Vec3 dir = normalize(d);
  Vec3 f = forward();
  f.y = 0;
  turn_done_ = 0;
  const float c = dot(f, dir);
  if (c > 1.0f) turn_total_ = 0;
  else if (c < -1.0f) turn_total_ = kPi;
  else turn_total_ = std::acos(c);
  const float s = dir.x * f.z - dir.z * f.x;
  if (0.0001f < s) {
    turn_dir_ = 1;
    sub_ = kTurning;
  } else if (s < -0.0001f) {
    turn_dir_ = 2;
    sub_ = kTurning;
  } else {
    turn_dir_ = 1;
    if (-0.0001f < f.x + dir.x && f.x + dir.x < 0.0001f && -0.0001f < dir.z + f.z && dir.z + f.z < 0.0001f) {
      turn_total_ = kPi;  // opposite: half a turn
      sub_ = kTurning;
    } else {
      turn_total_ = 0;
      sub_ = kMoving;
    }
  }
}

void MyAvatar::s1_update(float dt, fishing::Events& ev) {
  const Vec3 pos = position();
  switch (sub_) {
    case kStop:
      if (cfg_.net) cfg_.net->move_complete(pos, false);
      if (sit_request_) {
        sub_ = kTurning;
        break;
      }
      // (&: the cooking-area UI 0x2082107 when an item is held; L-lanes)
      request(kStand);
      break;
    case kMoving: {
      const float dx = target_.x - pos.x, dz = target_.z - pos.z;
      if (dx * dx + dz * dz < kArriveSq) {
        if (!chair_pick_) {
          sub_ = kStop;
          break;
        }
        chair_pick_ = false;
        set_position(target_);
        if (cfg_.body && !cfg_.body->has_rod()) return;  // no tail either
        wait_chair_ = true;
        chair_replied_ = false;
        if (cfg_.net) cfg_.net->take_chair(chair_.seat);
        break;
      }
      float step;
      if (!run_) {
        step = dt * kWalkSpeed;
      } else {
        // (not in the tutorial)
        emote_t_ += dt;
        if (emote_delay_ + kEmoteBase < emote_t_) {
          emote_t_ = 0;
          // srand(time(NULL)) in the original; our seeded generator stands in (A-G3-03).
          const int r = rng_.rand();
          emote_delay_ = static_cast<float>(r) * 3.0518509e-05f * 4.0f - 2.0f;
          if (rng_.rand() % 100 < 0x2F) {
            if (cfg_.net) cfg_.net->move_complete(pos, true);
            sub_ = kEmote;
            if (cfg_.body) cfg_.body->set_animation(3, false);
            return;
          }
        }
        step = dt * kRunSpeed;
      }
      Vec3 next = pos + forward() * step;
      if (cfg_.ground) {
        const GroundInfo g = cfg_.ground(next.x, next.y, next.z);
        if (!g.on_height_mesh) {
          cooking_ = g.cooking_area;
          if (g.blocked) {
            sub_ = kStop;
            return;
          }
        }
        next.y = g.y;
      }
      set_position(next);
      camera_follow(next);  // MainGame camera
      break;
    }
    case kTurning: {
      const float step = dt * kTurnSpeed;
      const float left = turn_total_ - turn_done_;
      if (turn_dir_ == 1 || turn_dir_ == 2) {
        const float sign = turn_dir_ == 1 ? 1.0f : -1.0f;
        if (step < left) {
          turn_done_ += step;
          rotate_about_up(world_, sign * step);
          break;
        }
        turn_done_ += left;
        rotate_about_up(world_, sign * left);
        turn_dir_ = 0;
        break;
      }
      sub_ = kMoving;
      turn_done_ = 0;
      turn_total_ = 0;
      if (sit_request_) seat_down(ev);
      break;
    }
    case kEmote:
      if (cfg_.body && cfg_.body->playing()) break;
      sub_ = kStop;
      request(kStand);
      break;
    default:
      break;
  }
}

void MyAvatar::turn_to_cast_point(const Vec3& p) {
  turn_to_point(world_, p);
  cast_world_ = world_;
}

bool MyAvatar::cast_world_active() const { return seated_ && cfg_.core && cfg_.core->cork_landed(); }

// the sit turn has ended.
void MyAvatar::seat_down(fishing::Events& ev) {
  seated_ = true;
  sit_request_ = false;
  sub_ = kStop;
  if (cfg_.body) cfg_.body->set_fishing_mode(true);
  saved_ = world_;
  cast_world_ = world_;
  // aim = 0; with row 2 = forward (FishingVisuals::seat, G4a).
  if (cfg_.camera) {
    cfg_.camera->set_mode(1);
    cfg_.camera->update(position(), forward());
  }
  state_ = kSeated;
  if (cfg_.core) cfg_.core->enter_seated(ev);
}

// ---------------------------------------------------------------- clicks

void MyAvatar::clear_pick() {
  chair_pick_ = false;
}

void MyAvatar::set_ground_target(const Vec3& p) {
  click_point_ = p;
  chair_pick_ = false;
}

void MyAvatar::set_chair_target(const ChairTarget& chair) {
  chair_pick_ = true;
  chair_ = chair;
}

void MyAvatar::lbutton_down(int x, int y, const std::function<bool()>& pick) {
  if (!seated_ && !busy()) {
    if (pick && pick() && can_click_move()) start_move();
  }
  cursor_x_ = x;
  cursor_y_ = y;
}

void MyAvatar::start_move() {
  if (sit_request_) return;
  if (chair_pick_) {
    // the chair object's world position.
    target_ = {chair_.world.m[3][0], chair_.world.m[3][1], chair_.world.m[3][2]};
  } else {
    target_ = click_point_;
  }
  const Vec3 pos = position();
  Vec3 d = target_ - pos;
  if (!(kArriveSq <= length_sq(d))) {  // (squared length) against 0.09
    if (!chair_pick_) {
      target_ = pos;
      last_target_ = pos;
      sub_ = kStop;
      return;
    }
    if (cfg_.net) cfg_.net->take_chair(chair_.seat);
    last_target_ = target_;
    request(kWalk);
    return;
  }
  if (sub_ == kMoving) {
    // still heading for the same point -> no MoveCompleteReq.
    const bool same = std::fabs(target_.x - last_target_.x) < 0.2f && std::fabs(target_.z - last_target_.z) < 0.2f;
    if (!same && cfg_.net) cfg_.net->move_complete(pos, false);
  } else if (sub_ == kEmote) {
    return;
  }
  // LUI: a walk leaves an activity state that has finished its clips (S10 stays current with
  // the idle clip until the next walk, -> S1).
  activity_ = false;
  face(d);           // (d by value)
  d = normalize(d);  // (unused afterwards)
  const bool sent = cfg_.net ? cfg_.net->move(pos, target_, run_ ? 2 : 1) : true;
  if (!sent) {
    target_ = pos;
    last_target_ = pos;
    sub_ = kStop;
    return;
  }
  ++moves_sent_;
  last_target_ = target_;
  request(kWalk);
}

// LUI:: queue the activity state unless it is
// already current; only from standing (the handlers' requests come after S0's send).
void MyAvatar::start_activity(int state, int a, int b) {
  if (!cfg_.core || seated_) return;
  if (activity_ && cfg_.core->state() == state) return;
  sub_ = kStop;
  if (!activity_ && cfg_.core->state() != fishing::kStand) {
    // The core still sits in the finished activity of an earlier collection (S10 keeps its idle
    // clip until the walk left it for S1): let it pass through S0 first.
    fishing::Events ev;
    cfg_.core->start_activity(fishing::kStand, 0, 0);
    cfg_.core->update(fishing::FrameInput{}, ev);
  }
  activity_ = true;
  cfg_.core->start_activity(state, a, b);
}

// Ctrl toggles walking / running.
void MyAvatar::toggle_run() {
  if (sub_ == kEmote) return;  // not while
  run_ = !run_;
  if (state_ == kWalk && !seated_ && cfg_.body) cfg_.body->set_animation(run_ ? 2 : 1, true);
}

// ---------------------------------------------------------------- replies

// (local avatar part)
void MyAvatar::on_take_chair_reply(int status) {
  chair_pick_ = false;
  wait_chair_ = false;
  chair_replied_ = true;
  if (status == 1) {
    // face the chair's +Z.
    face(row2(chair_.world));
    sit_request_ = true;
    sub_ = kTurning;
    seat_ = chair_.seat;
  } else if (status == 0) {
    if (state_ != kStand) request(kStand);
  }
}

void MyAvatar::rise_step(float step) {
  const Vec3 pos = position();
  Vec3 next = pos + Vec3{world_.m[2][0], world_.m[2][1], world_.m[2][2]} * step;
  if (cfg_.ground) {
    const GroundInfo g = cfg_.ground(next.x, next.y, next.z);
    if (!g.on_height_mesh && g.blocked) next = pos;
  }
  set_position(next);
  camera_follow(next);
}

void MyAvatar::on_rise_chair(const ChairTarget& chair, fishing::Events& ev) {
  seat_ = chair.seat;
  saved_ = chair.world;
  rotate_about_up(saved_, kPi);        // ... turned 180
  const bool core_seated = cfg_.core && core_active();
  if (core_seated) {
    cfg_.core->stand_up(ev);  // panels off, S0 requested
    // The core's FSM tick runs end(S2..) and its S0 begin (FB000, visibility 1/0/0/0)
    // now, so `expect fsm 0` holds right after the notify.
    fishing::FrameInput in;
    cfg_.core->update(in, ev);
  }
  // visibility 1/0/0/0, rod off.
  world_ = saved_;
  seated_ = false;
  sit_request_ = false;
  if (cfg_.body) cfg_.body->set_fishing_mode(false);
  state_ = kStand;
  pending_ = core_seated ? -1 : kStand;  // without the core our S0 begin plays FB000
  sub_ = kStop;
  if (cfg_.camera) cfg_.camera->update(position(), forward());
}

}  // namespace fc::objects
