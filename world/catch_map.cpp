#include "world/catch_map.h"

#include "world/fishing_rules.h"
#include "world/profile.h"

namespace fc::world {

std::int32_t catch_map_from_json(const nlohmann::json& j) {
  if (!j.contains("map") || !j.at("map").is_number_integer()) return kCatchMapUnknown;
  const auto m = j.at("map").get<std::int64_t>();
  return m >= 0 && m < kFishingMaps ? static_cast<std::int32_t>(m) : kCatchMapUnknown;
}

std::int32_t first_pool_map(const FishingRules& rules, std::uint32_t fish_id) {
  for (int m = 0; m < kFishingMaps; ++m) {
    for (const PoolEntry& e : rules.pools[static_cast<std::size_t>(m)]) {
      if (e.fish_id == fish_id) return m;
    }
  }
  return 0;
}

int migrate_catch_maps(CharacterRecord& c, const FishingRules& rules) {
  int n = 0;
  auto fix = [&](std::int32_t& map, std::uint32_t fish_id) {
    if (map != kCatchMapUnknown) return;
    map = first_pool_map(rules, fish_id);
    ++n;
  };
  for (auto& f : c.inventory.keep_net()) {
    if (f) fix(f->caught_map, f->fish_id);
  }
  for (auto& [id, e] : c.fishing.catalog) fix(e.caught_map, e.fish_id);
  for (Tank& t : c.aquarium.tanks) {
    for (auto& f : t.fish) {
      if (f) fix(f->caught_map, f->fish_id);
    }
  }
  return n;
}

}  // namespace fc::world
