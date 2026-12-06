#include "world/fishing_rules.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <format>
#include <limits>

#include <nlohmann/json.hpp>

#include "fl_data/game_data.h"
#include "world/inventory.h"

namespace fc::world {

using nlohmann::json;

// --------------------------------------------------------------------------- rng

std::uint64_t WorldRng::next_u64() {
  // SplitMix64 (Steele, Lea, Flood 2014).
  std::uint64_t z = (state_ += 0x9E3779B97F4A7C15ull);
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}

double WorldRng::uniform01() { return static_cast<double>(next_u64() >> 11) * 0x1.0p-53; }

// --------------------------------------------------------------------------- species

namespace {

// "102cm" -> 102; "-" or no digits -> 0.
float parse_menu_cm(const std::string& s) {
  float v = 0;
  bool any = false;
  for (char ch : s) {
    if (ch >= '0' && ch <= '9') {
      v = v * 10.0f + static_cast<float>(ch - '0');
      any = true;
    } else if (any) {
      break;
    }
  }
  return any ? v : 0.0f;
}

}  // namespace

SpeciesTable SpeciesTable::from_game_data(const data::GameData& d) {
  SpeciesTable t;
  t.rows.resize(d.items.fish.records.size());
  for (std::size_t i = 0; i < d.items.fish.records.size(); ++i) {
    const data::FishRecord& f = d.items.fish.records[i];
    SpeciesInfo& s = t.rows[i];
    s.id = static_cast<std::uint32_t>(i);
    s.name = f.name;
    s.catalog_no = f.enabled;
    s.category = f.f5103;
    s.f5105 = f.fl5105();
    s.f5106 = f.fl5106();
    s.f5107 = f.fl5107();
    s.f5108 = f.fl5108();
    s.f5109 = f.fl5109();
    s.f510a = f.fl510a();
    s.f510b = f.fl510b();
    s.f510c = f.f510c;
    s.f510d = f.f510d;
    const data::FishMenuRow* m = d.fish_menu.find(static_cast<std::int32_t>(i));
    const float menu_cm = m ? parse_menu_cm(m->max_size) : 0.0f;
    s.max_from_menu = menu_cm > 0.0f;
    s.max_cm = s.max_from_menu ? menu_cm : static_cast<float>(f.f510d);  // A-W4-05
  }
  return t;
}

// --------------------------------------------------------------------------- rules parsing

namespace {

std::int32_t parse_code(const json& v) {
  if (v.is_number_integer()) return v.get<std::int32_t>();
  const std::string s = v.get<std::string>();
  char* end = nullptr;
  const long n = std::strtol(s.c_str(), &end, 16);  // "0x0A0003" or "0A0003"
  if (end == s.c_str() || *end != '\0') throw std::runtime_error("bad bait code '" + s + "'");
  return static_cast<std::int32_t>(n);
}

PoolEntry parse_entry(const json& e) {
  PoolEntry p;
  if (e.is_array()) {  // [id, weight]
    p.fish_id = e.at(0).get<std::uint32_t>();
    p.weight = e.at(1).get<double>();
    return p;
  }
  p.fish_id = e.at("id").get<std::uint32_t>();
  p.weight = e.at("w").get<double>();
  p.day = e.value("day", 1.0);
  p.night = e.value("night", 1.0);
  p.min_level = e.value("min_level", 0);
  return p;
}

}  // namespace

int FishingRules::seat_min_level(int map, int seat) const {
  int lv = 0;
  for (const SeatLevelGate& g : seat_gates) {
    if (g.map == map && g.seat == seat) lv = std::max(lv, g.min_level);
  }
  return lv;
}

bool parse_fishing_rules(const json& j, FishingRules& out, std::string& error) {
  FishingRules r;
  try {
    r.enabled = j.value("enabled", true);
    if (j.contains("bite_delay_s")) {
      const auto d = j.at("bite_delay_s").get<std::array<double, 2>>();
      r.bite_delay_min_s = d[0];
      r.bite_delay_max_s = d[1];
    }
    r.bite_window_s = j.value("bite_window_s", r.bite_window_s);
    if (j.contains("size")) r.size_min_factor = j.at("size").value("min_factor", r.size_min_factor);
    if (j.contains("night")) {
      const auto n = j.at("night").get<std::array<float, 2>>();
      r.night_from_h = n[0];
      r.night_until_h = n[1];
    }
    r.max_cast_distance = j.value("max_cast_distance", r.max_cast_distance);
    r.allow_boss = j.value("allow_boss", r.allow_boss);
    const std::string gold = j.value("catch_gold", std::string("none"));
    if (gold != "none" && gold != "value") {
      error = "fishing: catch_gold must be 'none' or 'value'";
      return false;
    }
    r.catch_gold_value = gold == "value";
    r.sell_value_multiplier = j.value("sell_value_multiplier", r.sell_value_multiplier);
    r.consume_bait = j.value("consume_bait", r.consume_bait);
    r.first_catch_bonus_exp = j.value("first_catch_bonus_exp", r.first_catch_bonus_exp);
    r.fallback_seat_count = j.value("fallback_seat_count", r.fallback_seat_count);
    if (j.contains("starter_bait_code")) r.starter_bait_code = parse_code(j.at("starter_bait_code"));
    if (j.contains("seat_level_gates")) {
      for (const json& g : j.at("seat_level_gates")) {
        r.seat_gates.push_back(
            SeatLevelGate{g.at("map").get<int>(), g.at("seat").get<int>(), g.at("min_level").get<int>()});
      }
    }
    if (j.contains("fight")) {
      const json& f = j.at("fight");
      FightFormula& ff = r.fight;
      ff.turns_per_factor = f.value("turns_per_factor", ff.turns_per_factor);
      ff.difficulty_ref = f.value("difficulty_ref", ff.difficulty_ref);
      ff.turn_chance_base = f.value("turn_chance_base", ff.turn_chance_base);
      ff.turn_chance_per_510a = f.value("turn_chance_per_510a", ff.turn_chance_per_510a);
      ff.bonus_reels = f.value("bonus_reels", ff.bonus_reels);
      ff.p3_base = f.value("p3_base", ff.p3_base);
      ff.p3_per_510b = f.value("p3_per_510b", ff.p3_per_510b);
    }
    if (j.contains("bait_rules")) {
      for (const json& b : j.at("bait_rules")) {
        BaitRule br;
        for (const json& c : b.at("baits")) br.bait_codes.push_back(parse_code(c));
        br.fish = b.at("fish").get<std::vector<std::uint32_t>>();
        br.multiplier = b.at("x").get<double>();
        if (!(br.multiplier >= 0.0)) throw std::runtime_error("bait rule multiplier must be >= 0");
        r.bait_rules.push_back(std::move(br));
      }
    }
    if (j.contains("pools")) {
      for (const json& p : j.at("pools")) {
        const int map = p.at("map").get<int>();
        if (map < 0 || map >= kFishingMaps) {
          error = std::format("fishing: pool map {} out of range 0..10", map);
          return false;
        }
        auto& pool = r.pools[static_cast<std::size_t>(map)];
        if (!pool.empty()) {
          error = std::format("fishing: map {} has two pools", map);
          return false;
        }
        for (const json& e : p.at("fish")) {
          PoolEntry pe = parse_entry(e);
          if (!(pe.weight > 0.0) || !(pe.day >= 0.0) || !(pe.night >= 0.0)) {
            error = std::format("fishing: map {} fish {}: weights must be > 0 (day/night >= 0)", map, pe.fish_id);
            return false;
          }
          pool.push_back(pe);
        }
      }
    }
  } catch (const std::exception& e) {
    error = std::string("fishing: ") + e.what();
    return false;
  }
  if (!(r.bite_delay_min_s > 0.0) || r.bite_delay_max_s < r.bite_delay_min_s || !(r.bite_window_s > 0.0)) {
    error = "fishing: need 0 < bite_delay_s[0] <= bite_delay_s[1] and bite_window_s > 0";
    return false;
  }
  if (!(r.size_min_factor > 0.0) || r.size_min_factor > 1.0) {
    error = "fishing: size.min_factor must be in (0, 1]";
    return false;
  }
  if (!(r.fight.turns_per_factor > 0.0) || !(r.fight.difficulty_ref > 0.0) || r.fight.p3_base < 1) {
    error = "fishing: fight.turns_per_factor, difficulty_ref and p3_base must be positive";
    return false;
  }
  out = std::move(r);
  return true;
}

std::vector<std::string> validate_pools(const FishingRules& r, const SpeciesTable& species) {
  std::vector<std::string> problems;
  for (int map = 0; map < kFishingMaps; ++map) {
    for (const PoolEntry& e : r.pools[static_cast<std::size_t>(map)]) {
      const SpeciesInfo* s = species.find(e.fish_id);
      if (!s) {
        problems.push_back(std::format("map {}: fish {} is not in FISH.FOB", map, e.fish_id));
      } else if (s->category != 0 && !r.allow_boss) {
        problems.push_back(std::format("map {}: fish {} ({}) is a boss fish", map, e.fish_id, s->name));
      } else if (s->catalog_no == 0) {
        problems.push_back(std::format("map {}: fish {} ({}) is not enabled (catalog 0)", map, e.fish_id, s->name));
      } else if (!(s->max_cm > 0.0f)) {
        problems.push_back(std::format("map {}: fish {} ({}) has no size", map, e.fish_id, s->name));
      }
    }
  }
  for (const BaitRule& b : r.bait_rules) {
    for (std::uint32_t id : b.fish) {
      if (!species.find(id)) problems.push_back(std::format("bait rule: fish {} is not in FISH.FOB", id));
    }
  }
  return problems;
}

// --------------------------------------------------------------------------- bites

bool is_night(const FishingRules& r, float hour) {
  // (21.5 <= h && h <= 24) || (0 <= h && h < 5.25)
  return (r.night_from_h <= hour && hour <= 24.0f) || (0.0f <= hour && hour < r.night_until_h);
}

std::vector<std::pair<std::uint32_t, double>> pool_weights(const FishingRules& r, const SpeciesTable& species,
                                                           int map, int level, std::int32_t bait_code, float hour) {
  std::vector<std::pair<std::uint32_t, double>> out;
  const auto* pool = r.pool(map);
  if (!pool) return out;
  const bool night = is_night(r, hour);
  for (const PoolEntry& e : *pool) {
    const SpeciesInfo* s = species.find(e.fish_id);
    if (!s || !(s->max_cm > 0.0f)) continue;
    if (s->category != 0 && !r.allow_boss) continue;
    if (s->catalog_no == 0) continue;
    if (level < e.min_level) continue;
    double w = e.weight * (night ? e.night : e.day);
    if (bait_code != 0) {
      for (const BaitRule& b : r.bait_rules) {
        if (std::find(b.bait_codes.begin(), b.bait_codes.end(), bait_code) == b.bait_codes.end()) continue;
        if (std::find(b.fish.begin(), b.fish.end(), e.fish_id) != b.fish.end()) w *= b.multiplier;
      }
    }
    if (w > 0.0) out.emplace_back(e.fish_id, w);
  }
  return out;
}

std::optional<BiteDecision> roll_bite(const FishingRules& r, const SpeciesTable& species, int map, int level,
                                      std::int32_t bait_code, float hour, WorldRng& rng) {
  const auto weights = pool_weights(r, species, map, level, bait_code, hour);
  if (weights.empty()) return std::nullopt;
  BiteDecision d;
  d.delay_s = static_cast<float>(rng.uniform(r.bite_delay_min_s, r.bite_delay_max_s));
  double total = 0;
  for (const auto& [id, w] : weights) total += w;
  double pick = rng.uniform01() * total;
  d.fish_id = weights.back().first;
  for (const auto& [id, w] : weights) {
    if (pick < w) {
      d.fish_id = id;
      break;
    }
    pick -= w;
  }
  // A-W4-05: factor = lo + (1 - lo) * triangular(0..1) in [lo, 1).
  const double u1 = rng.uniform01(), u2 = rng.uniform01();
  const double lo = r.size_min_factor;
  d.factor = static_cast<float>(lo + (1.0 - lo) * 0.5 * (u1 + u2));
  if (!(d.factor > 0.0f)) d.factor = std::numeric_limits<float>::min();
  if (d.factor > 1.0f) d.factor = 1.0f;
  const SpeciesInfo& s = *species.find(d.fish_id);
  // The client prints two decimals ("%.2f"): round the length to 0.01 cm.
  double len = std::round(static_cast<double>(d.factor) * s.max_cm * 100.0) / 100.0;
  if (len < 0.01) len = 0.01;
  d.length_cm = static_cast<float>(len);
  return d;
}

// --------------------------------------------------------------------------- fight

float client_distance(const SpeciesInfo& s, float length_cm, int level) {
  float d = length_cm * s.f5106;
  if (level < 11) d = d * 0.15f;
  return d;
}

namespace {

std::uint16_t clamp_u16(double v, double lo = 0.0) {
  if (!(v >= lo)) v = lo;
  if (v > 65535.0) v = 65535.0;
  return static_cast<std::uint16_t>(std::llround(v));
}

}  // namespace

FightParams fight_params(const FishingRules& r, const SpeciesInfo& s, float length_cm, int level, int hp) {
  const FightFormula& f = r.fight;
  FightParams p;
  p.distance = client_distance(s, length_cm, level);
  // Hits to land = distance / expected gain per hit = factor * turns_per_factor * f5108 / difficulty_ref
  // at EVERY level (A-FIX4-01): d_max is the client's distance of the largest fish AT THIS LEVEL
  // (x0.15 below level 11), so a beginner needs as many reel turns as a level-30 player.
  // The expected gain per hit is p0 + chance * bonus: chance = p1 / 2 % (A-FIX4-02),
  // bonus = p2 * p3 / 100, a fish turn being worth about bonus_reels hits. p0 is an
  // integer >= 1 (ftol), so p0 = floor(E / (1 + chance * bonus_reels)) and the
  // fraction moves into the bonus: the expected gain stays E even when p0 is small (a level-1 Loach).
  const double difficulty = s.f5108 > 0.0f ? static_cast<double>(s.f5108) : f.difficulty_ref;
  const double d_max = static_cast<double>(client_distance(s, s.max_cm, level));
  const double gain = d_max * f.difficulty_ref / (f.turns_per_factor * difficulty);  // E
  const int chance_pct = f.turn_chance_base + f.turn_chance_per_510a * static_cast<int>(std::lround(s.f510a));
  p.p1 = clamp_u16(2.0 * chance_pct);
  const double chance = static_cast<double>(p.p1 / 2) / 100.0;  // the client's integer p1 / 2 %
  const int p3 = f.p3_base + f.p3_per_510b * static_cast<int>(std::lround(s.f510b));
  p.p3 = clamp_u16(p3, 1.0);
  double bonus;
  if (chance > 0.0) {
    p.p0 = clamp_u16(std::floor(gain / (1.0 + chance * f.bonus_reels)), 1.0);
    bonus = std::max(0.0, (gain - static_cast<double>(p.p0)) / chance);
  } else {
    p.p0 = clamp_u16(gain, 1.0);
    bonus = static_cast<double>(p.p0) * f.bonus_reels;
  }
  p.p2 = clamp_u16(bonus * 100.0 / p.p3);
  // FIX5 (A-FIX5-01): the character's HP as it is (the client's own HP after the fight, s4, plus
  // the regeneration since, A-FIX5-03). 0 is possible: the line then snaps at the first danger tick.
  p.p4 = static_cast<std::int16_t>(std::clamp(hp, 0, 32767));
  p.gauge_a = clamp_u16(s.f5108);
  p.gauge_b = static_cast<std::int32_t>(std::min<double>(p.distance, std::numeric_limits<std::int32_t>::max()));
  p.flag = 0;
  return p;
}

std::array<std::int32_t, 5> fight_table_row(const FightParams& p) {
  // (int)((uint)u16 * 100) >> 2 for p0..p3, (short)p4 * 100 >> 2.
  return {static_cast<std::int32_t>(static_cast<std::uint32_t>(p.p0) * 100u) >> 2,
          static_cast<std::int32_t>(static_cast<std::uint32_t>(p.p1) * 100u) >> 2,
          static_cast<std::int32_t>(static_cast<std::uint32_t>(p.p2) * 100u) >> 2,
          static_cast<std::int32_t>(static_cast<std::uint32_t>(p.p3) * 100u) >> 2,
          (static_cast<std::int32_t>(p.p4) * 100) >> 2};
}

// --------------------------------------------------------------------------- rewards


std::uint32_t catch_value(const FishingRules& r, const SpeciesInfo& s, float length_cm) {
  return catch_value(r, s.f5108, s.f5105, length_cm);
}

std::uint32_t catch_value(const FishingRules& r, float f5108, float f5105, float length_cm) {
  // The original shop's sell price of the fish (A-O1-06), so the gold paid by
  // SellAllFish/ItemSell equals the "Sell price" the client shows in the keep-net panel. Since
  // L11 it is computed when the fish is sold (the record's field is the catch map, A-L11-01).
  const std::uint32_t base = fish_sell_price(f5108, f5105, length_cm, false);
  const double v = std::floor(static_cast<double>(base) * r.sell_value_multiplier);
  if (!(v > 0.0)) return 0;
  return v >= 4294967295.0 ? 0xFFFFFFFFu : static_cast<std::uint32_t>(v);
}

}  // namespace fc::world
