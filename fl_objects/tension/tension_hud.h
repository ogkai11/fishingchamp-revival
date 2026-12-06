// The HUD parts of FLTensionSystem besides the arrow: their state and update math only
// (sprite frames, sizes, positions). Drawing is G4b's job (TB_BASE_000, TB_FISH_000-015,
// TB_ROUND_000, TB_COMBO_000-004, TB_CONTROL_LINE in Interface.IGD).
//
//   Status dial (TB_BASE_000) init gen anim reset
//   Bar control line init gen anim (draw)
//   FishFace fish face 0..15 init gen anim reset
//   Round round banner + reel knob init gen anim reset
//   Combo hit sparks init gen anim reset
// Combo is pure decoration (spark sprites spawned from the face position); only its enable flag
// is kept here, its sprite paths stay with G4b (A-GC-08).
#pragma once

#include <cstdint>

#include "engine/core/msvc_rand.h"
#include "fl_objects/fishing/fishing_events.h"

namespace fc::tension {

struct StatusHud {  // FLTensionStatus
  int enabled = 0;
  int visible = 0;
  int pulse = 0;          // pulse animation running
  float pulse_t = 0;
  float wobble_t = 0;
  int pulse_type = 0;
  int pulse_frame = 0;
  int wobble_frame = 0;
  float x = 0, y = 0;     // position (wobble table)
  float w = 128, h = 256;
  void reset();
  void start_pulse(int type) {  // writers not traced; API for G4b
    pulse = 1;
    pulse_type = type;
    pulse_frame = 0;
    pulse_t = 0;
  }
  void animate(float dt);
};

struct BarHud {  // FLTensionBar (four control-line quads; animate only sets their alpha flag)
  int enabled = 0;
  int visible = 0;
  void animate(float) {}
};

struct FishFaceHud {  // FLFishFaceAni
  int enabled = 0;
  int visible = 0;
  int frame_count = 0;
  int phase = 0;         // 0 playing the mood frames, 1 holding
  int locked = 0;
  int zoom = 0;
  float t = 0;
  float wobble_t = 0;
  int mood = 0;          // 0..4 (0..2 from the distance, 3 angry, 4 special)
  int size_index = 0;
  int wobble_frame = 0;
  int sprite = 0;        // current TB_FISH_%03d frame (index)
  float x = 0, y = 0, w = 184, h = 184;
  void reset();
  // `distance_pct` = fish distance * 100 / distance0.
  void animate(float dt, float distance_pct);
  void trigger(int p, fishing::Events* ev);  // (round trigger 3)
  void anger();
  // mood 7 when b != 0, else a + 4 (its images loaded into), the
  // first image, frames restarted, locked. FIX6: the critical hit and the fish skill.
  void set_mood(int a, int b);
  void unlock(int a) { locked = a == 0 ? 1 : 0; }
};

struct RoundHud {  // FLTensionRound
  int enabled = 0;     // (Generate)
  int visible = 0;
  int type = 0;
  int frame = 0;
  int active = 0;
  float t = 0;
  double knob_angle = 0;  // reel angle to apply to the knob sprite
  float knob_applied = 0; // the last knob rotation applied (visual)
  void reset();
  void trigger(int p);
  void animate(float dt);
};

struct ComboHud {
  int enabled = 0;
  int visible = 0;
};

// face mood from the remaining distance in percent.
int face_mood_for(float distance_pct);

}  // namespace fc::tension
