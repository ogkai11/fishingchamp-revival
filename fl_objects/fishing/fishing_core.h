// FLMyAvatar fishing logic, headless: the state machine S2..S13 (FSM table
// stride 0x20: begin +8, update, end; filled by the ctor),
// the click handler, the network-reply hooks, the fight input and the tension system.
//
// State table (addresses from the ctor, R02 §5.2 extended; S7..S13 decoded in this lane):
//   S0 / - standing (G3)
//   S1 / - walk, turn, sit (G3)
//   S2 seated: FishingReadyReq, aim, cast on click
//   S3 cast animation, cork floating, waiting
//   S4 bite: cork clips + strike detector
//   S5 / - hook set, FightingStartTrade
//   S6 fight (tension system, reel input, finish)
//   S7 rise from the chair (anims 0x1C, 0x1D) -> S0
//   S8 show the catch (lift anims 0x1E..0x25)
//   S9 / - anim 0x3A then S0
//   S10 bait collecting (anims 0x29..0x2E, CollectBaitFinishReq)
//   S11 anims 0x26..0x28 then 0x2C..0x2E, then S0
//   S12 emotes 0x2F..0x35, then S0
// SetState only records a pending state; the driver runs
// end(old), begin(new) and then update(new) in the same frame.
// Tutorial-only branches (true) are not ported (tutorial = later phase L7).
#pragma once

#include <bitset>
#include <cstdint>

#include "engine/core/msvc_rand.h"
#include "fl_data/fighting_data.h"
#include "fl_objects/fishing/aim.h"
#include "fl_objects/fishing/anim_port.h"
#include "fl_objects/fishing/cork_bite.h"
#include "fl_objects/fishing/fight_params.h"
#include "fl_objects/fishing/fish_on_hook.h"
#include "fl_objects/fishing/fishing_events.h"
#include "fl_objects/fishing/reel_input.h"
#include "fl_objects/fishing/strike_detector.h"
#include "fl_objects/tension/tension_system.h"

namespace fc::data {
struct FishTable;
struct CorkTable;
}  // namespace fc::data

namespace fc::fishing {

enum FishingState : int {
  kStand = 0, kWalk = 1, kSeated = 2, kCast = 3, kBite = 4, kHookSet = 5, kFight = 6,
  kRise = 7, kLift = 8, kState9 = 9, kCollectBait = 10, kState11 = 11, kEmote = 12, kState13 = 13,
};

// DIK codes used by the fishing code (engine/platform/dik.h has the full list).
namespace dik {
inline constexpr int kW = 0x11, kS = 0x1F, kA = 0x1E, kD = 0x20, k1 = 0x02, kSpace = 0x39,
                     kUp = 0xC8, kDown = 0xD0, kLeft = 0xCB, kRight = 0xCD;
}

struct FrameInput {
  float dt = 0.0f;                 // FLApp elapsed seconds (app)
  int cursor_x = 0, cursor_y = 0;  // mouse position: avatar and LeInputDI8 X/Y
  bool lbutton_down = false;       // MainGame mouse message 3
  bool lbutton_up = false;         // message 4 -> click handler
  bool rbutton_down = false;       // message 6
  bool rbutton_up = false;         // message 7
  std::bitset<256> key_down;       // LeInputDI8 keyboard
  std::bitset<256> key_pressed;    // LeInputDI8 keyboard (one shot, consumed by the reader)
  std::uint32_t wall_time = 0;     // time(NULL) for the original's srand(time()) sites
  float game_hour = 12.0f;         // (ThrowCorkReply chemilight tip)
  bool aim_facing_positive = true; // sign test of the aim (camera-dependent)
};

struct PlayerStats {
  int level = 1;
  int s0 = 0, s1 = 0, s2 = 0, s3 = 0;    // (2C0/2E0/300)
  int hp = 100;
  int max_hp = 100;
};

struct FishingConfig {
  const data::FishTable* fish = nullptr;  // FISH.FOB (FLItemManager)
  const data::CorkTable* cork = nullptr;  // CORK.FOB
  data::FightingData fighting;            // FIGHTINGDATA.TXT
  std::int32_t object_id = 1;
  int char_type = 0;                      // (0..3)
  int costume = 0;                        // (0x1E casts like the boss)
  int cork_index = 1;                     // equipped float -> CORK.FOB row (1-based)
  int control_scheme = 0;                 // 0 keyboard (+mouse buttons), 1 mouse circle
  int game_state = 7;                     // FLApp (7 main game)
  bool beginner_flag = false;
  // Cast geometry stand-in (G4a replaces it with the picked point):
  // cast point = origin + distance * (sin(yaw + angle), cos(yaw + angle)).
  float origin_x = 0.0f, origin_z = 0.0f, base_yaw = 0.0f, cast_distance = 8.0f;
};

// The keep-net record of FightingFinishReply status 1 for G4b's result panel.
struct CatchRecord {
  std::uint32_t fish_id = 0;
  float length_cm = 0.0f;
  std::uint32_t caught_time = 0;
  std::uint32_t value = 0;
  std::uint8_t category = 0, slot = 0;
  std::int32_t reward_item_key = 0;
};

// HUD values G4b draws (snapshot after update()).
struct FishingHud {
  float aim_angle = 0.0f;
  float arrow_x = 0.0f, arrow_y = 0.0f, arrow_angle = 0.0f;
  int danger = 0, side = 0;
  float line_hp = 0.0f, max_hp = 0.0f;
  float fish_distance = 0.0f, fish_distance0 = 0.0f;
  float pull_progress = 0.0f, reel_speed = 0.0f;
  int face_sprite = 0, face_mood = 0;
  float reel_vx = 0.0f, reel_vy = 0.0f;
  int round_frame = 0;
};

class FishingCore {
 public:
  FishingCore(const FishingConfig& cfg, AnimationPort& anim, std::uint32_t seed = 1);

  // One frame: mouse messages, MainGame fight keys, FSM driver, tension
  // animate (avatar update when). Appends to `out`.
  void update(const FrameInput& in, Events& out);

  // ---- entry points from other code
  // End of S1 (seated, sit animation 6 playing): request S2 (G3 wires the real S1).
  void enter_seated(Events& out);
  // ThrowCorkReply.
  void on_throw_cork_reply(std::uint8_t status, float game_hour, bool has_chemilight, Events& out);
  // BiteFishNotify for the local player.
  void on_bite(std::int32_t object_id, std::uint32_t a, std::uint32_t fish_id, float size, Events& out);
  // StrikeFishReply.
  void on_strike_reply(const StrikeReplyData& r, Events& out);
  // FightingFinishReply (status 1 caught, 2 lost + stand up, else lost/stay).
  void on_fighting_finish_reply(std::uint8_t status, const CatchRecord& rec, Events& out);
  // Vcall: leave fishing to S0 (rise-chair flow, panels hidden).
  void stand_up(Events& out);
  // Activity states (avatar virtuals):
  //   S10 bait collecting: (sent in CollectBaitFinishReq), result clip 0..2
  //   S11: end variant 0..2, extra-clip flag
  //   S12 emote: emote id 10..16 (0x2F..0x35)
  //   S13: reaction 1/2 (clips 0x2D/0x2E once leaves 3)
  void start_activity(int state, int a, int b = 0);
  void set_activity_value(int a, int b) {  // later updates of the same fields (replies)
    act_a_ = a;
    act_b_ = b;
  }
  int activity_count() const { return act_count_; }  // (S10 counter, HUD)
  void set_walk_substate(int a4) { sub_a4_ = a4; }   // written by G3's S1
  bool busy() const { return busy_ != 0; }

  // ---- observers
  int state() const { return state_; }
  int pending_state() const { return pending_; }
  int anim() const { return anim_; }
  const FishOnHook& fish() const { return fish_; }
  const PlayerStats& player() const { return player_; }
  PlayerStats& player() { return player_; }
  const tension::TensionSystem& tension() const { return tension_; }
  tension::TensionSystem& tension() { return tension_; }
  const StrikeState& strike() const { return strike_; }
  const CorkBiteState& cork() const { return cork_; }
  const ReelAvatar& reel() const { return reel_; }
  const ReelProc& reel_proc() const { return reel_proc_; }
  const CatchRecord& last_catch() const { return last_catch_; }
  int fight_result() const { return result_; }
  bool fight_over() const { return fight_over_ != 0; }
  float fight_seconds() const { return fight_s_; }      // rewrite only (FIX4)
  bool tension_running() const { return tension_on_ != 0; }
  float aim_angle() const { return aim_angle_; }
  // G4a read-only views for the visuals (FLFishLine / FLBaseAvatar placement).
  int line_mode() const { return line_mode_; }          // (0..2 rod->cork, 3..4 fish, 5 lift, 6 off)
  bool cork_landed() const { return cork_landed_ != 0; }  // (cast world in use)
  float cast_x() const { return cast_x_; }
  float cast_z() const { return cast_z_; }
  CastEquipment& equipment() { return equip_; }
  FishingHud hud() const;
  MsvcRand& rng() { return rng_; }
  // Cast point override for G4a (picked water point), avatar.
  void set_cast_point(float x, float z) {
    cast_x_ = x;
    cast_z_ = z;
    cast_point_set_ = true;
  }

  // ---- G4b: what the fight UI (FlCFightingContol / FlCFightingCombo) and MainGame reach
  // Avatar from outside the tension system: the fight's STAND UP give-up
  // (in S6) and the line break of FlCFightingContol's tick (5 s at
  // tension 450). Only while the fight runs (S6). True when FightingFinishReq(0) went out.
  bool give_up(Events& out);
  // FIX6: FLTensionSystem (the '1' key's critical hit, FlCFightingContol via
  // avatar; damage = focus power * (3 tier + 2)) and (the fish
  // skill at 100 fish gee). Only while the tension system is enabled; -1 otherwise.
  int critical(int tier, Events& out);
  int fish_skill(int a, int b, Events& out);
  // (control scheme; registry bUsePoll / options).
  int control_scheme() const { return cfg_.control_scheme; }
  void set_control_scheme(int s) { cfg_.control_scheme = s; }
  const FishingConfig& config() const { return cfg_; }
  // MainGame (FlCFightingContol writes Reply_Kebord / Reply_Mouse).
  ReelProc& reel_proc_mut() { return reel_proc_; }
  // (space-hint armed: FlCFightingCombo OnShow / per pattern) and
  // (Space pressed this pattern: the combo timing check).
  void set_space_hint(int on) { space_hint_ = on; }
  void set_space_done(int on) { space_done_ = on; }
  int space_hint() const { return space_hint_; }
  int space_done() const { return space_done_; }
  // Debug / test path (G4b scenarios before G4a's cork model): act as if the strike detector
  // hooked the fish right now (result 2) while the bite clips run (S4). False otherwise.
  bool debug_force_hook(Events& out);

 private:
  // driver
  void set_state(int s);
  void run_fsm(Events& out);
  void begin(int s, Events& out);
  void tick(int s, Events& out);
  void end(int s, Events& out);
  // states
  void s2_begin(Events& out);
  void s2_update(Events& out);
  void s3_begin(Events& out);
  void s3_update(Events& out);
  void s3_end(Events& out);
  void s4_begin(Events& out);
  void s4_update(Events& out);
  void s4_end(Events& out);
  void s5_begin(Events& out);
  void s5_update(Events& out);
  void s6_begin(Events& out);
  void s6_update(Events& out);
  void s6_end(Events& out);
  void s7_begin(Events& out);
  void s7_update(Events& out);
  void s8_begin(Events& out);
  void s8_update(Events& out);
  void s8_end(Events& out);
  void s10_update(Events& out);
  void s11_update(Events& out);
  // helpers
  void play(int id, bool loop, Events& out);
  void motion(int id, Events& out);
  void visibility(int bait, int cork, int aux, int line, Events& out);
  bool playing() const { return anim_port_->avatar_playing(); }
  void click(Events& out);
  bool cast(Events& out);
  void strike_check(Events& out);
  void strike_result(int result, Events& out);
  void strike_grade(float mn, float mx, float f, Events& out);
  void finish(int win, Events& out);
  void fight_cleanup(Events& out);
  void fighting_reset();                // incl. MainGame/avatar side effects
  void fight_input(Events& out);
  void main_game_fight_keys(Events& out);  // fight block
  void animate_tension(Events& out);
  tension::FishFightColumns fish_columns() const;
  bool pressed(int key);
  const data::FishRecord* fish_record(int id) const;

  FishingConfig cfg_;
  AnimationPort* anim_port_;
  MsvcRand rng_;
  PlayerStats player_;
  CastEquipment equip_;
  FishOnHook fish_;
  CorkBiteState cork_;
  StrikeState strike_;
  ReelProc reel_proc_;
  ReelAvatar reel_;
  tension::TensionSystem tension_;
  CatchRecord last_catch_;
  FrameInput in_;
  std::bitset<256> pressed_;  // the frame's unconsumed "pressed" latches

  int state_ = kStand;   // table current (entry +4)
  int pending_ = -1;     // entry +8
  int anim_ = -1;
  int line_mode_ = 6;
  int result_ = 0;
  int cast_style_ = 0;
  int lift_kind_ = 0;
  float s7_t_ = 0, s7_prev_ = 0;
  int cork_landed_ = 0;
  int strike_on_ = 0;
  int fight_over_ = 0;
  int tension_on_ = 0;
  int reply_flag_ = 0;
  int can_miss_ = 0;
  int casting_ = 0;
  float bob_t_ = 0, bob_period_ = 0;
  float monster_hp_t_ = 0;
  float fight_s_ = 0;                 // rewrite only (FIX4): seconds since S6 begin, logged at the finish
  int fight_turns_ = 0, fight_hits_ = 0;  // rewrite only (FIX4): reel turns / hits of this fight (log)
  float aim_angle_ = 0;
  int prev_x_ = 0, prev_y_ = 0;
  float cast_x_ = 0, cast_y_ = -0.2f, cast_z_ = 0;
  bool cast_point_set_ = false;
  int space_hint_ = 0, space_done_ = 0;
  int bite_panel_ = -1;                  // last state of the bite-cue panel (event dedup)
  int act_a_ = 0, act_b_ = 0;            // S10..S13 parameters (see start_activity)
  int act_count_ = 4;
  int busy_ = 0;
  int sub_a4_ = 0;                       // (S1 sub-state; 3 while S13 runs)
  float last_game_hour_ = 12.0f;
};

}  // namespace fc::fishing
