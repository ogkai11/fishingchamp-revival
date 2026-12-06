// The cork bite-pattern picker: which cork animation ("Cork_ABC") plays after a bite, and with
// it which strike window applies.
//
// (called from the strike check whenever the cork clip is missing or
// finished). Data: CORK.FOB (fl_data::CorkTable, FLItemManager).
//   * counts the cork clips left for this bite (2, reset by S4 end); 0 -> the
//     picker returns 0 and the strike check declares a late miss.
//   * alternates: 0 -> "nibble" branch (may show "Cork_0<kind><type>", no window),
//     1 -> the real bite "Cork_<A><B><C>" with a window row ((A*3+B)*7+C).
//   * A = cork type (pairs[cork-1].first), base = pairs[cork-1].second, rec = records[fish][class]
//     where class 0..5 comes from the raw bite size (10.99/30.99/50.99/80.99/150.99).
//   * B (kind) from rand()%100 against records[fish][6+3*class] / [7+3*class]; C = 4 - clamp(rec -
//     base, -3, 3) for kind 1, else C = 1.
// Both branches first read "Space pressed" (DIK 0x39) and discard it, which consumes the key
// latch for this frame (the strike check then does not see that press).
#pragma once

#include <cstdint>
#include <string>

#include "engine/core/msvc_rand.h"

namespace fc::data {
struct CorkTable;
}

namespace fc::fishing {

struct CorkBiteState {
  int a = 0;            // cork type (0 while a nibble clip plays)
  int b = 0;            // bite kind 1..3
  int c = 0;            // strength 1..7 (or the cork type for nibbles)
  int nibble_kind = 0;
  int toggle = 0;       // 0 = next is the nibble branch, 1 = next is the bite
  int remaining = 2;    // (avatar ctor, S4 end)
  int base = 0;
  int rec = 0;
  float win_min = 0.0f, win_max = 0.0f;  // (copy of the window row)
};

struct CorkPickInput {
  int cork_index = 1;     // avatar: 1-based CORK.FOB row of the equipped float (G4a wires it)
  int fish_id = 0;
  float raw_size = 0.0f;  // fish (BiteFishNotify size)
  int level = 1;
  int game_state = 7;     // FLApp (6 tutorial, 7 main game)
  bool beginner_flag = false;  // avatar (loop the bite clip for beginners)
};

struct CorkPick {
  int result = 0;           // the original's return value: 1 ok, 0 = no clip (late miss / error)
  std::string clip;         // last clip requested ("Cork_113", "Cork_012", ...); empty if none
  bool loop = false;        // set by the picker
  bool space_consumed = false;
  int hint_strength = -1;   // for levels 11..20 in the main game, -1 = none
};

// `clip_exists` stands in for succeeding (the cork model has the clip). Pass nullptr to
// accept every name.
CorkPick pick_cork_clip(CorkBiteState& st, const data::CorkTable& cork, const CorkPickInput& in,
                        MsvcRand& rng, bool (*clip_exists)(const std::string&) = nullptr);

// The raw-size class 0..5 used for CORK records.
int cork_size_class(float raw_size);

}  // namespace fc::fishing
