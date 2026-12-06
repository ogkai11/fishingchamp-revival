// The bait collection and cooking handlers of TCPacketHandlerItem.cpp (phase L3), their senders
// and the client-side rules around them. Each function names the original it ports; state goes
// to GameGlobals::cook (CookClient), avatar/UI reactions to ClientApp::cook_event.
//
//   0x0228 CollectBaitStartNotify avatar, bait state
//   0x022A CollectBaitFinishNotify avatar (0 / 1 / 2)
//   0x022B CollectBaitFinishReply reward -> temporary inventory, UI 0x2082104
//   0x022F StartCookingReply kind, key, cooking state + frame,
//                                              the cooked keep-net slot is cleared
//   0x0230 StartCookingNotify the avatar's cooking state
//
// Senders: CollectBaitStartReq (from the idle state), CollectBaitFinishReq
// (bait state), StartCookingReq (the "Start cooking?" OK),
// FinishCookingReq (cooking frame).
#pragma once

#include <cstdint>

#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/game_globals.h"
#include "fl_network/send_message.h"

namespace fc::net {

// Replaces the stubs of the six messages above (register_client_packets must have run).
void register_cook_handlers(NetClient& net, GameGlobals& g, ClientApp& app);

// (idle state, after the bait-spot box test): with a reward
// pending (FLApp) the client prints GAMEIN 0x1C "Item has not been processed." and sends
// nothing. Returns 0 when the request may go out, else that GAMEIN id.
int bait_start_gate(const GameGlobals& g);
SendResult send_collect_bait_start(NetClient& net, GameGlobals& g, std::int32_t time_ms);
// case 0x2A (BC002 played times): ^ key.
SendResult send_collect_bait_finish(NetClient& net, const GameGlobals& g);

// command 2 (FLCTemporaryInven_Frame "take"): the pending record of container 8
// goes to bag 1 (category < 8), 2 (< 0x0E) or 4 (0x11), into that bag's first free slot
// with ItemMoveReq(bag, slot, 8, record); then FLApp
// and the frame hides. No free slot: box 0x2089000 with GAMEIN 0x0C and nothing sent (returns
// kDropped and sets `*box_text` = 0x0C); kDropped too when nothing is pending. (The chat line
// is the UI phase's.)
SendResult send_take_temp_item(NetClient& net, GameGlobals& g, int* box_text = nullptr);

// @ (keep-net panel, a fish clicked with the cooking flag): what the click
// does. kNotHere: not in a cooking area (the click picks the fish up instead); kBusy: avatar
// set (nothing); kPending: a reward is pending (chat GAMEIN 0x1C); kAsk: the confirm box
// 0x2089100 with GAMEIN 0xC7 "Start cooking?".
enum class CookGate { kNotHere, kBusy, kPending, kAsk };
CookGate cooking_start_gate(const GameGlobals& g, bool in_cooking_area, bool avatar_busy);
// (the box's OK): StartCookingReq {0, fish id, 3, keep-net slot}.
// The fish id is the keep-net entry of `slot` (the panel filled).
SendResult send_start_cooking(NetClient& net, GameGlobals& g, int keep_net_slot);
// FinishCookingReq {fish id ^ avatar}.
SendResult send_finish_cooking(NetClient& net, const GameGlobals& g);

// The cooking frame's gauge (FLCCookingFrame, start and update). It
// counts from 0 to the target the server's kind picked; every step waits `interval` seconds,
// the interval grows on 45..55 and 85..90, the gauge pauses 1 s at 65 and jumps 66 -> 72. When
// the value reaches the target the client sends FinishCookingReq; one interval later it closes
// the frame and plays the finish sound.
class CookingGauge {
 public:
  enum class Step { kNone, kFinish, kClose };
  // target 0x41 (kind 0), 0x5F + rand() % 5 (kind 1), 100 (kind 2).
  // `rand_value` = the client's rand() (MSVC LCG) for kind 1.
  void start(int kind, int rand_value);
  Step update(float dt);
  bool active() const { return active_; }
  int value() const { return value_; }
  int target() const { return target_; }
  double elapsed() const { return elapsed_; }
  // The finish sound close branch: 100 -> 0x1B, 65 -> 0x1C, 95..99 -> 0x1A.
  int finish_sound() const;
  // The looping cooking sound starts by avatar type: 0 -> 0x17, 1 -> 0x18, 3 -> 0x19.
  static int cooking_sound(int avatar_type);

 private:
  bool active_ = false;
  float accum_ = 0;
  float step_add_ = 0;
  float interval_ = 0;
  int value_ = 0;
  int target_ = 0;
  bool finish_sent_ = false;
  double elapsed_ = 0;
};

// Seconds the gauge needs to reach `target` (frames of `dt`): the server's timing rule
// (A-L3-09) comes from this.
double cooking_gauge_seconds(int target, float dt);

}  // namespace fc::net
