// The world service's own numbers (data/world_rules.json): everything the server decides that
// the client code and the data tables do not prove. Each field cites its docs/assumptions.md
// entry. The JSON is embedded at build time; FishingChamp.exe --rules <file> replaces it.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "world/cash_rules.h"
#include "world/aquarium_rules.h"
#include "world/cook_rules.h"
#include "world/bot_rules.h"
#include "world/fishing_rules.h"
#include "world/progression.h"
#include "world/quest_rules.h"
#include "world/tournament_rules.h"

namespace fc::world {

inline constexpr int kMapCount = 11;  // Map Select slots = map indexes 0..10 (A4b §6)

struct MapRule {
  int index = 0;            // map index = Map Select slot = ChannelList row 0 map_index (A4b §6)
  std::uint32_t server_id = 0;  // ServerList id 10..20
  std::string name;         // display name (TXTDATA ;MapName[slot] when the tables are loaded)
  bool enabled = true;      // false: no ServerList record, so the slot is disabled
  int min_level = 0;        // A-W2-06: ZoneJoinReply 5 ("Invalid level", msg 0x4E) below it
  float spawn_x = 0.0f;     // A-W2-05 (maps carry no start range)
  float spawn_z = 0.0f;
};

struct StartCharacter {  // A-W2-09
  int level = 1;
  int grade = 1;
  std::uint32_t exp = 0;
  std::uint32_t grade_exp = 0;
  std::int32_t gold = 0;
  std::int32_t second_currency = 0;
  int strength = 0, luck = 0, focus_power = 0, focus_rate = 0, equip_capacity = 0;
  int hp = 0, hp_max = 0;
};

// One item of the starter kit (A-W3-01). `key` is an ITEM code; with `avatar_byte` its key[1]
// is replaced by the character's avatar slot (rods exist once per avatar: 08 0S 01).
struct StarterItem {
  std::uint32_t key = 0;
  bool avatar_byte = false;
  int equip_slot = 0;  // 1..13 = worn in that equipment slot; 0 = into its bag
  int count = 1;
};

struct WorldRules {
  // login (A-W2-03)
  std::uint32_t gs_key = 0;
  std::int32_t login_reply_u32 = 0;
  // map servers (A-W2-04)
  std::string server_host = "127.0.0.1";
  std::uint32_t base_port = 4100;
  std::array<std::int16_t, 4> server_record_u16{};
  std::vector<MapRule> maps;  // exactly kMapCount, index i at position i
  bool enforce_map_min_level = true;
  // channels and zones (A-W2-07)
  int channels_per_map = 1;
  std::array<std::int16_t, 3> channel_load{1, 100, 0};
  std::int16_t zone_list_f2 = 0;
  // characters (A-W2-08, A-W2-09)
  std::vector<int> playable_avatars{1, 2, 3, 4};
  int name_min_bytes = 2;
  int name_max_bytes = 12;
  StartCharacter start;
  std::int32_t object_id_base = 1000;
  // InvenSizeNotify (A-W2-10)
  std::uint8_t bag1 = 0, bag2 = 0, keep_net = 0, aqua_fish = 0, bag4 = 0, f952c = 0;
  // time and weather (A-W2-11)
  bool fixed_time = false;
  int fixed_hour = 12, fixed_minute = 0;
  std::uint8_t weather_kind = 1, weather_value = 0;
  // items (W3, A-W3-01/05/08)
  std::vector<StarterItem> starter_kit;
  int stack_max = 250;          // most units in one bag record (A-W3-05)
  int buy_qty_max = 250;        // ItemBuyReq qty limit (accepts 1..0xFA)
  int rod_wear_per_catch = 1;   // durability a catch costs (A-W3-08)
  int rod_wear_per_lost_fight = 1;  // durability a lost fight costs; reaching 0 breaks the rod (A-G4B-01)
  // fishing and progression (W4, A-W4-xx): world/fishing_rules.h, world/progression.h
  FishingRules fishing;
  ProgressionRules progression;
  // L5: offline cash shop, item use, lucky box, character unlocks (world/cash_rules.h)
  CashRules cash;
  // aquarium (L1b, A-L1B-xx): world/aquarium_rules.h
  AquariumRules aquarium;
  // NPC fishers (L6, A-L6-xx): world/bot_rules.h
  BotRules bots;
  // quests (L2, A-L2-xx): world/quest_rules.h
  QuestRules quests;
  // bait collection and cooking (L3, A-L3-xx): world/cook_rules.h
  CookingRules cooking;
  // tournaments (L4, A-L4-xx): world/tournament_rules.h
  TournamentRules tournament;

  const MapRule* map(int index) const {
    return index >= 0 && index < static_cast<int>(maps.size()) ? &maps[static_cast<std::size_t>(index)] : nullptr;
  }
  std::uint32_t port_of_slot(int slot) const { return base_port + static_cast<std::uint32_t>(slot); }
  // Channel id of a map's first channel (A-W2-07) and back.
  static int channel_id_of(int map_index) { return map_index * 100 + 1; }
  static int map_of_channel(int channel_id) { return channel_id > 0 ? channel_id / 100 : -1; }
};

// The text of data/world_rules.json as built into the program.
std::string_view embedded_rules_text();

// Parses rules JSON. Unknown keys are ignored ('_' keys are comments); missing keys keep the
// defaults above. False + error on a wrong type or an inconsistent map table.
bool parse_rules(std::string_view json_text, WorldRules& out, std::string& error);
// A file whose top level has `"$extends": "builtin"` is an overlay (Q1): it is applied to the
// embedded rules as a JSON merge patch (RFC 7386: objects merge key by key, anything else -
// arrays included - replaces), so a test rules file lists only what it changes.
bool load_rules_file(const std::filesystem::path& file, WorldRules& out, std::string& error);
// The overlay step on its own (exposed for tests): returns the merged JSON text, or the input
// unchanged when it has no "$extends". False + error on bad JSON or an unknown base.
bool resolve_rules_overlay(std::string_view json_text, std::string& merged, std::string& error);
// The embedded rules (parsed once). Aborts the program if the embedded file is broken
// (a build error, caught by world.rules_embedded).
const WorldRules& default_rules();

}  // namespace fc::world
