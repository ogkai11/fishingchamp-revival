// Character progression of the offline world (phase W4): the experience curve and level-ups.
//
// What is proven (client code) and what is ours:
//  - The exp a catch earns is PROVEN: the catch line prints
//    "%s %.2fcm%s You earned %d %s" with STRINGDATA 0x3A " is added to net." and 0x3E
//    "experience points"; the number is trunc(length * 0.1f * f5107 * f5105) (+ trunc(n * 0.2f)
//    while the exp-bonus flag is set). See world/fishing_rules.h catch_exp().
//  - The client shows level (char), total exp and the bar fill (0..1 inside
//    the current level) exactly as UpdateExpNotify / LevelUpNotify give them.
//  - The curve itself is ASSUMPTION A-W4-09: exp_to_next(L) = trunc(base * L^exponent)
//    (100 * L^1.5, PLAN W4), capped at max_level. Rules: data/world_rules.json "progression".
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace fc::world {

struct ProgressionRules {
  double base = 100.0;      // A-W4-09
  double exponent = 1.5;    // A-W4-09
  int max_level = 200;      // A-W4-09: the level is a byte on the client; Bamboo Forest
                            // and Sanctuary seat 51 ask for 100, so the cap must be above that.
};

// Parses the "progression" object (missing keys keep the defaults). False + error on bad values.
bool parse_progression_rules(const nlohmann::json& j, ProgressionRules& out, std::string& error);

// Exp needed to go from `level` to level + 1 (0 at or above max_level).
std::uint32_t exp_to_next(const ProgressionRules& r, int level);
// Total exp at which `level` starts (level 1 starts at 0).
std::uint64_t exp_at_level_start(const ProgressionRules& r, int level);
// The level a total exp gives (1..max_level).
int level_for_exp(const ProgressionRules& r, std::uint64_t total_exp);
// Bar fill 0..1 inside the level of `total_exp` (UpdateExpNotify progress_f32, char).
// 1.0 at max_level.
float level_progress(const ProgressionRules& r, std::uint64_t total_exp);

// The exp bar on the wire is a PERCENT 0..100, not a fraction: the HUD
// prints ftol(p) == 100 as "100%", else the digits ftol(p * 0.1) and ftol(p) % 10 of the value
// read (char). Sending 0..1 shows "000%" (oracle O1-BUG-6, A-W4-xx
// corrected by A-O1-04). Our profile keeps the fraction; convert only when sending.
inline float exp_bar_percent(float fraction) { return fraction * 100.0f; }

// Result of adding exp to a character.
struct ExpGain {
  std::uint32_t old_exp = 0, new_exp = 0;
  int old_level = 1, new_level = 1;
  float progress = 0.0f;
  std::vector<int> levels_reached;  // every level crossed, in order (one LevelUpNotify each)
};

// Adds `gain` to (exp, level): exp saturates at UINT32_MAX, the level follows the curve and never
// goes down (a level given by other means, e.g. the starting level, is kept).
ExpGain add_exp(const ProgressionRules& r, std::uint32_t exp, int level, std::uint32_t gain);

}  // namespace fc::world
