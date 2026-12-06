// L11: the "place caught" field of a fish record (A-L11-01).
//
// The field FightingFinishReply, FishListNotify / AquaStatusReply "value", CatalogUpdateReq
// CatalogListNotify carry is the INDEX OF THE MAP WHERE THE FISH WAS CAUGHT (the Map
// Select slot = the world's map index = TXTDATA ;MapName entry). Evidence: the client stores it
// at keep-net and catalog, and every
// UI that shows it prints ;MapName[field] through LETxtData: the album fill
// the keep-net fish info panel and the aquarium select panel. The world used
// to store the sell price there (A-W4-03 / A-O1-06); the price is now computed when a fish is
// sold (`catch_value`, the same formula the client shows).
//
// Saves written before L11 have no "map" key: those records load as kCatchMapUnknown and
// `migrate_catch_maps` gives them the first map whose fishing pool lists the species (0 when
// none does) right after the profile is loaded.
#pragma once

#include <cstdint>

#include <nlohmann/json.hpp>

namespace fc::world {

struct CharacterRecord;
struct FishingRules;

inline constexpr std::int32_t kCatchMapUnknown = -1;

// "map" of a saved fish record: 0..10, else kCatchMapUnknown (pre-L11 save or a bad number).
std::int32_t catch_map_from_json(const nlohmann::json& j);

// What goes on the wire (an unknown map is sent as 0, The Sanctuary).
inline std::uint32_t catch_map_wire(std::int32_t map) { return map < 0 ? 0u : static_cast<std::uint32_t>(map); }

// The first map (0..10) whose pool in `rules` lists `fish_id`; 0 when no pool does.
std::int32_t first_pool_map(const FishingRules& rules, std::uint32_t fish_id);

// Gives every keep-net, catalog and aquarium fish of `c` with an unknown map the species' first
// pool map. Returns the number of records changed.
int migrate_catch_maps(CharacterRecord& c, const FishingRules& rules);

}  // namespace fc::world
