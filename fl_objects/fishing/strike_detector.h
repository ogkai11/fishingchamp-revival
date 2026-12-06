// The hook-set ("strike") detector of the local avatar, as a pure function.
//
// FLMyAvatar strike check (runs every frame while animation 0xF plays and
// is set). Code evidence (original code):
//   * idle: per-frame mouse speed v = max(|dx|,|dy|) / dt from the cursor
//     (vs the previous); v > 700 arms; the previous
//     position is then updated.
//   * Space pressed (DIK 0x39, "pressed" = LeInputDI8) or the tutorial button:
//     v = 1000, armed, and the 0.1 s window accumulator is set to 0.1 so the
//     decision happens this frame.
//   * armed: below 0.1 s nothing happens; else v = max(|dx|,|dy|) / acc with
//     dx/dy measured from the position stored when arming (the code does not update it while
//     armed), then:
//       v < 700           -> stay armed, accumulator 0
//       700 <= v < 1000   -> level < 11: back to idle (retry); else result 3 (fail)
//       v >= 1000 -> f = current frame of the CORK clip (on the cork model,
//                            30 fps frames, docs/formats/i3d.md §5); hook (result 2)
//                            when window.min < f < window.max (table, FILD ints),
//                            else level < 11: back to idle; else result 3 (fail).
//     Report R02 §5.4 called f "a random float"; the code shows it is the cork animation
//     frame, so a strike is judged against the cork's bite animation (A-GC-01).
//   * result 2 or 3 goes to, which sends StrikeFishTrade(objid, result == 2).
#pragma once

#include <cstdint>

#include "fl_objects/fishing/fishing_tables.h"

namespace fc::fishing {

// The detector's persistent state (offsets of FLMyAvatar / the global accumulator).
struct StrikeState {
  int mode = 0;          // 0 idle, 1 armed (2 hooked / 3 failed are written)
  float acc = 0.0f;      // (a global in the original)
  int prev_x = 0;
  int prev_y = 0;
  float strike_frame = -1.0f;  // cork frame at the strong strike (-1 = none)
};

struct StrikeInput {
  int mouse_x = 0, mouse_y = 0;
  float dt = 0.0f;               // FLApp elapsed seconds
  bool space_pressed = false;    // DIK_SPACE "pressed"
  bool tutorial_button = false;  // (tutorial only)
  int level = 1;                 // player level
  float cork_frame = 0.0f;       // on the cork model
  // Strike window row ((A*3+B)*7+C) of the current cork clip (avatar).
  int cork_a = 0, cork_b = 0, cork_c = 0;
};

enum class StrikeOutcome {
  kNone,     // nothing decided this frame (idle, or armed and waiting for the 0.1 s window)
  kArmed,    // a fast movement armed the detector this frame
  kRetry,    // level < 11 beginner rule: back to idle without failing
  kFail,     // result 3: StrikeFishTrade flag 0
  kHook,     // result 2: StrikeFishTrade flag 1
};

struct StrikeResult {
  StrikeOutcome outcome = StrikeOutcome::kNone;
  float speed = 0.0f;          // the v that was classified (0 when none)
  bool strong = false;         // v >= 1000 (window test made)
  float window_min = 0, window_max = 0;  // the row used (as floats, FILD)
  // Hint for levels 11..20 in the main game (on fail): 2 = "too late"
  // (frame >= min and min != -1), 1 = otherwise. 0 = no hint.
  int fail_hint = 0;
};

// Window row for a cork clip, read from the exe table. Out-of-range indexes give
// {-1,-1} (the original would read neighbouring data; no shipped clip produces one).
tables::WindowRaw strike_window(int a, int b, int c);

// (from the line after the cork-clip prelude). Advances `st` and returns what
// happened. Does not send anything: kHook/kFail map to.
StrikeResult strike_step(StrikeState& st, const StrikeInput& in);

}  // namespace fc::fishing
