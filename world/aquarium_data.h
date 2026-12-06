// What a character's aquariums leave in the save file (phase L1b), saved in profile.json under
// "aquarium" of each character: the owned tanks with their fish (the client's container 10),
// water, recommendation counters, the favourites list and the recommendations given.
//
// docs/aquarium_rules.md is the message contract; docs/server_rules.md §10 the rules; the numbers
// are data/world_rules.json "aquarium" (world/aquarium_rules.h); assumptions A-L1B-xx.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace fc::world {

// Slots of one aquarium = the client's aquarium-fish bag (player info, 50 records,
// capacity from InvenSizeNotify byte, at most 0x32).
inline constexpr int kAquaFishRecords = 50;

// One fish in an aquarium. The first five values are the keep-net record it came from
// (FishInstance); freshness and food are the aquarium values the client shows (AquaStatusReply
// record f18 / f24, player info).
struct AquaFish {
  std::uint32_t uid = 0;
  std::uint32_t fish_id = 0;     // FISH.FOB row
  float length_cm = 0.0f;
  std::uint32_t caught_time = 0; // time_t of the catch
  std::int32_t caught_map = -1;  // L11: map index of the catch (from the keep-net, A-L11-01)
  double freshness = 0.0;        // <= 0: dead (the client floats it belly up)
  double food = 0.0;             // food left in the fish (AquaFeedReply entries)
  std::uint32_t exhibited = 0;   // time_t it went into the tank

  bool alive() const { return freshness > 0.0; }
  nlohmann::json to_json() const;
  static AquaFish from_json(const nlohmann::json& j);
};

// One aquarium (an AquaListNotify record). `key` is what every Aqua*Req carries.
struct Tank {
  std::uint32_t key = 0;         // (char_id << 8) | number, unique in the profile (A-L1B-02)
  std::uint32_t tank_item = 0;   // ITEM.FOB category 14 key: its model string names the AQU scene
  std::string name;              // cp949 bytes as the client sent them (AQUASHOP purchase)
  double water = 0.0;            // pollution shown by the UI; 0 after a water change
  std::uint32_t created = 0;     // time_t (the "latest aquariums" ranking)
  std::uint32_t updated = 0;     // time_t up to which water/food/freshness are aged
  std::uint32_t recommends = 0;  // all-time recommendations
  std::uint32_t week_recommends = 0;
  std::int64_t week = -1;        // the week `week_recommends` counts (A-L1B-09)
  std::array<std::optional<AquaFish>, kAquaFishRecords> fish{};

  int fish_count() const;
  int living_count() const;
  nlohmann::json to_json() const;
  static Tank from_json(const nlohmann::json& j);
};

struct AquaRecommendGiven {
  std::uint32_t key = 0;         // the aquarium recommended
  std::int64_t day = 0;          // day number (time / 86400) of the last recommendation
};

struct AquariumData {
  std::vector<Tank> tanks;              // in purchase order (AquaListNotify record order)
  std::uint32_t next_number = 1;        // low byte of the next key
  std::vector<std::uint32_t> favourites;  // keys, in the order they were added
  std::vector<AquaRecommendGiven> recommended;

  Tank* find(std::uint32_t key);
  const Tank* find(std::uint32_t key) const;
  nlohmann::json to_json() const;
  static bool from_json(const nlohmann::json& j, AquariumData& out, std::string& error);
};

}  // namespace fc::world
