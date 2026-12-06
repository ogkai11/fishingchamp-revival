// The quest numbers the world decides (phase L2): data/world_rules.json "quests". Everything
// here is an assumption (docs/assumptions.md A-L2-xx); the client code and QUESTDATA prove the
// rest (docs/quest_rules.md).
#pragma once

#include <map>
#include <string>

#include <nlohmann/json_fwd.hpp>

#include "world/progression.h"

namespace fc::world {

struct QuestRules {
  bool enabled = true;           // false: every StartQuestReq gets status 0 (Fail)
  bool check_map = true;         // A-L2-03: QUESTDATA Map must be the map the character is on
  bool check_level = true;       // A-L2-03: ReqLevel / ReqGrade as the client's list
  int max_active = 1;            // A-L2-02: the client tracks one current quest
  // A-L2-05: units of an item reward, by ITEM category (key byte 0); others get `item_count`.
  int item_count = 1;
  std::map<int, int> item_count_by_category{{10, 20}};
  // A-L2-04: the grade (the second level, client) curve: exp_to_next(G) = base * G^exponent,
  // max 15 (EM_GRADE_001..015.TGA, the 15 grade icons load).
  ProgressionRules grade{100.0, 1.0, 15};
};

// Parses the "quests" object (missing keys keep the defaults). False + error on bad values.
bool parse_quest_rules(const nlohmann::json& j, QuestRules& out, std::string& error);

}  // namespace fc::world
