// Other players in the zone (phase L6): the FLMoveFishingPacket handlers
// and the TCPacketHandlers entries that call them, ported into state for FLOtherAvatar
// (class, object 0x1060 bytes).
//
//   0x0067 AddPCNotify (new FLOtherAvatar, appended to the list)
//   0x0068 PCStateNotify (late-join fishing state, 6 cases)
//   0x0069 DeleteObjectNotify
//   0x006B MoveNotify
//   0x006D MoveCompleteNotify
//   0x006E MoveOKReply / 0x006F MoveErrorReply (no-op)
//   0x00CB TakeChairNotify
//   0x00D3 ThrowCorkNotify
//   0x00D5 StrikeFishTrade
//   0x00D7 FightingStartTrade
//   0x00D8 FightingMotionTrade
//   0x00DB FightingFinishNotify
//   0x00DC FishUpNotify (zone notice)
//   and, for objects that are not the local player, the other halves of the W4 handlers:
//   0x00D0 FishingReadyNotify
//   0x00D4 BiteFishNotify
//   0x00CD RiseChairNotify (back on the chair, FSM reset)
//
// Each handler writes an OtherAvatar the way the original virtual calls write the object (the
// FSM index, animation id, chair, cork, fish, equipment); drawing it is the rendering phase's
// job (docs/server_rules.md §13.5 lists what FLOtherAvatar rendering needs).
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/game_globals.h"
#include "fl_network/send_message.h"

namespace fc::net {

// FLOtherAvatar FSM (table, stride 0x20; begin/update/end from ctor).
enum class OtherFsm : int {
  kStand = 0,     // (anim 0, fishing step 6; a pending chair -> 1 with turn)
  kWalk = 1,      // (0 stop, 1 walk, 2 turn to the chair, 3 emote)
  kSeated = 2,
  kCast = 3,      // (motions 8..10; step 1)
  kBite = 4,
  kHookSet = 5,   // (FightingStartTrade)
  kFight = 6,     // (motions 0x14..0x1B; step 4)
  kState8 = 8,    // (PCState 6; step 5)
};
const char* other_fsm_name(OtherFsm s);

struct Vec3 {
  float x = 0, y = 0, z = 0;
};

// One FLOtherAvatar as far as the network handlers write it.
struct OtherAvatar {
  std::int32_t object_id = 0;
  int kind = 0;                  // AddPC avatar slot - 1 loads it
  std::string name;
  std::uint8_t level = 0;        // (name tag level)
  std::uint8_t grade = 0;
  std::int32_t f58 = 0;          // AddPC
  int seat = -1;
  int move_mode = 0;             // 0 stop, 1 walk, 2 turn to the chair, 3 emote
  int fishing_step = 0;          // (only acts when != 0)
  int finish_result = 0;         // 1 caught, 2 lost
  bool run = false;              // speed 5.176 vs 3.191
  bool emote_on_stop = false;    // (MoveComplete mode 3)
  bool chair_pending = false;    // turn to the chair, then FSM 2
  std::int32_t f100 = 0;         // (cleared by FightingFinish)
  bool fishing_ui_flag = false;  // (AddPC: heightmap tile attribute / 100 == 4) [not computed]
  Vec3 pos;                      // matrix translation
  Vec3 target;
  Vec3 direction;
  Vec3 cork;                     // (x, -0.2, z)
  bool cork_out = false;         // a cork was thrown and not reeled
  OtherFsm fsm = OtherFsm::kStand;
  int animation = 0;             // last SetAnimation id holds it
  int animation_flag = 0;
  std::uint32_t fish_id = 0;
  std::uint32_t bite_a = 0;
  float fish_size = 0;
  int strike_flag = -1;          // (anim 0x12)
  std::array<std::int32_t, 14> equipment{};
  bool default_hair = false;     // no hair item after the AddPC list
  int moves = 0, sits = 0, casts = 0, bites = 0, strikes = 0, finishes = 0;  // counters (tests)
};

// Where chair `seat` stands (the map's chair object): its matrix translation and the
// yaw of the seated avatar (rotated by pi). Supplied by the map loader (fl_main) or
// the tests; without it chairs are not resolved (no position snap, no "Couldn't Find Chair").
struct ChairPose {
  Vec3 pos;
  float avatar_yaw_deg = 0;
};

struct OtherAvatars {
  std::vector<OtherAvatar> list;  // the list (append order)
  std::function<std::optional<ChairPose>(int seat)> chair_lookup;
  std::vector<std::string> errors;   // the original's error-log lines (LeCLogger::PrintErrTag)
  std::vector<std::string> notices;  // FishUpNotify texts (notice panel UI 0x2082131)
  int boss_wins = 0;                 // FightingFinishNotify flag != 0 for fish 0x5E
  // L6c: called after each handler above has updated the record (DeleteObjectNotify: before the
  // record is erased), so the MainGame's FLOtherAvatar objects (fl_main/other_avatars_view) can
  // run the same virtual call on their frame-updated object. `p` / `value` carry the message
  // fields the record does not keep: MoveNotify (target, mode), MoveCompleteNotify (position,
  // mode), ThrowCorkNotify (cork), PCStateNotify (cork, state), FightingMotionTrade (-, motion),
  // FishUpNotify (record = a dummy with the player name, value = notice index).
  std::function<void(const OtherAvatar& a, std::uint16_t opcode, const Vec3& p, int value)> on_event;
  OtherAvatar* find(std::int32_t id);
  const OtherAvatar* find(std::int32_t id) const;
};

// Replaces the stubs of the messages above (register_client_packets must have run). Call it
// after register_fishing_handlers: it chains the W4 handlers of 0xD0/0xD4/0xCD.
void register_presence_handlers(NetClient& net, GameGlobals& g, ClientApp& app, OtherAvatars& others);

// Senders the avatar's walk uses (G3 calls them; the tests use them to act as a client).
// MoveReq {from (x, z, h), to (x, z, h), mode 1}.
SendResult send_move(NetClient& net, const Vec3& from, const Vec3& to, std::uint8_t mode = 1);
// MoveCompleteReq {x, z, h, mode 0}.
SendResult send_move_complete(NetClient& net, const Vec3& at, std::uint8_t mode = 0);

}  // namespace fc::net
