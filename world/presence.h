// Who is in a zone, and what the others see of them (phase L6).
//
// The original server relayed what one client did to every other client in the same zone. The
// client code shows which notifies exist and what each one does to an FLOtherAvatar
// (fl_network/handlers/presence_handlers.*, docs/server_rules.md §13):
//
//   enter  -> to the joiner: 0x67 AddPCNotify per PC already there, then 0x68 PCStateNotify for
//             each seated/fishing one and 0x6B MoveNotify for each walking one;
//             to the others: AddPCNotify of the joiner
//   leave -> 0x69 DeleteObjectNotify
//   move -> 0x6B MoveNotify {id, from, to, mode} / 0x6D MoveCompleteNotify
//   fishing-> 0xCB TakeChairNotify, 0xD0 FishingReadyNotify, 0xD3 ThrowCorkNotify,
//             0xD4 BiteFishNotify, 0xD5 StrikeFishTrade, 0xD7 FightingStartTrade,
//             0xD8 FightingMotionTrade, 0xDB FightingFinishNotify, 0xDC FishUpNotify,
//             0xCD RiseChairNotify {id, seat}
//
// Positions on the wire are (x, z, height): MoveReq/MoveNotify/MoveCompleteReq/Notify and
// AddPCNotify carry the ground x, then z, then the terrain height (proven by the handlers: the
// avatar position vector is built as (f0, f2, f1), and by the original client's MoveReq bytes,
// docs/server_rules.md §13.2). Here a PC keeps x, z and h (height) as named fields.
//
// A PC is a player session (it has a sink: its game connection) or a bot (no sink). Broadcasts
// go to every session on the map except the PC the event is about.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "fl_network/generated/messages.h"

namespace fc::world {

// What a PC is doing, as far as a late joiner must be told (PCStateNotify state).
enum class PcActivity : std::uint8_t {
  kStanding,  // no PCState
  kWalking,   // MoveNotify after AddPC
  kSeated,    // PCState 1: on the chair, fishing step 6, FSM 2 seated
  kWaiting,   // PCState 2: cork at (x, -0.2, z), FSM 3 cast/float
  kBite,      // PCState 3: cork, FSM 4 bite, fish id + size
  kFight,     // PCState 5: cork, FSM 6 fighting, fish id + size
};
const char* activity_name(PcActivity a);

struct PcRecord {
  std::int32_t object_id = 0;
  int map = -1;
  bool bot = false;
  std::uint8_t avatar_slot = 1;  // AddPC (1..4; the client loads kind slot - 1)
  std::string name;              // AddPC (cp949)
  std::int16_t level = 1;        // AddPC -> avatar (name-tag level)
  std::int16_t grade = 1;        // AddPC -> avatar
  float x = 0, z = 0, h = 0;     // position
  float tx = 0, tz = 0, th = 0;  // move target while walking
  std::uint8_t move_mode = 1;    // MoveNotify mode: 1 walk, 2 run
  std::vector<std::pair<std::uint8_t, std::int32_t>> equipment;  // {slot, ITEM code}
  PcActivity activity = PcActivity::kStanding;
  int seat = -1;
  float cork_x = 0, cork_z = 0;
  std::uint32_t fish_id = 0;
  float fish_length = 0;
};

class Presence {
 public:
  using Sink = std::function<void(const net::Message&)>;

  // A PC enters its map. The joiner (if it has a sink) learns about everyone already there;
  // everyone else learns about the joiner. Replaces a PC with the same id.
  void enter(const PcRecord& pc, Sink sink);
  // DeleteObjectNotify to the others; the record is dropped.
  void leave(std::int32_t object_id);

  PcRecord* find(std::int32_t object_id);
  const PcRecord* find(std::int32_t object_id) const;
  std::vector<const PcRecord*> on_map(int map) const;
  // Sessions (PCs with a sink) on `map`, optionally not counting `except`.
  int observers(int map, std::int32_t except = 0) const;

  // To every session on the PC's map except the PC itself.
  void broadcast_from(std::int32_t origin, const net::Message& m);
  // To every session on `map` (FishUpNotify is a zone-wide notice).
  void broadcast_map(int map, const net::Message& m, std::int32_t except = 0);

  // ---- events (update the record, then broadcast the notify) ----
  // `wire_from`/`wire_to` are (x, z, height) as on the wire; MoveReq's two triples are relayed
  // as they came.
  void move(std::int32_t id, const std::array<float, 3>& wire_from, const std::array<float, 3>& wire_to,
            std::uint8_t mode);
  void move_complete(std::int32_t id, const std::array<float, 3>& wire_pos, std::uint8_t mode);
  void take_chair(std::int32_t id, int seat);
  void fishing_ready(std::int32_t id);
  void throw_cork(std::int32_t id, float x, float z);
  void bite(std::int32_t id, std::uint32_t fish_id, float length_cm);
  void strike(std::int32_t id, bool hooked);
  void fight_start(std::int32_t id);
  void motion(std::int32_t id, std::uint8_t motion, std::uint8_t arg = 0);
  void fight_finish(std::int32_t id, bool caught, std::uint32_t fish_id, float length_cm);
  void fish_up(std::int32_t id, std::uint32_t fish_id, float length_cm);
  void rise(std::int32_t id);

  // The joiner's view of a PC (also used by the tests).
  net::msg::AddPCNotify add_pc(const PcRecord& pc) const;
  std::optional<net::msg::PCStateNotify> pc_state(const PcRecord& pc) const;

  // Counters (tests / state_json): messages sent per name.
  const std::map<std::string, int, std::less<>>& sent() const { return sent_; }
  nlohmann::json state_json() const;

 private:
  struct Member {
    PcRecord pc;
    Sink sink;
  };
  void deliver(Member& to, const net::Message& m);
  Member* member(std::int32_t id);

  std::map<std::int32_t, Member> members_;   // by object id
  std::vector<std::int32_t> order_;          // entry order (the client's list order)
  std::map<std::string, int, std::less<>> sent_;
};

}  // namespace fc::world
