#include "world/cook_rules.h"

#include <algorithm>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace fc::world {

using nlohmann::json;

namespace {

// "0a001b" (ITEM key bytes, as in items.starter_kit) or a number.
std::uint32_t parse_key(const json& k) {
  if (k.is_string()) {
    const std::string hex = k.get<std::string>();
    if (hex.size() != 6) throw std::runtime_error("item keys are 6 hex digits");
    return static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16));
  }
  return k.get<std::uint32_t>();
}

std::vector<WeightedItem> parse_items(const json& list) {
  std::vector<WeightedItem> out;
  for (const json& e : list) {
    WeightedItem w;
    w.key = parse_key(e.at("key"));
    w.weight = e.value("weight", 1);
    if (e.contains("count")) {
      const auto c = e.at("count").get<std::array<int, 2>>();
      w.count_min = c[0];
      w.count_max = c[1];
    }
    if (w.key == 0 || w.weight < 1 || w.count_min < 1 || w.count_max < w.count_min || w.count_max > 255) {
      throw std::runtime_error("items need a key, weight >= 1 and count 1..255 (min <= max)");
    }
    out.push_back(w);
  }
  return out;
}

bool weights_ok(const std::array<int, 3>& w) {
  return std::all_of(w.begin(), w.end(), [](int x) { return x >= 0; }) && w[0] + w[1] + w[2] > 0;
}

}  // namespace

bool parse_cooking_rules(const json& j, CookingRules& out, std::string& error) {
  CookingRules r;
  try {
    if (j.contains("bait")) {
      const json& b = j.at("bait");
      BaitCollectRules& br = r.bait;
      br.enabled = b.value("enabled", br.enabled);
      br.min_seconds = b.value("min_seconds", br.min_seconds);
      br.max_seconds = b.value("max_seconds", br.max_seconds);
      br.spot_margin = b.value("spot_margin", br.spot_margin);
      if (b.contains("result_weights")) br.result_weights = b.at("result_weights").get<std::array<int, 3>>();
      if (b.contains("found")) br.found = parse_items(b.at("found"));
      if (b.contains("special")) br.special = parse_items(b.at("special"));
      if (!weights_ok(br.result_weights) || br.min_seconds < 0 || br.max_seconds <= br.min_seconds ||
          br.spot_margin < 0) {
        error = "cooking.bait: result_weights >= 0 (sum > 0), 0 <= min_seconds < max_seconds, spot_margin >= 0";
        return false;
      }
      if ((br.result_weights[1] > 0 && br.found.empty()) || (br.result_weights[2] > 0 && br.special.empty())) {
        error = "cooking.bait: a result with weight > 0 needs its item list (found / special)";
        return false;
      }
    }
    if (j.contains("cook")) {
      const json& c = j.at("cook");
      CookRules& cr = r.cook;
      cr.enabled = c.value("enabled", cr.enabled);
      if (c.contains("min_seconds")) cr.min_seconds = c.at("min_seconds").get<std::array<double, 3>>();
      cr.max_seconds = c.value("max_seconds", cr.max_seconds);
      if (c.contains("outcome_weights")) cr.outcome_weights = c.at("outcome_weights").get<std::array<int, 3>>();
      if (c.contains("dishes")) {
        cr.dishes.clear();
        for (const json& d : c.at("dishes")) cr.dishes.push_back(parse_key(d));
      }
      if (c.contains("dish_count")) cr.dish_count = c.at("dish_count").get<std::array<int, 3>>();
      const double longest = *std::max_element(cr.min_seconds.begin(), cr.min_seconds.end());
      if (!weights_ok(cr.outcome_weights) || cr.dishes.empty() || longest >= cr.max_seconds ||
          std::any_of(cr.min_seconds.begin(), cr.min_seconds.end(), [](double s) { return s < 0; }) ||
          std::any_of(cr.dish_count.begin(), cr.dish_count.end(), [](int n) { return n < 0 || n > 255; })) {
        error = "cooking.cook: outcome_weights >= 0 (sum > 0), dishes not empty, min_seconds >= 0 and below "
                "max_seconds, dish_count 0..255";
        return false;
      }
    }
  } catch (const std::exception& e) {
    error = std::string("cooking: ") + e.what();
    return false;
  }
  out = std::move(r);
  return true;
}

}  // namespace fc::world
