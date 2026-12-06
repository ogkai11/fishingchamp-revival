// FLTensionArrow: the fight logic of the tension HUD (the fish's pull, the reel hits, the danger
// zone and the line HP). Sub-object at FLTensionSystem.
//
// ctor (constants), Init (FIGHTINGDATA.TXT via
// FightingData), Enable, Generate, Animate
// new pull pattern (+ side roll), size setup
// FightingReset. Model (all from the code above):
//   * The fish pulls the arrow around a dial: during a pattern of `pull_dur` seconds the pull
//     position goes linearly 0 -> `pull_amp`; the arrow vector (0,120) is rotated by
//     position/120 radians around the base vector. Side mirrors the rotation.
//   * A reel turn in the direction matching the side (avatar with side 1, with side
//     0) is a hit: the fish distance drops by ftol(slot0 + 0x20C) + bonus, the pull freezes for
//     0.03 s and the arrow swings back by (1 - t*33.3)*opp rad per frame; the swung vector becomes
//     the new base; afterwards the pattern continues with the remaining amplitude and duration.
//   * Danger: arrow HUD y = v.y + 120 + 244 below 0x180 - 8 (= cos(angle) < 0.1). Every 0.1 s in
//     danger the line HP (slot 4) drops by 1; at 0 the fight is lost avatar
//   * Patterns: Generate starts a new one when its timer (LeCTimer in the original, accumulated
//     frame time here, A-GC-05) reaches the duration: 70 % keep/"hold" rolls, else the side is
//     re-rolled from FISH (f510c); duration = lo + rand in [ftol(f510a), ftol(f510b)];
//     amplitude = speed_mul * (FISH f5109 + size-tier bonus).
#pragma once

#include <cstdint>

#include "engine/core/msvc_rand.h"
#include "fl_data/fighting_data.h"
#include "fl_objects/fishing/fishing_events.h"
#include "fl_objects/fishing/fish_on_hook.h"
#include "fl_objects/tension/fight_table.h"

namespace fc::tension {

// The FISH.FOB columns the arrow reads (FLItemManager, stride 0x70).
struct FishFightColumns {
  float f5109 = 0.0f;           // base pull amplitude
  float f510a = 0.0f;           // pattern duration low (s)
  float f510b = 0.0f;           // pattern duration high (s)
  std::uint16_t f510c = 0;      // side behaviour
};

// Everything outside the arrow that its update reads or writes.
struct ArrowContext {
  int* turn_a = nullptr;         // avatar (cleared by the arrow)
  int* turn_b = nullptr;
  fishing::FishOnHook* fish = nullptr;
  int* player_hp = nullptr;      // (get / set, clamped to max)
  int player_max_hp = 0;
  int game_state = 7;            // FLApp: 6 tutorial, 7 main game
  int control_scheme = 0;
  bool input_enabled = true;     // avatar (cue sounds play only when it is 0)
  bool space_hint_done = false;
  MsvcRand* rng = nullptr;
  fishing::Events* ev = nullptr;
  // Out:
  bool lost = false;             // called: the avatar must run
  bool turn_event = false;       // requested (fish turn: round-1 triggers)
};

class TensionArrow {
 public:
  TensionArrow();

  // (logic part): FIGHTINGDATA values (Reply_* also go to the MainGame proc).
  void init(const data::FightingData& fd);
  // Enable(1)/Disable(0).
  void enable(bool on, const FishFightColumns& fish, FightTable* table, MsvcRand& rng);
  // visible flag.
  void set_visible(bool v) { visible_ = v ? 1 : 0; }
  // at the bite: raw size, fish id, size tier, base pull, distance.
  void setup_fish(float raw_size, int fish_id, float fish_f5109, const fishing::FishOnHook& fish);
  // (W/UP held = 1 -> speed_mul = W-FishSpeed, released = 0 -> 1.0).
  void set_speed_key(bool held);
  // FightingReset.
  void fighting_reset();
  // Generate: returns false when disabled (the whole system then skips Animate).
  bool generate(float dt, const FishFightColumns& fish, ArrowContext& ctx);
  bool animate(float dt, ArrowContext& ctx);

  // ---------------------------------------------------------------- state (original offsets)
  int active_ = 0;
  int visible_ = 0;
  int hit_ = 0;             // hit pause running
  int hold_ = 0;            // pattern "hold" mode
  int turn_ = 0;            // fish turn pending
  int danger_ = 0;          // arrow in the danger zone
  int special_ = 0;         // fast-drain mode (only ever cleared in this exe)
  float since_turn_ = 0;
  float reel_speed_ = 0;    // 0.3 .. 1.6 from the time between turns (HUD)
  float pull_t_ = 0;
  float pull_dur_ = 0;
  float pull_amp_ = 0;
  float pull_pos_ = 0;
  float period_ = 0;        // pattern period (Generate timer)
  float base_pull_ = 0;     // FISH f5109 + size tier bonus
  float opp_in_ = 0;        // (size + base_pull) * 0.04545
  float size_ = 0;          // raw bite size
  float hit_t_ = 0;
  float speed_mul_ = 1.0f;
  float extra_gain_ = 0;    // (never written in this exe: 0)
  float distance_ = 0;      // copy of the fish distance
  float angle_ = 0;         // pull angle (rad)
  float strength_ = 0;      // slot0 real (8 in the tutorial)
  float opp_base_ = 17.0f;
  float last_gain_ = 0;
  float bonus_ = 0;         // pending turn bonus
  float danger_t_ = 0;
  float hp_ = 0;            // line HP shown
  float max_hp_ = 0;
  float score_ = 0;         // sum of gains (FightingFinishReq ftol_u32)
  float special_t_ = 0;
  int tier_ = 0;
  int hold_count_ = 0;
  int side_ = 0;            // 0 / 1
  int fish_id_ = 0;
  int danger_y_ = 0x180;
  int round_ = 0;           // fight-table slot
  float gen_elapsed_ = 0;   // LeCTimer (accumulated frame time here)
  int gen_armed_ = 0;
  float gen_period_ = 0;
  int gen_repeats_ = 0;
  float progress_ = 0;      // elapsed / period (HUD)
  int hit_flag_ = 0;
  float total_gain_ = 0;    // (system; UpdateMonsterHpReq)
  float vx_ = 0, vy_ = 120; // displayed arrow vector
  float bx_ = 0, by_ = 120; // base vector
  float hud_x_ = 0, hud_y_ = 0;  // HUD position
  float opp_ = 0;           // (a global in the original)
  FightTable* table_ = nullptr;
  data::FightingData fd_{};

 private:
  void new_pattern(const FishFightColumns& fish, ArrowContext& ctx);
  void core(float dt, ArrowContext& ctx);
};

// side roll from FISH.
bool roll_side(std::uint16_t f510c, MsvcRand& rng);

}  // namespace fc::tension
