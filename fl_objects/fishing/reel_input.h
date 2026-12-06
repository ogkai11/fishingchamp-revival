// Reel ("crank") input during the fight, for both control schemes (R02 §5.5).
//
// A unit-ish vector on the MainGame proc (reset to (0,120)) is
// turned by the reel input; completing the four quadrant flags in one direction is a turn, which
// sets avatar (direction 0) or (direction 1); converts those to the
// arrow's flags and plays sound 0x12.
//   * scheme 0 (keyboard): MainGame update rotates the vector by
//     +dt*Reply_Kebord (A / LEFT / left mouse button -> direction 0) or
//     -dt*Reply_Kebord (D / RIGHT / right mouse button -> direction 1); no key ->
//     direction -1. Detection (schemes 0 and 2).
//   * scheme 1 (mouse): track the cursor around an anchor with a 30 px
//     dead zone; each quadrant step rotates the vector by +-Reply_Mouse and updates the avatar's
//     quadrant state machine.
// The original code is transcribed branch by branch (including its use of the avatar's mouse
// quadrant inside the keyboard detector, A-GC-06).
#pragma once

#include <array>
#include <cstdint>

#include "fl_objects/fishing/fishing_events.h"

namespace fc::fishing {

struct ReelProc {  // FLMainGameProc fields
  float vx = 0.0f, vy = 120.0f;
  float pvx = 0.0f, pvy = 120.0f;
  double reply_keyboard = 0.0;      // (FIGHTINGDATA Reply_Kebord)
  double reply_mouse = 0.0;         // (Reply_Mouse)
  double step = 0.0;                // rotation applied this frame
  int dir = -1;                     // -1 none, 0, 1
  int quad = 0;
  int prev_quad = 0;
  int lbutton = 0;                  // (MainGame mouse handler)
  int rbutton = 0;
};

struct ReelAvatar {  // FLMyAvatar fields
  int anchor_x = 0, anchor_y = 0;
  int raw_x = 0, raw_y = 0;         // LeInputDI8 mouse X/Y at the anchor
  int mouse_quad = 0;
  int mouse_prev_quad = 0;
  int turn0 = 0;                    // full turn, direction 0
  int turn1 = 0;                    // full turn, direction 1
  std::array<int, 4> f0{};          // quadrant flags, direction 0
  std::array<int, 4> f1{};          // quadrant flags, direction 1
  int turn_a = 0;                   // (read by the arrow)
  int turn_b = 0;
};

struct ReelKeys {
  bool left = false;   // DIK_A (0x1E) or DIK_LEFT (0xCB) down
  bool right = false;  // DIK_D (0x20) or DIK_RIGHT (0xCD) down
};

// (scheme 0 part, lines with 0x57F8): rotate the reel vector. Returns the angle
// handed to the round knob.
double reel_keyboard_rotate(ReelProc& p, float dt, const ReelKeys& keys);

// reset at S6 begin (anchor = cursor, raw anchor = mouse X/Y).
void reel_reset(ReelAvatar& a, int cursor_x, int cursor_y, int mouse_x, int mouse_y);

// keyboard-scheme detector. `ev` receives the reel sound 0x11.
void reel_detect_keyboard(ReelAvatar& a, ReelProc& p, Events* ev);

// mouse-scheme detector., mouse = the
// LeInputDI8 X/Y. `tutorial_step6` &&.
void reel_detect_mouse(ReelAvatar& a, ReelProc& p, int cursor_x, int cursor_y, int mouse_x,
                       int mouse_y, bool tutorial_step6, Events* ev);

// (reel part): run the detector of the scheme, then convert a finished turn into
// the arrow flag + sound 0x12. Returns true when a turn was registered this frame.
bool reel_fight_input(ReelAvatar& a, ReelProc& p, int scheme, int cursor_x, int cursor_y,
                      int mouse_x, int mouse_y, Events* ev);

inline void reel_clear_turns(ReelAvatar& a) {
  a.turn1 = 0;
  a.turn0 = 0;
}

}  // namespace fc::fishing
