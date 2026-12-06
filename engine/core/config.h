// Locating the original game install (the asset source) and the profile folder.
//
// Game folder resolution order (PLAN §1.2.1), first hit wins:
//   1. --game-dir <path> on the command line
//   2. environment variable FC_GAME_DIR
//   3. "game_dir" in fishingchamp.json next to the exe
//   4. the default install path C:\Program Files (x86)\Gamescampus\FishingChamp
//
// Profile folder (log, saves, caches), first hit wins:
//   1. --profile-dir <path>   2. env FC_PROFILE_DIR   3. %LOCALAPPDATA%\FishingChampRewrite
#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace fc::config {

enum class Source { CommandLine, Environment, ConfigFile, Default };
const char* to_string(Source s);

struct GameDir {
  std::filesystem::path path;
  Source source = Source::Default;
  // True when <path>\Models\NGR.IGD exists: the cheapest proof this is a real install.
  bool looks_valid = false;
};

// `cli_value`: the --game-dir argument if given. `exe_dir`: where to look for fishingchamp.json.
GameDir resolve_game_dir(const std::optional<std::filesystem::path>& cli_value,
                         const std::filesystem::path& exe_dir);

std::filesystem::path resolve_profile_dir(const std::optional<std::filesystem::path>& cli_value);

// Reads "game_dir" from a fishingchamp.json file. Empty when absent or unreadable.
std::optional<std::filesystem::path> read_game_dir_from_json(const std::filesystem::path& json_file);

// Reads an environment variable as a path (empty optional when unset or empty).
std::optional<std::filesystem::path> env_path(const wchar_t* name);

}  // namespace fc::config
