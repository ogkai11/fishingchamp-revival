// What fishing leaves on a character (phase W4), saved in profile.json under "fishing": the
// catalog (album, client-registered), per-species records (first catch, count, best length),
// the overall best fish and counters. The keep-net itself (container 3) is W3's
// (world/inventory.h Inventory::keep_net, saved as "keepnet").
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace fc::world {

// One registered catalog (album) entry: what CatalogUpdateReq moved out of the keep-net
// (CatalogListNotify record {fish_id, f32 length, u32 time, u32 map}, handler).
struct CatalogEntry {
  std::uint32_t fish_id = 0;
  float length_cm = 0.0f;
  std::uint32_t time = 0;
  std::int32_t caught_map = -1;  // L11: map index of the catch (catalog, A-L11-01)
};

// Per species: first catch (the "first-catch flag"), count, best length.
struct SpeciesRecord {
  std::uint32_t first_caught = 0;  // time_t of the first catch (0 = never)
  std::uint32_t count = 0;
  float best_length_cm = 0.0f;
  std::uint32_t best_time = 0;
};

// The longest fish ever caught.
struct BestFish {
  std::uint32_t fish_id = 0;
  float length_cm = 0.0f;
  std::uint32_t caught_time = 0;
};

struct FishingProgress {
  std::map<std::uint32_t, CatalogEntry> catalog;    // by fish id
  std::map<std::uint32_t, SpeciesRecord> species;   // by fish id
  std::optional<BestFish> best_fish;
  std::uint32_t catches = 0;
  std::uint32_t fights_lost = 0;
  std::uint32_t strikes_missed = 0;

  nlohmann::json to_json() const;
  static bool from_json(const nlohmann::json& j, FishingProgress& out, std::string& error);
};

}  // namespace fc::world
