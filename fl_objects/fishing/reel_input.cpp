#include "fl_objects/fishing/reel_input.h"

#include <cmath>

#include "fl_objects/fishing/fishing_tables.h"
#include "fl_objects/fishing/orig_math.h"

namespace fc::fishing {

namespace {

bool all_set(const std::array<int, 4>& f) {
  for (int v : f) {
    if (v == 0) return false;
  }
  return true;
}
void zero(std::array<int, 4>& f) { f = {0, 0, 0, 0}; }
void snd(Events* ev) {
  if (ev) ev->push(Ev::kSound, 0x11, 0);  // reel click
}

// Quadrant of the reel vector (same).
void update_quadrant(ReelProc& p) {
  const float x = p.vx, y = p.vy;
  if (x > 0.0f && y < 0.0f) p.quad = 0;
  else if (x > 0.0f && y > 0.0f) p.quad = 1;
  else if (x < 0.0f && y > 0.0f) p.quad = 2;
  else if (x < 0.0f && y < 0.0f) p.quad = 3;
}

// Rotation used: (x, y) -> (c*x - s*y, s*x + c*y), sin/cos of the
// double angle on the x87 (fsin/fcos), stored to float.
void rotate(ReelProc& p, double a) {
  const double s = std::sin(a);
  const float sf = static_cast<float>(s);
  const double c = std::cos(a);
  p.pvx = p.vx;
  p.pvy = p.vy;
  const float ny = static_cast<float>(static_cast<double>(sf) * p.vx + c * p.vy);
  const float nx = static_cast<float>(c * p.vx - static_cast<double>(sf) * p.vy);
  p.vx = nx;
  p.vy = ny;
}

}  // namespace

double reel_keyboard_rotate(ReelProc& p, float dt, const ReelKeys& keys) {
  if (keys.right || p.rbutton != 0) {  // DIK 0x20 / 0xCD
    p.step = -(static_cast<double>(dt) * p.reply_keyboard);
    rotate(p, p.step);
    p.dir = 1;
    return p.step;
  }
  if (keys.left || p.lbutton != 0) {  // DIK 0x1E / 0xCB
    p.step = static_cast<double>(dt) * p.reply_keyboard;
    rotate(p, p.step);
    p.dir = 0;
    return p.step;
  }
  p.dir = -1;
  return 0.0;
}

void reel_reset(ReelAvatar& a, int cursor_x, int cursor_y, int mouse_x, int mouse_y) {
  a.anchor_x = cursor_x;
  a.anchor_y = cursor_y;
  a.raw_x = mouse_x;
  a.raw_y = mouse_y;
  a.mouse_prev_quad = 0;
  a.mouse_quad = 0;
  a.turn0 = 0;
  a.turn1 = 0;
  zero(a.f0);
  zero(a.f1);
}

void reel_detect_keyboard(ReelAvatar& a, ReelProc& p, Events* ev) {
  if (p.dir == -1) return;
  update_quadrant(p);
  const int k = orig::ftol(p.step * tables::kReelTurnFraction);
  if (0 < k) {
    zero(a.f0);
    a.turn0 = 1;
    return;
  }
  if (k < 0) {
    zero(a.f1);
    a.turn1 = 1;
    return;
  }
  auto& f0 = a.f0;
  auto& f1 = a.f1;
  const int cur = p.quad;
  const bool same_ok = (p.step <= tables::kReelSameQuadrantMax) &&
                       (tables::kReelSameQuadrantMin <= p.step);  // no turn
  auto turn_by_dir = [&] {
    if (p.dir != 0) {
      zero(f1);
      a.turn1 = 1;
      return;
    }
    zero(f0);
    a.turn0 = 1;
  };
  auto l17f = [&] {
    f1[2] = 1;
    f1[3] = 1;
    f0[1] = 0;
    f0[2] = 0;
    f0[3] = 0;
  };
  auto l5c4 = [&] {
    zero(f1);
    a.turn1 = 1;
  };
  switch (p.prev_quad) {
    case 0:
      if (cur != 1) {
        if (a.mouse_quad == 2) {
          snd(ev);
          p.prev_quad = 2;
          if (p.dir == 0) {
            f0[0] = 1; f0[1] = 1; f1[1] = 0; f1[2] = 0;
            return;
          }
          f1[0] = 1; f1[3] = 1; f0[2] = 0; f0[3] = 0;
          return;
        }
        if (cur == 3) {
          snd(ev);
          p.prev_quad = 3;
          if (p.dir == 0) {
            f0[0] = 1; f0[1] = 1; f0[2] = 1; f1[1] = 0; f1[2] = 0; f1[3] = 0;
            return;
          }
          f1[0] = 1; f0[3] = 0;
          return;
        }
        if (cur != 0) return;
        snd(ev);
        if (same_ok) return;
        if (p.dir == 0) {
          zero(f0);
          a.turn0 = 1;
          return;
        }
        zero(f1);
        a.turn1 = 1;
        return;
      }
      snd(ev);
      p.prev_quad = 1;
      if (p.dir == 0) {
        f0[0] = 1; f1[1] = 0;
        return;
      }
      f1[0] = 1;
      l17f();
      return;
    case 1:
      if (cur == 2) {
        snd(ev);
        p.prev_quad = 2;
        if (p.dir == 0) {
          f0[1] = 1; f1[2] = 0;
          return;
        }
        f1[0] = 1;
        if (all_set(f1)) {
          zero(f1);
          a.turn1 = 1;
        }
        l17f();
        return;
      }
      if (a.mouse_quad == 3) {
        snd(ev);
        p.prev_quad = 3;
        if (p.dir == 0) {
          f0[1] = 1; f0[2] = 1; f1[2] = 0; f1[3] = 0;
          return;
        }
        f1[0] = 1;
        if (!all_set(f1)) return;
        zero(f1);
        a.turn1 = 1;
        f1[1] = 1; f0[0] = 0; f0[3] = 0;
        return;
      }
      if (cur == 0) {
        snd(ev);
        p.prev_quad = 0;
        if (p.dir == 0) {
          f0[1] = 1; f0[2] = 1; f0[3] = 1; f1[0] = 0; f1[2] = 0; f1[3] = 0;
          if (!all_set(f0)) return;
          zero(f0);
          a.turn0 = 1;
          return;
        }
        f1[1] = 1; f0[0] = 0;
        if (!all_set(f1)) return;
        l5c4();
        return;
      }
      if (cur != 1) return;
      snd(ev);
      if (same_ok) return;
      turn_by_dir();
      return;
    case 2:
      if (cur == 3) {
        snd(ev);
        p.prev_quad = 3;
        if (p.dir == 0) {
          f0[2] = 1; f1[3] = 0;
          return;
        }
        f1[2] = 1; f1[1] = 1;
        if (all_set(f1)) {
          zero(f1);
          a.turn1 = 1;
        }
        f0[1] = 0; f0[0] = 0; f0[3] = 0; f1[0] = 1;
        return;
      }
      if (cur == 1) {
        snd(ev);
        p.prev_quad = 1;
        if (p.dir != 0) {
          f1[2] = 1; f0[1] = 0;
          return;
        }
        f0[2] = 1; f0[3] = 1;
        if (all_set(f0)) {
          zero(f0);
          a.turn0 = 1;
        }
        f1[3] = 0; f1[0] = 0; f1[1] = 0; f0[0] = 1;
        return;
      }
      if (a.mouse_quad == 0) {
        snd(ev);
        p.prev_quad = 0;
        if (p.dir == 0) {
          f0[2] = 1; f0[3] = 1; f1[0] = 0; f1[3] = 0;
          if (!all_set(f0)) return;
          zero(f0);
          a.turn0 = 1;
          return;
        }
        f1[1] = 1; f1[2] = 1; f0[0] = 0; f0[1] = 0;
        if (!all_set(f1)) return;
        l5c4();
        return;
      }
      if (cur != 2) return;
      snd(ev);
      if (same_ok) return;
      turn_by_dir();
      return;
    case 3:
      if (cur == 0) {
        snd(ev);
        p.prev_quad = 0;
        if (p.dir == 0) {
          f0[3] = 1; f1[0] = 0;
          if (!all_set(f0)) return;
          zero(f0);
          a.turn0 = 1;
          return;
        }
        f1[3] = 1; f1[2] = 1; f1[1] = 1; f0[2] = 0; f0[1] = 0; f0[0] = 0;
        if (!all_set(f1)) return;
        l5c4();
        return;
      }
      if (a.mouse_quad == 1) {
        snd(ev);
        p.prev_quad = 1;
        if (p.dir != 0) {
          f1[2] = 1; f1[3] = 1; f0[1] = 0; f0[2] = 0;
          return;
        }
        f0[3] = 1; f1[0] = 0; f1[1] = 0; f0[0] = 1;
        if (!all_set(f0)) return;
        zero(f0);
        a.turn0 = 1;
        return;
      }
      if (cur == 2) {
        snd(ev);
        p.prev_quad = 2;
        if (p.dir != 0) {
          f1[3] = 1; f0[2] = 0;
          return;
        }
        f0[3] = 1;
        if (all_set(f0)) {
          zero(f0);
          a.turn0 = 1;
        }
        f0[1] = 1; f1[0] = 0; f1[1] = 0; f1[2] = 0; f0[0] = 1;
        return;
      }
      if (cur != 3) return;
      snd(ev);
      if (same_ok) return;
      turn_by_dir();
      return;
    default:
      return;
  }
}

namespace {

// cursor quadrant tracking with a 30 px dead zone. Returns 0 (reset anchor x),
// 1 (reset anchor y), 2 (quadrant changed: reset both), 3 (nothing).
int mouse_quadrant_step(ReelAvatar& a, int cursor_x, int cursor_y, int mouse_x, int mouse_y,
                        bool b, int* dir) {
  const int dx = cursor_x - a.anchor_x;
  const int dy = cursor_y - a.anchor_y;
  const int rdx = mouse_x - a.raw_x;
  const int rdy = mouse_y - a.raw_y;
  switch (a.mouse_quad) {
    case 0:
      if ((dx < -0x1d) || (dy < 0x1f)) {
        if (dx < -0x1e) {
          if (dy < 0x1e) {
            if (!b && -6 < rdx) return 3;
            *dir = 1;
            a.mouse_quad = 3;
            return 2;
          }
          if (0x1e < dy) {
            a.mouse_quad = 2;
            return 2;
          }
        }
        if (0 < dx) return 0;
        if (dy < 0) return 1;
      } else if (b || 5 < rdy) {
        *dir = 0;
        a.mouse_quad = 1;
        return 2;
      }
      return 3;
    case 1:
      if ((dx < -0x1e) && (-0x1e < dy)) {
        if (!b && -6 < rdx) return 3;
        *dir = 0;
        a.mouse_quad = 2;
        return 2;
      }
      if ((-0x1e < dx) && (dy < -0x1e)) {
        if (!b && -6 < rdy) return 3;
        *dir = 1;
        a.mouse_quad = 0;
        return 2;
      }
      if ((dx < -0x1e) && (dy < -0x1e)) {
        a.mouse_quad = 3;
        return 2;
      }
      if (0 < dx) return 0;
      if (0 < dy) return 1;
      return 3;
    case 2:
      if ((dx < 0x1e) && (dy < -0x1e)) {
        if (!b && -6 < rdy) return 3;
        *dir = 0;
        a.mouse_quad = 3;
        return 2;
      }
      if (0x1e < dx) {
        if (-0x1e < dy) {
          if (!b && rdx < 6) return 3;
          *dir = 1;
          a.mouse_quad = 1;
          return 2;
        }
        if (dy < -0x1e) {
          a.mouse_quad = 0;
          return 2;
        }
      }
      if (dx < 0) return 0;
      if (0 < dy) return 1;
      return 3;
    case 3:
      if ((dx < 0x1f) || (0x1d < dy)) {
        if ((dx < 0x1e) && (0x1e < dy)) {
          if (b || 5 < rdy) {
            *dir = 1;
            a.mouse_quad = 2;
            return 2;
          }
        } else {
          if ((0x1e < dx) && (0x1e < dy)) {
            a.mouse_quad = 1;
            return 2;
          }
          if (dx < 0) return 0;
          if (dy < 0) return 1;
        }
      } else if (b || 5 < rdx) {
        *dir = 0;
        a.mouse_quad = 0;
        return 2;
      }
      return 3;
    default:
      return 3;
  }
}

}  // namespace

void reel_detect_mouse(ReelAvatar& a, ReelProc& p, int cursor_x, int cursor_y, int mouse_x,
                       int mouse_y, bool tutorial_step6, Events* ev) {
  int dir = -1;
  const int r = mouse_quadrant_step(a, cursor_x, cursor_y, mouse_x, mouse_y, tutorial_step6, &dir);
  if (r == 0) {
    a.anchor_x = cursor_x;
    a.raw_x = mouse_x;
  } else if (r == 1 || r == 2) {
    if (r == 1) {
      a.anchor_y = cursor_y;
    } else {
      a.anchor_x = cursor_x;
      a.anchor_y = cursor_y;
      a.raw_x = mouse_x;
    }
    a.raw_y = mouse_y;
  }
  if (dir == 0) rotate(p, -p.reply_mouse);
  else if (dir == 1) rotate(p, p.reply_mouse);
  else return;
  update_quadrant(p);
  auto& f0 = a.f0;
  auto& f1 = a.f1;
  switch (a.mouse_prev_quad) {
    case 0:
      if (a.mouse_quad == 1) {
        a.mouse_prev_quad = 1;
        f0[0] = 1; f1[1] = 0;
        return;
      }
      if (a.mouse_quad != 3) return;
      a.mouse_prev_quad = 3;
      f1[0] = 1; f0[3] = 0;
      break;
    case 1:
      if (a.mouse_quad == 2) {
        a.mouse_prev_quad = 2;
        f0[1] = 1; f1[2] = 0;
        snd(ev);
        return;
      }
      if (a.mouse_quad != 0) return;
      a.mouse_prev_quad = 0;
      f1[1] = 1; f0[0] = 0;
      snd(ev);
      if (!all_set(f1)) return;
      zero(f1);
      a.turn1 = 1;
      return;
    case 2:
      if (a.mouse_quad == 3) {
        a.mouse_prev_quad = 3;
        f0[2] = 1; f1[3] = 0;
        snd(ev);
        return;
      }
      if (a.mouse_quad != 1) return;
      a.mouse_prev_quad = 1;
      f1[2] = 1; f0[1] = 0;
      break;
    case 3:
      if (a.mouse_quad == 0) {
        a.mouse_prev_quad = 0;
        f0[3] = 1; f1[0] = 0;
        snd(ev);
        if (!all_set(f0)) return;
        zero(f0);
        a.turn0 = 1;
        return;
      }
      if (a.mouse_quad != 2) return;
      a.mouse_prev_quad = 2;
      f1[3] = 1; f0[2] = 0;
      break;
    default:
      return;
  }
  snd(ev);
}

// (reel part; the fish-94 UpdateMonsterHpReq timer is in FishingCore).
bool reel_fight_input(ReelAvatar& a, ReelProc& p, int scheme, int cursor_x, int cursor_y,
                      int mouse_x, int mouse_y, Events* ev) {
  if (scheme == 0 || scheme == 2) reel_detect_keyboard(a, p, ev);
  else reel_detect_mouse(a, p, cursor_x, cursor_y, mouse_x, mouse_y, false, ev);
  if (a.turn0 != 0) {
    a.turn_a = 1;
    reel_clear_turns(a);
    if (ev) ev->push(Ev::kSound, 0x12, 0);
    return true;
  }
  if (a.turn1 != 0) {
    a.turn_b = 1;
    reel_clear_turns(a);
    if (ev) ev->push(Ev::kSound, 0x12, 0);
    return true;
  }
  return false;
}

}  // namespace fc::fishing
