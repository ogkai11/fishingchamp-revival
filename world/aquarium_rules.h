// The aquarium's numbers (data/world_rules.json "aquarium", phase L1b) and the pure rules over a
// tank: ageing with time, feeding, the tank upgrade chain. Every number here is our choice
// (the client does not reveal them); each cites its docs/assumptions.md entry A-L1B-xx.
#pragma once

#include <array>
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "world/aquarium_data.h"

namespace fc::world {

struct AquariumRules {
  // Tanks (A-L1B-03): every character owns one starter tank (the Basic Tank). AQUASHOP sells the
  // "Seaweed theme" (Waterweed 1..11, shown "Reef 1/11" by the original shop); an upgrade moves a
  // theme tank one level up. The Basic Tank is not part of the theme (AquaUpgradeReply 6).
  std::uint32_t starter_tank = 0x0E0009;
  std::vector<std::uint32_t> upgrade_chain = {0x0E000A, 0x0E000B, 0x0E000C, 0x0E000D, 0x0E000E, 0x0E000F,
                                              0x0E0010, 0x0E0011, 0x0E0012, 0x0E0013, 0x0E0014};
  int max_aquariums = 5;          // A-L1B-04: AQUASHOP purchases beyond it get ItemBuyReply 5
  int name_max_bytes = 10;        // the shop's name check (1..10 bytes)
  // Fish values (A-L1B-06)
  double freshness_max = 100.0;   // a fish put into the tank starts here
  double food_start = 0.0;
  double food_max = 100.0;
  double food_per_day = 10.0;     // each living fish eats this much per day
  double hunger_loss_per_day = 10.0;  // freshness lost per day without food
  // Water (A-L1B-07)
  double water_per_day = 5.0;     // pollution added per day
  double water_max = 100.0;
  double dirty_water = 50.0;      // at or above it, hunger costs `dirty_multiplier` times more
  double dirty_multiplier = 2.0;
  std::int32_t water_change_price = 1000;  // box 0x67 "1000 ping required to change aquarium water"
  // Feed (A-L1B-08): AquaFeedReq's three items with the ping price used when ITEM.FOB
  // is not loaded (their ITEM v70), and how much food one unit gives.
  std::array<std::uint32_t, 3> feed_items = {0x100001, 0x100004, 0x100007};
  std::array<std::int32_t, 3> feed_fallback_price = {5, 5, 10};
  std::array<double, 3> feed_units = {1.0, 1.0, 2.0};
  double freshness_per_food = 1.0;  // freshness regained per unit of food
  int feed_amount_max = 999;        // per feed kind and request (UI amounts are i16)
  // Social (A-L1B-09)
  int favourites_max = 10;          // AquaRegistFavoriteReply 4 beyond it
};

bool parse_aquarium_rules(const nlohmann::json& j, AquariumRules& out, std::string& error);

// Day and week numbers of a time (UTC days since 1970; weeks start on Monday).
std::int64_t aqua_day(std::time_t t);
std::int64_t aqua_week(std::time_t t);

// Ages a tank from tank.updated to `now` (A-L1B-06/07): water rises by water_per_day; each living
// fish eats food_per_day, and the days it has no food cost hunger_loss_per_day freshness (times
// dirty_multiplier while the water is dirty). A fish at freshness 0 is dead and stays in the
// tank. Never goes backwards in time. Returns true when anything changed.
bool age_tank(Tank& tank, const AquariumRules& rules, std::time_t now);

// Food one feeding gives every living fish (n = the three AquaFeedReq amounts).
double feed_units(const AquariumRules& rules, const std::array<std::uint32_t, 3>& n);
// Applies a feeding to every living fish: food += units (at most food_max), freshness +=
// units * freshness_per_food (at most freshness_max). Returns the slots fed.
std::vector<int> feed_tank(Tank& tank, const AquariumRules& rules, double units);

// The next tank of the upgrade chain, or 0 at its end; -1 when `item` is not in the chain.
std::int64_t next_tank(const AquariumRules& rules, std::uint32_t item);

}  // namespace fc::world
