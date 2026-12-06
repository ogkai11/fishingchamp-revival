// The fishing rules of the offline world (phase W4): which fish bites, how long it is, when it
// bites, the fight parameters and what a catch is worth. Pure functions over the rules
// (data/world_rules.json "fishing") and the species data (FISH.FOB + FISHMENU.TXT), so the
// simulation tests and the world service use exactly the same code.
//
// Proven by the client code (named in each function): the meaning of the bite size (fish length
// in cm), the client's fight distance, the 50-slot fight table, the exp a catch earns.
// Everything else is an ASSUMPTION A-W4-xx (docs/assumptions.md).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace fc::data {
struct GameData;
}

namespace fc::world {

inline constexpr int kFishingMaps = 11;      // map indexes 0..10 (rules.h kMapCount)
inline constexpr std::uint32_t kBossFishId = 0x5E;      // 94 "8thFishGod": monster fight path
inline constexpr std::uint32_t kEventFishId = 0x2B7;    // 695: event item path

// Deterministic generator for the world (SplitMix64; the same sequence on every compiler).
class WorldRng {
 public:
  explicit WorldRng(std::uint64_t seed = 1) : state_(seed) {}
  void seed(std::uint64_t s) { state_ = s; }
  std::uint64_t next_u64();
  double uniform01();                         // [0, 1), 53 random bits
  double uniform(double lo, double hi) { return lo + (hi - lo) * uniform01(); }
  std::uint64_t state() const { return state_; }

 private:
  std::uint64_t state_;
};

// The FISH.FOB (+ FISHMENU) values the rules use. Field names keep the A2 placeholders.
struct SpeciesInfo {
  std::uint32_t id = 0;
  std::string name;
  std::uint16_t catalog_no = 0;  // FISH (chunk 5102): 0 = not in the catalog
  std::uint16_t category = 0;    // FISH (5103): 0 normal fish, 1 boss
  float f5105 = 0;               // exp/value factor
  float f5106 = 0;               // fight distance per cm
  float f5107 = 0;               // exp/value factor
  float f5108 = 0;               // (50..90; fight difficulty, R03 §6.8 [I])
  float f5109 = 0;
  float f510a = 0;               // (1..3)
  float f510b = 0;               // (2..4)
  std::uint16_t f510c = 0;       // animation selector (1..3)
  std::uint16_t f510d = 0;       // (100..1000)
  float max_cm = 0;              // FISHMENU.TXT max size (e.g. "102cm"); "-" -> f510d (A-W4-05)
  bool max_from_menu = false;
  // A species may appear in a pool: in the catalog and not the boss (PLAN W4).
  bool enabled() const { return catalog_no != 0 && category == 0; }
};

struct SpeciesTable {
  std::vector<SpeciesInfo> rows;  // index = fish id
  const SpeciesInfo* find(std::uint32_t id) const {
    return id < rows.size() ? &rows[id] : nullptr;
  }
  bool empty() const { return rows.empty(); }
  static SpeciesTable from_game_data(const data::GameData& data);
};

// ---- rules ----------------------------------------------------------------------------------

struct PoolEntry {
  std::uint32_t fish_id = 0;
  double weight = 0;     // relative bite weight (A-W4-06)
  double day = 1.0;      // weight multiplier by day
  double night = 1.0;    // weight multiplier at night (21.5-24 h and 0-5.25 h)
  int min_level = 0;     // the species bites only from this level on
};

struct BaitRule {          // A-W4-07
  std::vector<std::int32_t> bait_codes;  // ITEM.FOB codes (key bytes as one integer, A-A2-03)
  std::vector<std::uint32_t> fish;       // species the bait attracts
  double multiplier = 1.0;
};

struct SeatLevelGate {     // slot 0 seat 0x33 needs level > 99 (GAMEIN 0xC5)
  int map = 0;
  int seat = 0;
  int min_level = 0;
};

struct FightFormula {      // A-W4-08 (G4b validates and tunes these)
  double turns_per_factor = 120.0;   // reel turns for a fish of factor 1.0 at f5108 == difficulty_ref
  double difficulty_ref = 60.0;
  int turn_chance_base = 4;          // % per reel turn (slot[1] = p1/2 %)
  int turn_chance_per_510a = 2;
  double bonus_reels = 5.0;          // a fish turn is worth this many reel turns (p2*p3/100)
  int p3_base = 50;
  int p3_per_510b = 10;
  // FIX5 (A-FIX5-01): p4 (the line HP) is the character's HP, without a floor. The client drains
  // it 10 per second in the danger zone and writes it into the player's HP.
};

// (FLMyAvatar update while avatar, i.e. no fight runs): every
// s (ctor) the HP grows, up to the maximum. The world
// mirrors the client's numbers (A-FIX5-03); they are not rules because the client's are fixed.
inline constexpr double kHpRegenPeriodS = 0.4;
inline constexpr int kHpRegenAmount = 1;

struct FishingRules {
  bool enabled = true;
  double bite_delay_min_s = 3.0;   // A-W4-04 (R03 §6.3: uniform 3-10 s)
  double bite_delay_max_s = 10.0;
  double bite_window_s = 20.0;     // a bite not struck by then is dropped (A-W4-04)
  double size_min_factor = 0.30;   // A-W4-05
  float night_from_h = 21.5f;
  float night_until_h = 5.25f;
  double max_cast_distance = 60.0; // A-W4-02: cork to seat (x/z), when the seat is known
  bool allow_boss = false;         // fish 94 never bites unless a rule enables it (PLAN W4)
  bool catch_gold_value = false;   // "catch_gold": "none" (default) | "value" (A-W4-03)
  double sell_value_multiplier = 1.0;  // A-W4-03
  bool consume_bait = true;        // one bait per accepted cast (A-W4-10)
  std::uint32_t first_catch_bonus_exp = 0;  // A-W4-11
  int fallback_seat_count = 256;   // seats accepted when no map data is available (A-W4-01)
  std::int32_t starter_bait_code = 0;  // bait of StarterGear until W3's inventory (A-W4-10)
  std::array<std::vector<PoolEntry>, kFishingMaps> pools;
  std::vector<BaitRule> bait_rules;
  std::vector<SeatLevelGate> seat_gates;
  FightFormula fight;

  const std::vector<PoolEntry>* pool(int map) const {
    return map >= 0 && map < kFishingMaps ? &pools[static_cast<std::size_t>(map)] : nullptr;
  }
  int seat_min_level(int map, int seat) const;
};

// Parses the "fishing" object. False + error on a wrong type or inconsistent values.
bool parse_fishing_rules(const nlohmann::json& j, FishingRules& out, std::string& error);

// Pools must name enabled species only (no boss unless allow_boss). Returns the problems found.
std::vector<std::string> validate_pools(const FishingRules& r, const SpeciesTable& species);

// night is 21.5 <= hour <= 24 or 0 <= hour < 5.25 (hour = h + m/60).
bool is_night(const FishingRules& r, float hour);

// The effective weights of a map's pool for a level, bait and hour (zero weights dropped),
// in pool order. Used by roll_bite and the tests.
std::vector<std::pair<std::uint32_t, double>> pool_weights(const FishingRules& r, const SpeciesTable& species,
                                                           int map, int level, std::int32_t bait_code, float hour);

struct BiteDecision {
  std::uint32_t fish_id = 0;
  float factor = 0;      // (0, 1]
  float length_cm = 0;   // BiteFishNotify size = factor * max_cm (A-W4-05)
  float delay_s = 0;     // ThrowCorkReply -> BiteFishNotify
};

// One cast's bite (nullopt when the pool is empty for these conditions). Draw order (fixed, it
// feeds the golden hash): delay, species, size u1, size u2.
std::optional<BiteDecision> roll_bite(const FishingRules& r, const SpeciesTable& species, int map, int level,
                                      std::int32_t bait_code, float hour, WorldRng& rng);

// the client's fight distance for a bite: size * f5106, x0.15 while the level
// is below 11. The distance is reeled to 0 to land the fish.
float client_distance(const SpeciesInfo& s, float length_cm, int level);

// StrikeFishReply values (handler -> 50 identical rows of value*100>>2).
struct FightParams {
  std::uint16_t gauge_a = 0;   // boss HUD only
  std::int32_t gauge_b = 0;    // boss: fight distance
  std::uint16_t p0 = 0;        // slot[0]: reel gain per turn (ftol(p0))
  std::uint16_t p1 = 0;        // slot[1]: fish-turn chance p1/2 % per reel turn
  std::uint16_t p2 = 0;        // slot[2] } a fish turn adds p2 * p3 / 100 to the next reel gain
  std::uint16_t p3 = 0;        // slot[3] }
  std::int16_t p4 = 0;         // slot[4]: HP pool drained 1 per 0.1 s in the danger zone
  std::uint8_t flag = 0;       // fisher (boss only)
  float distance = 0;          // client_distance (informational)
};
FightParams fight_params(const FishingRules& r, const SpeciesInfo& s, float length_cm, int level, int hp);

// The client's fight table rows: value * 100 >> 2, p0..p3 zero-extended u16,
// p4 sign-extended i16. And the read-back (v << 2) / 100 the fight code uses.
std::array<std::int32_t, 5> fight_table_row(const FightParams& p);
inline std::int32_t fight_table_value(std::int32_t stored) { return (stored << 2) / 100; }

// The exp of a catch is world::fish_catch_exp (world/inventory.h, PROVEN,
// A-W4-03); the client's own port is net::catch_line_exp.
// Sell value stored with the keep-net fish: the original shop's sell price
// world::fish_sell_price (no bonus; A-O1-06 corrects A-W4-03's exp product) times
// sell_value_multiplier, truncated.
std::uint32_t catch_value(const FishingRules& r, const SpeciesInfo& s, float length_cm);
std::uint32_t catch_value(const FishingRules& r, float f5108, float f5105, float length_cm);

}  // namespace fc::world
