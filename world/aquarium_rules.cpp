#include "world/aquarium_rules.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace fc::world {

using nlohmann::json;

namespace {

constexpr double kDay = 86400.0;

std::uint32_t parse_key(const json& v) {
  if (v.is_number_integer()) return v.get<std::uint32_t>();
  const std::string s = v.get<std::string>();
  char* end = nullptr;
  const unsigned long n = std::strtoul(s.c_str(), &end, 16);  // "0e0009" or "0x0E0009"
  if (end == s.c_str() || *end != '\0') throw std::runtime_error("bad item key '" + s + "'");
  return static_cast<std::uint32_t>(n);
}

// Length of the overlap of [a0, a1].
double overlap(double a0, double a1, double b0, double b1) { return std::max(0.0, std::min(a1, b1) - std::max(a0, b0)); }

}  // namespace

bool parse_aquarium_rules(const json& j, AquariumRules& out, std::string& error) {
  AquariumRules r;
  try {
    if (j.contains("starter_tank")) r.starter_tank = parse_key(j.at("starter_tank"));
    if (j.contains("upgrade_chain")) {
      r.upgrade_chain.clear();
      for (const json& k : j.at("upgrade_chain")) r.upgrade_chain.push_back(parse_key(k));
    }
    r.max_aquariums = j.value("max_aquariums", r.max_aquariums);
    r.name_max_bytes = j.value("name_max_bytes", r.name_max_bytes);
    if (j.contains("fish")) {
      const json& f = j.at("fish");
      r.freshness_max = f.value("freshness_max", r.freshness_max);
      r.food_start = f.value("food_start", r.food_start);
      r.food_max = f.value("food_max", r.food_max);
      r.food_per_day = f.value("food_per_day", r.food_per_day);
      r.hunger_loss_per_day = f.value("hunger_loss_per_day", r.hunger_loss_per_day);
    }
    if (j.contains("water")) {
      const json& w = j.at("water");
      r.water_per_day = w.value("per_day", r.water_per_day);
      r.water_max = w.value("max", r.water_max);
      r.dirty_water = w.value("dirty", r.dirty_water);
      r.dirty_multiplier = w.value("dirty_multiplier", r.dirty_multiplier);
      r.water_change_price = w.value("change_price", r.water_change_price);
    }
    if (j.contains("feed")) {
      const json& f = j.at("feed");
      if (f.contains("items")) {
        const json& items = f.at("items");
        if (!items.is_array() || items.size() != 3) throw std::runtime_error("feed.items needs 3 entries");
        for (std::size_t i = 0; i < 3; ++i) {
          r.feed_items[i] = parse_key(items[i].at("key"));
          r.feed_fallback_price[i] = items[i].value("fallback_price", r.feed_fallback_price[i]);
          r.feed_units[i] = items[i].value("units", r.feed_units[i]);
        }
      }
      r.freshness_per_food = f.value("freshness_per_food", r.freshness_per_food);
      r.feed_amount_max = f.value("amount_max", r.feed_amount_max);
    }
    r.favourites_max = j.value("favourites_max", r.favourites_max);
  } catch (const std::exception& e) {
    error = std::string("aquarium: ") + e.what();
    return false;
  }
  if (r.upgrade_chain.empty()) {
    error = "aquarium: upgrade_chain is empty";
    return false;
  }
  if (r.max_aquariums < 1 || r.name_max_bytes < 1 || r.freshness_max <= 0.0 || r.food_per_day < 0.0 ||
      r.water_per_day < 0.0 || r.dirty_multiplier < 1.0 || r.favourites_max < 0 || r.feed_amount_max < 1) {
    error = "aquarium: a number is out of range";
    return false;
  }
  out = std::move(r);
  return true;
}

std::int64_t aqua_day(std::time_t t) { return static_cast<std::int64_t>(t) / 86400; }

// 1970-01-01 was a Thursday: +3 makes Monday the first day of a week.
std::int64_t aqua_week(std::time_t t) { return (aqua_day(t) + 3) / 7; }

bool age_tank(Tank& tank, const AquariumRules& r, std::time_t now) {
  const auto now32 = static_cast<std::uint32_t>(now);
  if (tank.updated == 0) {
    tank.updated = now32;
    return true;
  }
  if (now32 <= tank.updated) return false;
  const double days = static_cast<double>(now32 - tank.updated) / kDay;
  // Water rises linearly until water_max; from day `dirty_from` on it is dirty.
  const double w0 = tank.water;
  double dirty_from = std::numeric_limits<double>::infinity();
  if (w0 >= r.dirty_water) {
    dirty_from = 0.0;
  } else if (r.water_per_day > 0.0 && r.dirty_water <= r.water_max) {
    dirty_from = (r.dirty_water - w0) / r.water_per_day;
  }
  tank.water = std::min(r.water_max, w0 + days * r.water_per_day);
  for (auto& of : tank.fish) {
    if (!of || !of->alive()) continue;
    AquaFish& f = *of;
    if (r.food_per_day <= 0.0) continue;
    const double need = days * r.food_per_day;
    if (f.food >= need) {
      f.food -= need;
      continue;
    }
    const double fed_days = f.food / r.food_per_day;  // the fish is hungry from here to `days`
    f.food = 0.0;
    const double hungry = days - fed_days;
    const double dirty_hungry = overlap(fed_days, days, dirty_from, days);
    const double loss = r.hunger_loss_per_day * (hungry + (r.dirty_multiplier - 1.0) * dirty_hungry);
    f.freshness = std::max(0.0, f.freshness - loss);
  }
  tank.updated = now32;
  return true;
}

double feed_units(const AquariumRules& r, const std::array<std::uint32_t, 3>& n) {
  double u = 0.0;
  for (std::size_t i = 0; i < 3; ++i) u += static_cast<double>(n[i]) * r.feed_units[i];
  return u;
}

std::vector<int> feed_tank(Tank& tank, const AquariumRules& r, double units) {
  std::vector<int> fed;
  for (std::size_t s = 0; s < tank.fish.size(); ++s) {
    auto& f = tank.fish[s];
    if (!f || !f->alive()) continue;  // a dead fish does not eat (A-L1B-08)
    f->food = std::min(r.food_max, f->food + units);
    f->freshness = std::min(r.freshness_max, f->freshness + units * r.freshness_per_food);
    fed.push_back(static_cast<int>(s));
  }
  return fed;
}

std::int64_t next_tank(const AquariumRules& r, std::uint32_t item) {
  for (std::size_t i = 0; i < r.upgrade_chain.size(); ++i) {
    if (r.upgrade_chain[i] != item) continue;
    return i + 1 < r.upgrade_chain.size() ? static_cast<std::int64_t>(r.upgrade_chain[i + 1]) : 0;
  }
  return -1;
}

}  // namespace fc::world
