// Well-known folders: the exe folder, the per-user data folder, the default install folder.
#pragma once

#include <filesystem>

namespace fc::paths {

// Folder that contains the running executable.
std::filesystem::path exe_dir();

// %LOCALAPPDATA% (falls back to the temp folder if unset).
std::filesystem::path local_app_data();

// %LOCALAPPDATA%\FishingChampRewrite: log, save files and caches by default.
std::filesystem::path default_profile_dir();

// Where the original installer puts the game (read-only for us).
inline const wchar_t* kDefaultGameDir = L"C:\\Program Files (x86)\\Gamescampus\\FishingChamp";

}  // namespace fc::paths
