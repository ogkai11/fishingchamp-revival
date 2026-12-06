// The numbers of bait collection and cooking (phase L3), from data/world_rules.json "cooking".
// Everything here is the server's decision: the client only animates what the server answers.
// Each field names its docs/assumptions.md entry (A-L3-xx) or the code that fixes it; the rules
// themselves are in world/bait_collection.* and world/cooking.*, documented in
// docs/cooking_rules.md.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace fc::world {

// One possible find: an ITEM code, its relative weight and how many units come at once.
struct WeightedItem {
  std::uint32_t key = 0;
  int weight = 1;
  int count_min = 1;
  int count_max = 1;
};

// Bait collection at the map's bait spot (CollectBaitStart/Finish, docs/cooking_rules.md §2).
struct BaitCollectRules {
  bool enabled = true;
  // Shortest Start -> Finish the server accepts. The client sends CollectBaitFinishReq when the
  // avatar has played BC001 (20 frames) and BC002 four times (90 frames each; counter
  // from the ctor, loop case 0x2A): 380 frames / 30 = 12.67 s on all four
  // avatars (C01..C04_0001.i3d). A-L3-03 keeps a little slack below that.
  double min_seconds = 12.0;
  double max_seconds = 120.0;  // A-L3-04: an unfinished collection is dropped after this
  float spot_margin = 0.5f;    // A-L3-02: tolerance around the bait spot's box (position lag)
  // A-L3-05: result 0 nothing / 1 found / 2 found something special (BC004 / BC005 / BC006,
  // sounds 0x20 / 0x1E / 0x1F case 0x2B).
  std::array<int, 3> result_weights{25, 60, 15};
  std::vector<WeightedItem> found;    // result 1 (A-L3-06)
  std::vector<WeightedItem> special;  // result 2 (A-L3-06)
};

// Cooking a keep-net fish in a cooking area (StartCooking/FinishCooking, docs/cooking_rules.md §3).
struct CookRules {
  bool enabled = true;
  // Shortest StartCookingReply -> FinishCookingReq per outcome kind. The client's cooking frame
  // (ported as net::CookingGauge) sends FinishCookingReq when its gauge
  // reaches 65 (kind 0), 95..99 (kind 1) or 100 (kind 2): 8.42 s, 13.28..15.18 s, 15.75 s at
  // 60 fps. A-L3-09 keeps some slack below those times.
  std::array<double, 3> min_seconds{8.0, 12.5, 15.0};
  double max_seconds = 120.0;  // A-L3-04
  // A-L3-07: kind 0 burnt / 1 cooked / 2 cooked very well (StartCookingReply +5).
  std::array<int, 3> outcome_weights{20, 60, 20};
  // A-L3-08: the dish of a fish = dishes[fish id % size]; ITEM 11 00 01..04 are REWARDATA's
  // "Fish Soup S/L/F/R" (Cook_001..004.tga, +Power/Luck/Focus Power/Focus Rate).
  std::vector<std::uint32_t> dishes{0x110001, 0x110002, 0x110003, 0x110004};
  std::array<int, 3> dish_count{0, 1, 2};  // dishes per kind (A-L3-08)
};

struct CookingRules {
  BaitCollectRules bait;
  CookRules cook;
};

// Parses the "cooking" object. Missing keys keep the defaults above (the "found"/"special" lists
// stay empty unless given). False + error on a wrong type or an inconsistent value.
bool parse_cooking_rules(const nlohmann::json& j, CookingRules& out, std::string& error);

}  // namespace fc::world
