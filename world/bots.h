// NPC fishers (phase L6): bots that make an offline zone look lived in.
//
// A bot is a PC without a session (world/presence.h). It arrives near the map's spawn point,
// walks to a free chair, sits, casts, waits, gets bites, strikes, fights and lands fish through
// the W4 rules (world/fishing_rules.h roll_bite on the map's pool, the same seat registry as the
// player), and stands up after a few casts to fish elsewhere or leave. Everything it does
// reaches the players on the map as the notifies a real client's actions produced (the order
// the original client sends its requests in, docs/server_rules.md §13.4):
//
//   arrive     AddPCNotify
//   walk MoveNotify {id, from, chair, 1} ... walk_speed
//   sit        TakeChairNotify {id, seat}, MoveCompleteNotify {id, chair, 0}, FishingReadyNotify
//   cast ThrowCorkNotify {id, x, z}, FightingMotionTrade {id, 8|9, 0} (style)
//   wait FightingMotionTrade {id, 0x0D, 0} with 30% every 13..17 s
//   bite       BiteFishNotify {id, 0, fish, length}
//   strike     StrikeFishTrade {id, 1|0}; hooked: FightingStartTrade {id, fish}
//   finish     FightingFinishNotify {id, 1|0, fish, length} (+ FishUpNotify for a big one)
//   again      FishingReadyNotify (+ FightingMotionTrade 6 after a miss or a lost fight)
//   no bite FightingMotionTrade {id, 0x11, 0} (reel in), FishingReadyNotify
//   stand up   RiseChairNotify {id, seat}
//   leave      MoveNotify / MoveCompleteNotify to the spawn point, DeleteObjectNotify
//
// Deterministic: one generator per map seeded from --seed, simulated with the world's frame time.
// Rules: data/world_rules.json "bots" (world/bot_rules.h), assumptions A-L6-xx.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "world/bot_rules.h"
#include "world/fishing_rules.h"

namespace fc::assets {
class Vfs;
}

namespace fc::world {

struct WorldRules;
class FishingService;
class Presence;

// What the bots need to know about a map: its chairs (seat order of A4b, with the direction a
// seated player looks) and the terrain height.
struct BotChair {
  int seat = 0;
  float x = 0, h = 0, z = 0;    // chair matrix translation (h = height)
  float look_x = 0, look_z = 1;  // FlmChair::look (x/z), normalised
};
struct BotMapInfo {
  std::vector<BotChair> chairs;
  std::function<float(float x, float z)> height;  // terrain height; nullptr = 0
  bool has_water = false;
  float water_level = 0;                          // mean height of the dd89 water vertices
};
using BotMapSource = std::function<std::shared_ptr<const BotMapInfo>(int map_index)>;
// Chairs and terrain of the real maps (Models\Map\<file >). The VFS must outlive it.
BotMapSource flm_bot_map_source(const assets::Vfs& vfs);

class BotDirector {
 public:
  enum class Phase { kAbsent, kIdle, kWalkSeat, kWalkWander, kWalkOut, kSeated, kWaiting, kBite, kFight, kAfter, kGone };

  struct Bot {
    std::int32_t id = 0;
    int map = -1;
    std::string name;
    std::uint8_t avatar = 1;
    int level = 1;
    Phase phase = Phase::kAbsent;
    double timer = 0;
    int seat = -1;
    float x = 0, z = 0, h = 0;      // position (walking: where the walk started)
    float tx = 0, tz = 0, th = 0;   // walk target
    double walk_total = 0;          // seconds the walk takes
    int casts_left = 0;
    float cork_x = 0, cork_z = 0;
    std::optional<BiteDecision> bite;
    bool hook = false, win = false;
    Phase after_from = Phase::kAbsent;  // what led to kAfter (miss / lost / catch / reel-in)
    bool after_motion6 = false;
    double motion_clock = 0, motion_period = 15;
    bool leaving = false;
    bool tournament = false;  // L4: enlisted participant: never leaves on its own, no replacement
    int grade = 1;
  };

  struct Stats {
    int spawned = 0, seated = 0, casts = 0, bites = 0, misses = 0, fights = 0, catches = 0, lost = 0,
        reel_ins = 0, fish_ups = 0, rises = 0, left = 0, yields = 0;
  };

  BotDirector(const WorldRules& rules, FishingService& fishing, Presence& presence, BotMapSource maps,
              std::uint64_t seed);

  // Bots need the rules switch, map data and at least one bot for the map.
  bool available(int map) const;
  // The first time a player enters `map`: its bots arrive (the first ones simulated for
  // prewarm_s without observers, so they are already fishing).
  void activate(int map);
  void tick(float dt);

  // The player's TakeChairReq for `seat`: a bot still walking to it gives it up (it picks
  // another). False when a bot already sits there (the request is then refused as taken).
  bool yield_seat(int map, int seat);
  // The player's MoveReq target: bots do not choose a chair within 0.5 of it.
  void note_player_target(int map, float x, float z);

  // L4 (world/tournament.*): tournament participants. enlist() puts a bot with this name, level,
  // grade and avatar on `map` (also a map without count_per_map bots); it fishes by the same
  // rules but never leaves on its own. dismiss() walks it out (no replacement). 0 = the map has
  // no data (no chairs).
  std::int32_t enlist(int map, const std::string& name, int level, int grade, std::uint8_t avatar);
  void dismiss(std::int32_t id);
  // Called for every fish a bot lands (FightingFinishNotify caught).
  using CatchListener = std::function<void(std::int32_t bot_id, const BiteDecision& bite)>;
  void set_catch_listener(CatchListener l) { catch_listener_ = std::move(l); }

  const Stats& stats() const { return stats_; }
  std::vector<const Bot*> bots(int map) const;
  nlohmann::json state_json() const;
  static const char* phase_name(Phase p);

 private:
  struct MapState {
    bool active = false;
    WorldRng rng;
    std::shared_ptr<const BotMapInfo> info;
    std::vector<Bot> bots;
    double clock = 0;
    int arrived = 0;                 // initial bots that have arrived (count of the rules)
    std::vector<int> reserved_near_spawn;  // chairs left to players (A-L6-05)
    std::optional<std::pair<float, float>> player_target;
  };

  struct Enlist {
    std::string name;
    int level = 1, grade = 1;
    std::uint8_t avatar = 1;
  };
  bool prepare(int map, MapState& ms);  // map data, generator, reserved chairs (once)
  void tick_map(int map, MapState& ms, float dt);
  void tick_bot(MapState& ms, Bot& b, float dt);
  void spawn(int map, MapState& ms, const Enlist* enlist = nullptr);
  bool choose_seat(MapState& ms, Bot& b, int exclude_seat = -1);
  void walk_to(MapState& ms, Bot& b, float x, float z, Phase phase);
  void current_pos(const Bot& b, float& x, float& z) const;
  void arrive(MapState& ms, Bot& b);
  void cast(MapState& ms, Bot& b);
  void stand_up(MapState& ms, Bot& b);
  float height(const MapState& ms, float x, float z) const;
  double draw(MapState& ms, const BotRange& r);

  const WorldRules& rules_;
  FishingService& fishing_;
  Presence& presence_;
  BotMapSource source_;
  std::uint64_t seed_;
  std::map<int, MapState> maps_;
  std::int32_t next_id_;
  int next_name_ = 0;
  Stats stats_;
  CatchListener catch_listener_;  // L4
};

}  // namespace fc::world
