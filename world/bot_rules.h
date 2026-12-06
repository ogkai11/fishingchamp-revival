// The numbers of the NPC fishers (phase L6): data/world_rules.json "bots". Nothing here is proven
// by the client except what is tagged; every other value is an ASSUMPTION A-L6-xx
// (docs/assumptions.md). Parsed by parse_bot_rules (world/bots.cpp), stored in WorldRules::bots.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace fc::world {

struct BotRange {
  double lo = 0, hi = 0;
};

struct BotRules {
  bool enabled = true;
  // Bots per map index 0..10 (A-L6-02). 0 = no bots on that map.
  std::array<int, 11> count{};
  // Object ids of bots: id_base, id_base + 1, ... (a replacement bot gets a new id, A-L6-03).
  std::int32_t object_id_base = 50000;
  std::vector<std::string> names;           // cp949 (ASCII here); used in order, then suffixed
  std::vector<int> avatars{1, 2, 3, 4};      // AddPCNotify avatar slot (kind = slot - 1)
  int level_min = 1, level_max = 15;        // raised to the map's min_level (A-W2-06)
  std::int32_t bait_code = 0x0A0003;        // the bait the bite rules see (W3 starter Earthworm)
  // Arrival: bots that are already there when the map is first entered are simulated for
  // `prewarm_s` seconds without observers; the others arrive one per `arrival_interval_s`.
  double prewarm_s = 90.0;
  double arrival_interval_s = 40.0;
  double spawn_radius = 3.0;                // around the map's spawn point (A-W2-05)
  // Seats: the `keep_free_near_spawn` chairs nearest the spawn point are left to players
  // (A-L6-05); a bot picks among the `seat_choice` nearest free chairs.
  int keep_free_near_spawn = 4;
  int seat_choice = 6;
  // @: FLBaseAvatar walk speed 3.191 units/s (run 5.176);
  // the other client moves the avatar at this speed (state 1 update).
  double walk_speed = 3.191;
  // Behaviour timing (seconds, uniform in [lo, hi]).
  BotRange think_s{1.0, 4.0};               // standing before choosing a seat
  BotRange aim_s{2.0, 6.0};                 // seated -> cast
  BotRange strike_reaction_s{0.3, 1.5};     // bite -> StrikeFishTrade
  double strike_success = 0.85;             // StrikeFishTrade flag 1 (else 0 = miss)
  double fight_win = 0.85;                  // FightingFinishNotify flag 1 (else 0 = lost)
  BotRange fight_s{5.0, 25.0};              // clamp of fight_base_s + fight_s_per_cm * length
  double fight_base_s = 4.0;
  double fight_s_per_cm = 0.12;
  BotRange after_catch_s{5.0, 8.0};         // FightingFinishNotify -> FishingReadyNotify
  BotRange after_lost_s{3.0, 5.0};
  BotRange after_miss_s{1.5, 3.0};
  BotRange casts_per_seat{3, 8};            // then RiseChairNotify
  double leave_chance = 0.25;               // after rising: walk back and leave (DeleteObject)
  BotRange respawn_s{20.0, 60.0};           // a replacement arrives
  BotRange cast_distance{6.0, 14.0};        // cork from the seat, along the seat's look (+aim)
  BotRange wander_s{6.0, 12.0};             // no free seat: stroll, then try again
  double fishup_min_factor = 0.95;          // FishUpNotify for a catch at least this big (A-L6-09)
  // Equipment shown on bots (AddPCNotify list): ITEM codes; avatar_byte puts the avatar slot
  // into key byte 1 (rods: 08 0S 01), as the W3 starter kit (A-W3-01).
  struct Equip {
    int slot = 0;
    std::uint32_t key = 0;
    bool avatar_byte = false;
  };
  std::vector<Equip> equipment{{8, 0x080001, true}, {10, 0x0A0003, false}, {11, 0x0B0001, false},
                               {12, 0x0C0001, false}};
};

// Parses the "bots" object. False + error on a wrong type or inconsistent values.
bool parse_bot_rules(const nlohmann::json& j, BotRules& out, std::string& error);

}  // namespace fc::world
