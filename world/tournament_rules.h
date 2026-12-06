// The numbers of the tournament (phase L4): data/world_rules.json "tournament". What the client
// proves is tagged; everything else is an ASSUMPTION A-L4-xx (docs/assumptions.md).
// Parsed by parse_tournament_rules (world/tournament.cpp), stored in WorldRules::tournament.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "world/bot_rules.h"

namespace fc::world {

struct TournamentRules {
  bool enabled = true;
  // Map indexes whose map server answers TMT* (A-L4-01: TXTDATA ;MapName 10 "TournamentMap").
  std::vector<int> maps{10};
  // Room ids: room_id_base, room_id_base + 1, ...
  std::int32_t room_id_base = 1;

  // The room the world hosts with bots on each tournament map (A-L4-02), announced with
  // TMTCreateNotify when the player enters the map. Values as TMTCreateReq carries them:
  // name = TXTDATA ;TournamentName[name_index] when the tables are loaded, else `name`.
  struct HostRoom {
    bool enabled = true;
    int name_index = 0;
    std::string name = "Let's get fishin'!";
    std::uint8_t mode = 1;        // 1 biggest fish, 2 most fish, 3 total length (;TournamentRule)
    int minutes = 5;              // 5/10/15/20/30
    int max_users = 5;            // 2/3/4/5/10/20
    std::int32_t fee = 100;       // 10..100000 ping
    int level_limit = 255;        // 10..90 or 255 = none
    int bots = 3;                 // bot members, the first one owns the room
    std::string password;         // L4c: "" = a public room (A-L4C-05: tests make it private)
  } host;

  // Bots that join a room the player created (A-L4-03), one per bot_join_s, ready after bot_ready_s.
  int bots_join_player_room = 2;
  BotRange bot_join_s{3.0, 8.0};
  BotRange bot_ready_s{2.0, 5.0};
  // A bot-owned room starts this long after everybody is ready (A-L4-02).
  double host_start_delay_s = 5.0;
  // Seconds per tournament minute (1 = the real length; tests shorten it, A-L4-05).
  double seconds_per_minute = 60.0;

  // Prize (A-L4-06): the pot is fee x participants; place k gets share k of it, the shares of the
  // paid places (min(participants, shares, participants with a catch)) normalised to 1; the
  // rounding rest goes to the winner. Nobody caught anything: every fee is paid back.
  std::vector<double> prize_shares{0.5, 0.3, 0.2};

  // Bot participants (A-L4-04): names in order, levels and grades drawn uniformly.
  std::vector<std::string> bot_names{"Marlin", "Sculpin", "Gudgeon", "Dace", "Ruffe", "Bleak", "Tench", "Zander"};
  int bot_level_min = 1, bot_level_max = 15;
  int bot_grade_min = 1, bot_grade_max = 4;
};

// Parses the "tournament" object. False + error on a wrong type or inconsistent values.
bool parse_tournament_rules(const nlohmann::json& j, TournamentRules& out, std::string& error);

}  // namespace fc::world
