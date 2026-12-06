// The save file of the offline world: <profile-dir>/profile.json (PLAN W2).
//
// One local account with up to 4 characters, one per avatar slot 1..4 (the slot is the avatar:
// CharCreateReq's first byte, R03 §7). Writes are atomic: the JSON goes to profile.json.tmp,
// is flushed to disk, then replaces profile.json in one rename (MoveFileExW with
// MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH), so a crash leaves either the old or the
// new file, never a half-written one.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "world/cash_rules.h"
#include "world/aquarium_data.h"
#include "world/inventory.h"
#include "world/fishing_progress.h"
#include "world/quest_log.h"
#include "world/tournament_log.h"

namespace fc::world {

struct CharacterRecord {
  std::uint32_t char_id = 0;
  int slot = 0;                  // 1..4 = avatar (CHARACTER.FOB id)
  std::string name;              // cp949 bytes as the client sent them
  int level = 1;
  int grade = 1;
  std::uint32_t exp = 0;
  float exp_progress = 0.0f;     // 0..1 inside the current level (MyCharList rec b)
  std::uint32_t grade_exp = 0;
  std::int32_t gold = 0;
  std::int32_t second_currency = 0;
  int strength = 0, luck = 0, focus_power = 0, focus_rate = 0, equip_capacity = 0;
  int hp = 0, hp_max = 0;
  int last_map = -1;             // map index of the last zone join (-1 = never)
  std::uint32_t created = 0;     // time_t of the creation
  Inventory inventory;           // W3: items and keep-net ("inventory" in the file)
  bool has_inventory = false;    // false for a W2 save: the world then gives the starter kit
  FishingProgress fishing;       // W4: keep-net, catalog, species records ("fishing")
  CharacterEffects effects;      // L5: timed item effects (stat foods, +20% exp/ping, shoestring)
  AquariumData aquarium;         // L1b: tanks, their fish, favourites ("aquarium")
  QuestLog quests;               // L2: quest states, start times ("quests")
  TournamentLog tournaments;     // L4: tournaments played, won, prizes ("tournaments")

  nlohmann::json to_json() const;
  static bool from_json(const nlohmann::json& j, CharacterRecord& out, std::string& error);
};

struct ProfileData {
  static constexpr int kVersion = 1;
  std::string account = "local";
  std::uint32_t next_char_id = 1;
  std::uint32_t next_item_uid = 1;  // W3: item and fish serials (unique in the profile)
  int last_selected_slot = 0;    // 1..4 of the last CharSelect, 0 = none
  std::array<std::optional<CharacterRecord>, 4> chars;  // index = slot - 1
  CashAccount cash;              // L5: the account's offline cash and unlocked avatars ("cash")

  nlohmann::json to_json() const;
  static bool from_json(const nlohmann::json& j, ProfileData& out, std::string& error);
};

enum class LoadResult { kLoaded, kMissing, kError };

// Reads <file>. kMissing when the file does not exist (a fresh profile); kError when it exists
// but cannot be parsed (the caller keeps the file untouched and starts empty).
LoadResult load_profile(const std::filesystem::path& file, ProfileData& out, std::string& error);
// Atomic write (see above). Creates the folder. False + error on failure.
bool save_profile(const std::filesystem::path& file, const ProfileData& data, std::string& error);

// %LOCALAPPDATA%\FishingChampRewrite\save\profile.json, or <profile_dir>\profile.json when the
// player gave --profile-dir / FC_PROFILE_DIR.
std::filesystem::path default_save_file(const std::optional<std::filesystem::path>& explicit_profile_dir);

}  // namespace fc::world
