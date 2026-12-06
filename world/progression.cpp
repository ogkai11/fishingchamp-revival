#include "world/progression.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include <nlohmann/json.hpp>

namespace fc::world {

bool parse_progression_rules(const nlohmann::json& j, ProgressionRules& out, std::string& error) {
  ProgressionRules r;
  try {
    if (j.contains("exp_curve")) {
      const auto& c = j.at("exp_curve");
      if (c.contains("base")) r.base = c.at("base").get<double>();
      if (c.contains("exponent")) r.exponent = c.at("exponent").get<double>();
    }
    if (j.contains("max_level")) r.max_level = j.at("max_level").get<int>();
  } catch (const std::exception& e) {
    error = std::string("progression: ") + e.what();
    return false;
  }
  if (!(r.base >= 1.0) || !(r.exponent >= 0.0) || r.exponent > 4.0) {
    error = "progression: exp_curve needs base >= 1 and 0 <= exponent <= 4";
    return false;
  }
  if (r.max_level < 2 || r.max_level > 255) {
    error = "progression: max_level must be 2..255 (the client keeps the level in a byte)";
    return false;
  }
  out = r;
  return true;
}

std::uint32_t exp_to_next(const ProgressionRules& r, int level) {
  if (level < 1) level = 1;
  if (level >= r.max_level) return 0;
  const double v = std::floor(r.base * std::pow(static_cast<double>(level), r.exponent));
  if (v >= static_cast<double>(std::numeric_limits<std::uint32_t>::max())) return std::numeric_limits<std::uint32_t>::max();
  return std::max<std::uint32_t>(1u, static_cast<std::uint32_t>(v));
}

std::uint64_t exp_at_level_start(const ProgressionRules& r, int level) {
  std::uint64_t total = 0;
  for (int l = 1; l < level && l < r.max_level; ++l) total += exp_to_next(r, l);
  return total;
}

int level_for_exp(const ProgressionRules& r, std::uint64_t total_exp) {
  int level = 1;
  std::uint64_t start = 0;
  while (level < r.max_level) {
    const std::uint64_t need = exp_to_next(r, level);
    if (total_exp < start + need) break;
    start += need;
    ++level;
  }
  return level;
}

float level_progress(const ProgressionRules& r, std::uint64_t total_exp) {
  const int level = level_for_exp(r, total_exp);
  if (level >= r.max_level) return 1.0f;
  const std::uint64_t start = exp_at_level_start(r, level);
  const std::uint32_t need = exp_to_next(r, level);
  const double p = static_cast<double>(total_exp - start) / static_cast<double>(need);
  return static_cast<float>(std::clamp(p, 0.0, 1.0));
}

ExpGain add_exp(const ProgressionRules& r, std::uint32_t exp, int level, std::uint32_t gain) {
  ExpGain g;
  g.old_exp = exp;
  g.old_level = level;
  const std::uint64_t sum = static_cast<std::uint64_t>(exp) + gain;
  g.new_exp = static_cast<std::uint32_t>(std::min<std::uint64_t>(sum, std::numeric_limits<std::uint32_t>::max()));
  const int curve_level = level_for_exp(r, g.new_exp);
  g.new_level = std::max(level, curve_level);
  for (int l = level + 1; l <= g.new_level; ++l) g.levels_reached.push_back(l);
  // The bar shows the progress inside the level the curve gives; a character above its curve
  // level (given levels) shows the progress towards its own next level from its level start.
  if (g.new_level == curve_level) {
    g.progress = level_progress(r, g.new_exp);
  } else {
    const std::uint64_t start = exp_at_level_start(r, g.new_level);
    const std::uint32_t need = exp_to_next(r, g.new_level);
    g.progress = need == 0 || g.new_exp <= start
                     ? 0.0f
                     : static_cast<float>(std::min(1.0, static_cast<double>(g.new_exp - start) / need));
  }
  return g;
}

}  // namespace fc::world
