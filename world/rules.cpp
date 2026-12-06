#include "world/rules.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

#include <nlohmann/json.hpp>

namespace fc::world {
namespace {

#include "world/world_rules_embedded.inc"  // kWorldRulesJson (cmake/embed_text.cmake)

using nlohmann::json;

template <class T>
void get(const json& j, const char* key, T& out) {
  if (j.contains(key)) out = j.at(key).get<T>();
}

template <class T>
void get_u8(const json& j, const char* key, T& out) {
  if (!j.contains(key)) return;
  const int v = j.at(key).get<int>();
  if (v < 0 || v > 255) throw std::runtime_error(std::string(key) + " must be 0..255");
  out = static_cast<T>(v);
}

}  // namespace

std::string_view embedded_rules_text() { return kWorldRulesJson; }

bool parse_rules(std::string_view json_text, WorldRules& out, std::string& error) {
  WorldRules r;
  try {
    const json j = json::parse(json_text, nullptr, true, /*ignore_comments=*/true);
    if (j.contains("login")) {
      const json& l = j.at("login");
      get(l, "gs_key", r.gs_key);
      get(l, "login_reply_u32", r.login_reply_u32);
    }
    if (j.contains("servers")) {
      const json& s = j.at("servers");
      get(s, "host", r.server_host);
      get(s, "base_port", r.base_port);
      if (s.contains("record_u16")) r.server_record_u16 = s.at("record_u16").get<std::array<std::int16_t, 4>>();
    }
    if (!j.contains("maps") || !j.at("maps").is_array() || j.at("maps").size() != kMapCount) {
      error = "rules: 'maps' must list exactly 11 maps";
      return false;
    }
    for (const json& m : j.at("maps")) {
      MapRule mr;
      get(m, "index", mr.index);
      get(m, "server_id", mr.server_id);
      get(m, "name", mr.name);
      get(m, "enabled", mr.enabled);
      get(m, "min_level", mr.min_level);
      if (m.contains("spawn")) {
        const auto sp = m.at("spawn").get<std::array<float, 2>>();
        mr.spawn_x = sp[0];
        mr.spawn_z = sp[1];
      }
      if (mr.index != static_cast<int>(r.maps.size())) {
        error = "rules: maps must be listed in index order 0..10";
        return false;
      }
      if (mr.server_id < 10 || mr.server_id > 20) {
        error = "rules: server_id must be 10..20 (jump table 0x4976D0)";
        return false;
      }
      r.maps.push_back(std::move(mr));
    }
    get(j, "enforce_map_min_level", r.enforce_map_min_level);
    if (j.contains("channels")) {
      const json& c = j.at("channels");
      get(c, "per_map", r.channels_per_map);
      if (c.contains("load")) r.channel_load = c.at("load").get<std::array<std::int16_t, 3>>();
      get(c, "zone_list_f2", r.zone_list_f2);
      if (r.channels_per_map < 1 || r.channels_per_map > 15) {
        error = "rules: channels.per_map must be 1..15 (the client keeps 15 rows)";
        return false;
      }
    }
    if (j.contains("characters")) {
      const json& c = j.at("characters");
      get(c, "playable_avatars", r.playable_avatars);
      get(c, "name_min_bytes", r.name_min_bytes);
      get(c, "name_max_bytes", r.name_max_bytes);
      get(c, "object_id_base", r.object_id_base);
      if (c.contains("start")) {
        const json& s = c.at("start");
        StartCharacter& st = r.start;
        get(s, "level", st.level);
        get(s, "grade", st.grade);
        get(s, "exp", st.exp);
        get(s, "grade_exp", st.grade_exp);
        get(s, "gold", st.gold);
        get(s, "second_currency", st.second_currency);
        get(s, "strength", st.strength);
        get(s, "luck", st.luck);
        get(s, "focus_power", st.focus_power);
        get(s, "focus_rate", st.focus_rate);
        get(s, "equip_capacity", st.equip_capacity);
        get(s, "hp", st.hp);
        get(s, "hp_max", st.hp_max);
      }
      if (r.name_max_bytes < r.name_min_bytes || r.name_max_bytes > 34) {
        error = "rules: name_max_bytes must be >= name_min_bytes and <= 34 (slot +0x05..+0x27)";
        return false;
      }
    }
    if (j.contains("inventory_sizes")) {
      const json& s = j.at("inventory_sizes");
      get_u8(s, "bag1", r.bag1);
      get_u8(s, "bag2", r.bag2);
      get_u8(s, "keep_net", r.keep_net);
      get_u8(s, "aqua_fish", r.aqua_fish);
      get_u8(s, "bag4", r.bag4);
      get_u8(s, "f952c", r.f952c);
    }
    if (j.contains("time")) {
      const json& t = j.at("time");
      std::string mode = "local";
      get(t, "mode", mode);
      if (mode != "local" && mode != "fixed") {
        error = "rules: time.mode must be 'local' or 'fixed'";
        return false;
      }
      r.fixed_time = mode == "fixed";
      get(t, "hour", r.fixed_hour);
      get(t, "minute", r.fixed_minute);
    }
    if (j.contains("weather")) {
      get_u8(j.at("weather"), "kind", r.weather_kind);
      get_u8(j.at("weather"), "value", r.weather_value);
    }
    if (j.contains("items")) {
      const json& it = j.at("items");
      get(it, "stack_max", r.stack_max);
      get(it, "buy_qty_max", r.buy_qty_max);
      get(it, "rod_wear_per_catch", r.rod_wear_per_catch);
      get(it, "rod_wear_per_lost_fight", r.rod_wear_per_lost_fight);
      if (r.stack_max < 1 || r.stack_max > 255 || r.buy_qty_max < 1 || r.buy_qty_max > 255) {
        error = "rules: items.stack_max and items.buy_qty_max must be 1..255 (u8 counts)";
        return false;
      }
      for (const json& k : it.value("starter_kit", json::array())) {
        StarterItem s;
        const std::string hex = k.at("key").get<std::string>();  // "0a0003" = ITEM key bytes
        s.key = static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16));
        get(k, "avatar_byte", s.avatar_byte);
        get(k, "equip_slot", s.equip_slot);
        get(k, "count", s.count);
        if (hex.size() != 6 || s.equip_slot < 0 || s.equip_slot > 13 || s.count < 1 || s.count > 255) {
          error = "rules: starter_kit entries need a 6-digit hex key, equip_slot 0..13, count 1..255";
          return false;
        }
        r.starter_kit.push_back(s);
      }
    }
    // W4: fishing and progression rules (their own parsers, world/fishing_rules.cpp, progression.cpp).
    if (j.contains("fishing") && !parse_fishing_rules(j.at("fishing"), r.fishing, error)) return false;
    if (j.contains("progression") && !parse_progression_rules(j.at("progression"), r.progression, error)) return false;
    if (j.contains("cash_shop") && !parse_cash_rules(j.at("cash_shop"), r.cash, error)) return false;  // L5
    if (j.contains("aquarium") && !parse_aquarium_rules(j.at("aquarium"), r.aquarium, error)) return false;  // L1b
    // L6: the NPC fishers (world/bots.cpp).
    if (j.contains("bots") && !parse_bot_rules(j.at("bots"), r.bots, error)) return false;
    // L4: tournaments (world/tournament.cpp).
    if (j.contains("tournament") && !parse_tournament_rules(j.at("tournament"), r.tournament, error)) return false;
    if (j.contains("quests") && !parse_quest_rules(j.at("quests"), r.quests, error)) return false;  // L2
    // L3: bait collection and cooking (world/cook_rules.cpp).
    if (j.contains("cooking") && !parse_cooking_rules(j.at("cooking"), r.cooking, error)) return false;
  } catch (const std::exception& e) {
    error = std::string("rules: ") + e.what();
    return false;
  }
  out = std::move(r);
  return true;
}

bool load_rules_file(const std::filesystem::path& file, WorldRules& out, std::string& error) {
  std::ifstream in(file, std::ios::binary);
  if (!in) {
    error = "cannot open " + file.string();
    return false;
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  std::string merged;
  if (!resolve_rules_overlay(ss.str(), merged, error)) return false;
  return parse_rules(merged, out, error);
}

bool resolve_rules_overlay(std::string_view json_text, std::string& merged, std::string& error) {
  try {
    json patch = json::parse(json_text, nullptr, true, /*ignore_comments=*/true);
    if (!patch.is_object() || !patch.contains("$extends")) {
      merged = std::string(json_text);
      return true;
    }
    if (patch.at("$extends") != "builtin") {
      error = "rules: \"$extends\" must be \"builtin\"";
      return false;
    }
    patch.erase("$extends");
    json base = json::parse(embedded_rules_text(), nullptr, true, /*ignore_comments=*/true);
    base.merge_patch(patch);
    merged = base.dump();
    return true;
  } catch (const std::exception& e) {
    error = std::string("rules: ") + e.what();
    return false;
  }
}

const WorldRules& default_rules() {
  static const WorldRules rules = [] {
    WorldRules r;
    std::string error;
    if (!parse_rules(embedded_rules_text(), r, error)) {
      std::fprintf(stderr, "embedded data/world_rules.json is broken: %s\n", error.c_str());
      std::abort();
    }
    return r;
  }();
  return rules;
}

}  // namespace fc::world
