#include "world/profile.h"

#include <windows.h>

#include <cstdio>
#include <fstream>
#include <sstream>

#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"

namespace fc::world {

using nlohmann::json;

json CharacterRecord::to_json() const {
  json j{{"char_id", char_id},
              {"slot", slot},
              {"name", text::cp949_to_utf8(name)},  // the file is UTF-8; the game keeps cp949
              {"level", level},
              {"grade", grade},
              {"exp", exp},
              {"exp_progress", exp_progress},
              {"grade_exp", grade_exp},
              {"gold", gold},
              {"second_currency", second_currency},
              {"strength", strength},
              {"luck", luck},
              {"focus_power", focus_power},
              {"focus_rate", focus_rate},
              {"equip_capacity", equip_capacity},
              {"hp", hp},
              {"hp_max", hp_max},
              {"last_map", last_map},
              {"created", created}};
  j["fishing"] = fishing.to_json();  // W4: catalog, species records, best fish
  j["effects"] = effects.to_json();  // L5: timed item effects
  j["aquarium"] = aquarium.to_json();  // L1b
  j["quests"] = quests.to_json();    // L2
  j["tournaments"] = tournaments.to_json();  // L4
  if (has_inventory) {
    const json inv = inventory.to_json();
    j["inventory"] = inv.at("items");
    j["keepnet"] = inv.at("keepnet");  // {count, fish}: scenario `expect world /char/keepnet/count`
    if (inv.contains("temp")) j["temp_item"] = inv.at("temp");  // L3: the pending reward (container 8)
  }
  return j;
}

bool CharacterRecord::from_json(const json& j, CharacterRecord& out, std::string& error) {
  try {
    CharacterRecord c;
    c.char_id = j.at("char_id").get<std::uint32_t>();
    c.slot = j.at("slot").get<int>();
    c.name = text::utf8_to_cp949(j.at("name").get<std::string>());
    c.level = j.value("level", 1);
    c.grade = j.value("grade", 1);
    c.exp = j.value("exp", 0u);
    c.exp_progress = j.value("exp_progress", 0.0f);
    c.grade_exp = j.value("grade_exp", 0u);
    c.gold = j.value("gold", 0);
    c.second_currency = j.value("second_currency", 0);
    c.strength = j.value("strength", 0);
    c.luck = j.value("luck", 0);
    c.focus_power = j.value("focus_power", 0);
    c.focus_rate = j.value("focus_rate", 0);
    c.equip_capacity = j.value("equip_capacity", 0);
    c.hp = j.value("hp", 0);
    c.hp_max = j.value("hp_max", 0);
    c.last_map = j.value("last_map", -1);
    c.created = j.value("created", 0u);
    if (j.contains("inventory")) {
      json inv{{"items", j.at("inventory")}};
      if (j.contains("keepnet")) inv["keepnet"] = j.at("keepnet");
      if (j.contains("temp_item")) inv["temp"] = j.at("temp_item");  // L3
      c.inventory = Inventory::from_json(inv);
      c.has_inventory = true;
    }
    if (j.contains("fishing") && !FishingProgress::from_json(j.at("fishing"), c.fishing, error)) return false;
    if (j.contains("effects")) c.effects = CharacterEffects::from_json(j.at("effects"));  // L5
    if (j.contains("aquarium") && !AquariumData::from_json(j.at("aquarium"), c.aquarium, error)) return false;  // L1b
    if (j.contains("quests") && !QuestLog::from_json(j.at("quests"), c.quests, error)) return false;  // L2
    if (j.contains("tournaments") && !TournamentLog::from_json(j.at("tournaments"), c.tournaments, error)) return false;  // L4
    if (c.slot < 1 || c.slot > 4) {
      error = "character slot must be 1..4";
      return false;
    }
    out = std::move(c);
    return true;
  } catch (const std::exception& e) {
    error = e.what();
    return false;
  }
}

json ProfileData::to_json() const {
  json chars_json = json::array();
  for (const auto& c : chars) {
    if (c) chars_json.push_back(c->to_json());
  }
  json j{{"version", kVersion},
         {"account", account},
         {"next_char_id", next_char_id},
         {"next_item_uid", next_item_uid},
         {"last_selected_slot", last_selected_slot},
         {"characters", chars_json}};
  if (cash.initialized) j["cash"] = cash.to_json();  // L5: offline cash (not real money)
  return j;
}

bool ProfileData::from_json(const json& j, ProfileData& out, std::string& error) {
  try {
    ProfileData p;
    const int version = j.at("version").get<int>();
    if (version != kVersion) {
      error = "unsupported profile version " + std::to_string(version);
      return false;
    }
    p.account = j.value("account", std::string("local"));
    p.next_char_id = j.value("next_char_id", 1u);
    p.next_item_uid = j.value("next_item_uid", 1u);
    p.last_selected_slot = j.value("last_selected_slot", 0);
    if (j.contains("cash")) p.cash = CashAccount::from_json(j.at("cash"));  // L5
    for (const json& cj : j.value("characters", json::array())) {
      CharacterRecord c;
      if (!CharacterRecord::from_json(cj, c, error)) return false;
      auto& dst = p.chars[static_cast<std::size_t>(c.slot - 1)];
      if (dst) {
        error = "two characters in slot " + std::to_string(c.slot);
        return false;
      }
      if (c.char_id >= p.next_char_id) p.next_char_id = c.char_id + 1;
      for (const auto& [loc, it] : c.inventory.all_items()) {
        if (it.uid >= p.next_item_uid) p.next_item_uid = it.uid + 1;
      }
      for (const auto& f : c.inventory.keep_net()) {
        if (f && f->uid >= p.next_item_uid) p.next_item_uid = f->uid + 1;
      }
      dst = std::move(c);
    }
    out = std::move(p);
    return true;
  } catch (const std::exception& e) {
    error = e.what();
    return false;
  }
}

LoadResult load_profile(const std::filesystem::path& file, ProfileData& out, std::string& error) {
  std::error_code ec;
  if (!std::filesystem::exists(file, ec)) return LoadResult::kMissing;
  std::ifstream in(file, std::ios::binary);
  if (!in) {
    error = "cannot open " + file.string();
    return LoadResult::kError;
  }
  std::ostringstream ss;
  ss << in.rdbuf();
  try {
    const json j = json::parse(ss.str());
    if (!ProfileData::from_json(j, out, error)) return LoadResult::kError;
  } catch (const std::exception& e) {
    error = e.what();
    return LoadResult::kError;
  }
  return LoadResult::kLoaded;
}

bool save_profile(const std::filesystem::path& file, const ProfileData& data, std::string& error) {
  std::error_code ec;
  if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
  const std::filesystem::path tmp = std::filesystem::path(file).concat(L".tmp");
  const std::string text = data.to_json().dump(2) + "\n";
  // Write and flush the temporary file to disk.
  HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    error = "cannot create " + tmp.string();
    return false;
  }
  DWORD written = 0;
  const BOOL ok_write = WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
  const BOOL ok_flush = FlushFileBuffers(h);
  CloseHandle(h);
  if (!ok_write || written != text.size() || !ok_flush) {
    DeleteFileW(tmp.c_str());
    error = "cannot write " + tmp.string();
    return false;
  }
  // One rename replaces the old file.
  if (!MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    DeleteFileW(tmp.c_str());
    error = "cannot replace " + file.string() + " (error " + std::to_string(GetLastError()) + ")";
    return false;
  }
  return true;
}

std::filesystem::path default_save_file(const std::optional<std::filesystem::path>& explicit_profile_dir) {
  const std::filesystem::path dir = config::resolve_profile_dir(explicit_profile_dir);
  if (dir == paths::default_profile_dir()) return dir / L"save" / L"profile.json";
  return dir / L"profile.json";
}

}  // namespace fc::world
