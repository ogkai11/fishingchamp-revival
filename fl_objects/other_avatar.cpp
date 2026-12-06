#include "fl_objects/other_avatar.h"

#include "fl_objects/fishing/fish_on_hook.h"

#include <cmath>

namespace fc::objects {
namespace {

constexpr float kPi = 3.14159265f;      // 0x40490FDB
constexpr float kTurnBackSpeed = 0.26f;

Vec3 row2(const render::Matrix& m) { return {m.m[2][0], m.m[2][1], m.m[2][2]}; }
Vec3 trans(const render::Matrix& m) { return {m.m[3][0], m.m[3][1], m.m[3][2]}; }

// 4 floats per kind (styles 0..2 used; the 4th belongs to motion 11).
constexpr float kLanding[4][4] = {
    {180.0f, 190.0f, 190.0f, 55.0f},
    {777.0f, 764.0f, 200.0f, 45.0f},
    {200.0f, 200.0f, 200.0f, 70.0f},
    {180.0f, 160.0f, 160.0f, 46.0f},
};

}  // namespace

float OtherAvatar::landing_frame(int kind, int style) {
  if (kind < 0 || kind > 3 || style < 0 || style > 3) return 0.0f;
  return kLanding[kind][style];
}

OtherAvatar::OtherAvatar(Config cfg) : cfg_(std::move(cfg)), rng_(cfg_.seed) {}

Vec3 OtherAvatar::forward() const {
  const Vec3 z = row2(world_);
  return {-z.x, -z.y, -z.z};
}

void OtherAvatar::place(const Vec3& p) {
  world_ = render::Matrix{};
  set_position(p);
  saved_ = cast_world_ = world_;
  target_ = p;
  if (cfg_.ground) {
    const GroundInfo g = cfg_.ground(p.x, p.y, p.z);
    tile_flag_ = !g.on_height_mesh && g.cooking_area;  // AddPC: attribute / 100 == 4
  }
}

// ---------------------------------------------------------------- FSM plumbing

void OtherAvatar::request(int s) { pending_ = s; }

bool OtherAvatar::in_state(int s) const { return pending_ >= 0 ? pending_ == s : state_ == s; }

void OtherAvatar::set_anim(int id, bool loop) {
  anim_ = id;
  if (cfg_.body) cfg_.body->set_animation(id, loop);
}

bool OtherAvatar::playing() const { return cfg_.body && cfg_.body->playing(); }

void OtherAvatar::parts(bool bag, bool cork, bool bait, bool line) {
  if (cfg_.body) cfg_.body->set_parts(bag, cork, bait, line);
}

void OtherAvatar::update(float dt) {
  if (pending_ >= 0) {
    const int next = pending_;
    pending_ = -1;
    if (state_ == kCast && cfg_.body) cfg_.body->cork_wave_end();  // state 3 end
    state_ = next;
    begin(next);
  }
  run_update(dt);
}

void OtherAvatar::begin(int s) {
  switch (s) {
    case kStand:
      line_mode_ = 6;
      set_anim(0, true);
      parts(true, false, false, false);
      break;
    case kMove:
      set_anim(run_ ? 2 : 1, true);
      break;
    case kSeated:
      seated_ = true;
      line_mode_ = 0;
      parts(false, false, false, false);
      break;
    case kCast:  // (+ CKWAVE at the cork)
      seated_ = true;
      landed_ = false;
      line_mode_ = 1;
      turn_to_cork();
      cast_world_ = world_;
      parts(false, true, true, true);
      if (cfg_.body) cfg_.body->cork_wave(cork_);
      break;
    case kBite:
      seated_ = true;
      line_mode_ = 2;
      set_anim(0xE, false);
      strike_ = 0;
      parts(false, true, true, true);
      break;
    case kHook:  // (fish direction, A-L6C-04)
      seated_ = true;
      line_mode_ = 2;
      set_anim(fight_dir_ == 2 ? 0x16 : fight_dir_ == 3 ? 0x18 : 0x14, false);
      parts(false, false, false, true);
      line_mode_ = 3;
      result_ = 0;
      break;
    case kFight:  // (the boss-fish placement of fish 0x5E needs FLFish: G4b)
      seated_ = true;
      line_mode_ = 4;
      result_ = 0;
      parts(false, false, false, true);
      set_anim(fight_dir_ == 2 ? 0x16 : fight_dir_ == 3 ? 0x18 : 0x14, false);
      break;
    case kJump:
      set_anim(0x1C, false);
      break;
    case kCaught: {  // (the fish model in the hands is G4b's FLFish)
      static constexpr int kClip[6] = {0x1E, 0x1E, 0x20, 0x22, 0x24, 0x24};
      set_anim(kClip[size_class_ >= 0 && size_class_ <= 5 ? size_class_ : 1], false);
      parts(false, false, false, false);
      seated_ = true;
      line_mode_ = 5;
      break;
    }
    default:
      break;
  }
}

void OtherAvatar::run_update(float dt) {
  switch (state_) {
    case kStand:
      if (chair_pending_) {
        sub_ = kTurning;
        request(kMove);
      }
      break;
    case kMove:
      s1_update(dt);
      break;
    case kSeated:
      switch (anim_) {
        case 6:
          if (!playing()) {
            set_anim(7, true);
            parts(false, true, true, true);
          }
          break;
        case 0x11:
          if (!playing()) set_anim(6, false);
          break;
        case 0x1A:
          if (!playing()) set_anim(6, false);
          break;
        case 1:
        case 2:
        case 0x13:
          set_anim(6, false);
          break;
        case 0x1E: case 0x1F: case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25:
          if (!playing()) set_anim(6, false);
          break;
        default:
          break;
      }
      break;
    case kCast:
      switch (anim_) {
        case 8: s3_cast_step(0, dt); break;
        case 9: s3_cast_step(1, dt); break;
        case 10: s3_cast_step(2, dt); break;
        case 0xD:
          if (!playing()) set_anim(0xC, true);
          break;
        case 0x11:
          world_ = cast_world_;
          request(kSeated);
          break;
        default:
          break;
      }
      break;
    case kBite:  // (0xF: the cork's bite clips are not ported, A-L6C-03)
      switch (anim_) {
        case 0xE:
          if (!playing()) set_anim(0xF, true);
          break;
        case 0x10:
        case 0x13:
          if (!playing()) request(kSeated);
          break;
        case 0x12:
          if (!playing()) {
            if (strike_ == 2) request(kHook);
            else if (strike_ == 3) {
              set_anim(0x13, false);
              parts(false, false, false, false);
            }
          }
          break;
        default:
          break;
      }
      break;
    case kHook: {
      const int want = fight_dir_ == 2 ? 0x16 : fight_dir_ == 3 ? 0x18 : 0x14;
      if (!playing() && anim_ == want) request(kFight);
      break;
    }
    case kFight:
      if (!playing()) set_anim(fight_dir_ == 2 ? 0x17 : fight_dir_ == 3 ? 0x19 : 0x15, false);
      if (result_ == 1) request(kCaught);
      else if (result_ == 2) request(kSeated);
      break;
    case kCaught:
      if (!playing()) {
        const int base = size_class_ <= 1 ? 0x1E : size_class_ == 2 ? 0x20 : size_class_ == 3 ? 0x22 : 0x24;
        set_anim(rng_.rand() % 3 == 0 ? base : base + 1, false);
      }
      break;
    case kJump:  // (simplified: the clips only)
      if (anim_ == 0x1C && !playing()) set_anim(0x1D, false);
      else if (anim_ == 0x1D && !playing()) request(kStand);
      break;
    default:
      break;
  }
}

void OtherAvatar::s1_update(float dt) {
  switch (sub_) {
    case kStop:
      if (emote_on_stop_) {
        sub_ = kEmote;
        set_anim(3, false);
        return;
      }
      request(kStand);
      return;
    case kMoving: {
      const Vec3 pos = position();
      const float dx = target_.x - pos.x, dz = target_.z - pos.z;
      if (!(kArriveSq <= dx * dx + dz * dz)) {
        sub_ = kStop;
        return;
      }
      const float step = dt * (run_ ? kRunSpeed : kWalkSpeed);
      Vec3 next = pos + forward() * step;
      if (cfg_.ground) {
        const GroundInfo g = cfg_.ground(next.x, next.y, next.z);
        if (!g.on_height_mesh) {
          tile_flag_ = g.cooking_area;
          if (g.blocked) {
            sub_ = kStop;
            return;
          }
        }
        next.y = g.y;
      }
      set_position(next);
      return;
    }
    case kTurning: {
      const float step = dt * kTurnSpeed;
      const float left = turn_total_ - turn_done_;
      if (turn_dir_ == 1 || turn_dir_ == 2) {
        const float sign = turn_dir_ == 1 ? 1.0f : -1.0f;
        if (left <= step) {
          turn_done_ += left;
          MyAvatar::rotate_about_up(world_, sign * left);
          turn_dir_ = 0;
        } else {
          turn_done_ += step;
          MyAvatar::rotate_about_up(world_, sign * step);
        }
        return;
      }
      sub_ = kMoving;
      turn_done_ = turn_total_ = 0;
      if (!chair_pending_) return;
      // Seated: the animated rod, state 2.
      seated_ = true;
      chair_pending_ = false;
      if (cfg_.body) cfg_.body->set_fishing_mode(true);
      saved_ = world_;
      request(kSeated);
      return;
    }
    default:
      return;  // 3: the emote clip plays; nothing else (has no case 3)
  }
}

void OtherAvatar::face(const Vec3& d) {
  const Vec3 dir = normalize(Vec3{d.x, 0.0f, d.z});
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
      turn_total_ = kPi;
      sub_ = kTurning;
    } else {
      turn_total_ = 0;
      sub_ = kMoving;
    }
  }
}

// turn about the up axis so that the forward points at the cork (xz plane).
void OtherAvatar::turn_to_cork() {
  const Vec3 f = forward();
  Vec3 d = cork_ - position();
  d.y = 0.0f;
  d = normalize(d);
  const float c = dot(d, f);
  const float angle = c <= 1.0f ? std::acos(std::fmax(c, -1.0f)) : 0.0f;
  const float s = d.x * f.z - d.z * f.x;
  if (0.0f < s) MyAvatar::rotate_about_up(world_, angle);
  else if (s != 0.0f) MyAvatar::rotate_about_up(world_, -angle);
}

// back towards the seated direction at 0.26 rad/s.
void OtherAvatar::turn_back(float dt) {
  const Vec3 f = forward();
  const Vec3 z = row2(saved_);
  Vec3 g = normalize(Vec3{-z.x, 0.0f, -z.z});
  const float c = dot(g, f);
  if (!(c <= 1.0f)) return;
  const float a = std::acos(std::fmax(c, -1.0f));
  if (!(a <= -0.0001f || 0.0001f <= a)) return;
  const float s = g.x * f.z - g.z * f.x;
  float step = dt * kTurnBackSpeed;
  if (!(step <= a)) step = a;
  if (0.0001f < s) MyAvatar::rotate_about_up(world_, step);
  else if (s != 0.0f) MyAvatar::rotate_about_up(world_, -step);
}

void OtherAvatar::s3_cast_step(int style, float dt) {
  if (!playing()) set_anim(0xC, true);
  if (landed_) {
    turn_back(dt);  // (frame time)
    return;
  }
  const float frame = cfg_.body ? cfg_.body->frame() : 0.0f;
  if (landing_frame(cfg_.kind, style) <= frame) landed_ = true;
}

void OtherAvatar::stand_up_pose() {
  world_ = saved_;
  seated_ = false;
  landed_ = false;
  parts(true, false, false, false);
  if (cfg_.body) cfg_.body->set_fishing_mode(false);
}

// ---------------------------------------------------------------- handler calls

void OtherAvatar::move_to(const Vec3& target, int mode) {
  const Vec3 pos = position();
  const float dx = target.x - pos.x, dz = target.z - pos.z;
  if (dx > -0.0001f && dx < 0.0001f && dz > -0.0001f && dz < 0.0001f) return;
  if (mode == 1) run_ = false;
  else if (mode == 2) run_ = true;
  if (sub_ == kEmote) set_anim(run_ ? 2 : 1, true);
  target_ = target;
  face(Vec3{dx, 0.0f, dz});
  if (!in_state(kMove)) request(kMove);
}

void OtherAvatar::move_complete(const Vec3& p, int mode) {
  const Vec3 pos = position();
  const float dx = p.x - pos.x, dz = p.z - pos.z;
  emote_on_stop_ = mode == 3;
  if (dx * dx + dz * dz < kArriveSq) {
    set_position(p);
    sub_ = kStop;
  } else {
    target_ = p;
    face(Vec3{dx, 0.0f, dz});
    if (!in_state(kMove)) request(kMove);
  }
}

// chair turned by pi; turn towards the chair's +Z; position = the
void OtherAvatar::take_chair(const render::Matrix& chair) {
  saved_ = chair;
  MyAvatar::rotate_about_up(saved_, kPi);
  face(row2(chair));
  set_position(trans(chair));
  chair_pending_ = true;
  sub_ = kTurning;
}

// the avatar matrix = the chair turned by pi (also), the animated rod.
void OtherAvatar::sit_on_chair(const render::Matrix& chair) {
  world_ = chair;
  MyAvatar::rotate_about_up(world_, kPi);
  saved_ = world_;
  if (cfg_.body) cfg_.body->set_fishing_mode(true);
}

void OtherAvatar::ready() {
  if (line_mode_ == 0) return;
  if (!in_state(kSeated)) request(kSeated);
  set_anim(6, false);
}

// (+: the rod, parts 0/1/1/1)
void OtherAvatar::cast() {
  if (!in_state(kCast)) request(kCast);
  if (cfg_.body) cfg_.body->set_fishing_mode(true);
  parts(false, true, true, true);
  set_anim(8, false);
}

void OtherAvatar::bite() {
  if (!in_state(kBite)) request(kBite);
  turn_to_cork();
  cast_world_ = world_;
}

void OtherAvatar::hook() {
  if (!in_state(kHook)) request(kHook);
  turn_to_cork();
  cast_world_ = world_;
}

void OtherAvatar::fight() {
  if (!in_state(kFight)) request(kFight);
  turn_to_cork();
  cast_world_ = world_;
}

void OtherAvatar::caught_state() {
  if (!in_state(kCaught)) request(kCaught);
  if (cfg_.body) cfg_.body->set_fishing_mode(true);
  parts(false, true, true, true);
  turn_to_cork();
  cast_world_ = world_;
}

// (the avatar part; the FLFish fields are G4b's)
void OtherAvatar::set_fish(int fish, float size) {
  // FIX3: FLFish part for this avatar: stores the size and its classes; state
  // 8 picks its show clip and the lifted fish by the size class.
  fishing::FishOnHook f;
  f.set_raw_size(size);
  fish_size_ = size;
  size_class_ = f.size_group;
  fish_ = fish;
  if (fish == kBossFish) return;
  if (anim_ != 0xD) {
    landed_ = false;
    world_ = cast_world_;
  }
}

void OtherAvatar::strike(int flag) {
  set_anim(0x12, false);
  strike_ = flag != 0 ? 2 : 3;
}

void OtherAvatar::motion(int m, int arg) {
  if (m >= 8 && m <= 10) cast();
  else if (m == 0x11) {
    if (cfg_.body) cfg_.body->hide_cork_and_line();
  } else if (m >= 0x14 && m <= 0x1B) fight();
  set_anim(m, arg != 0);
}

void OtherAvatar::finish(bool caught) {
  if (!caught && fish_ == kBossFish) {
    request(kStand);
    stand_up_pose();
  }
  if (!caught) {
    set_anim(0x1A, false);
    if (cfg_.body) cfg_.body->hide_cork_and_line();
  }
  result_ = caught ? 1 : 2;
}

// (other avatar): turned pi.
void OtherAvatar::rise(const render::Matrix& chair) {
  saved_ = chair;
  MyAvatar::rotate_about_up(saved_, kPi);
  request(kStand);
  stand_up_pose();
  chair_pending_ = false;
}

}  // namespace fc::objects
