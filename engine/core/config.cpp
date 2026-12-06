#include "engine/core/config.h"

#include <windows.h>

#include <fstream>
#include <nlohmann/json.hpp>

#include "engine/core/paths.h"
#include "engine/core/text.h"

namespace fc::config {

const char* to_string(Source s) {
  switch (s) {
    case Source::CommandLine: return "command line (--game-dir)";
    case Source::Environment: return "environment (FC_GAME_DIR)";
    case Source::ConfigFile: return "fishingchamp.json";
    case Source::Default: return "default install path";
  }
  return "?";
}

std::optional<std::filesystem::path> env_path(const wchar_t* name) {
  wchar_t buf[32768];
  DWORD n = GetEnvironmentVariableW(name, buf, static_cast<DWORD>(std::size(buf)));
  if (n == 0 || n >= std::size(buf)) return std::nullopt;
  return std::filesystem::path(std::wstring(buf, n));
}

std::optional<std::filesystem::path> read_game_dir_from_json(const std::filesystem::path& json_file) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(json_file, ec)) return std::nullopt;
  std::ifstream in(json_file, std::ios::binary);
  if (!in) return std::nullopt;
  auto doc = nlohmann::json::parse(in, nullptr, /*allow_exceptions=*/false, /*ignore_comments=*/true);
  if (doc.is_discarded() || !doc.is_object()) return std::nullopt;
  auto it = doc.find("game_dir");
  if (it == doc.end() || !it->is_string()) return std::nullopt;
  const std::string& value = it->get_ref<const std::string&>();
  if (value.empty()) return std::nullopt;
  return std::filesystem::path(text::utf8_to_wide(value));
}

GameDir resolve_game_dir(const std::optional<std::filesystem::path>& cli_value,
                         const std::filesystem::path& exe_dir) {
  GameDir out;
  if (cli_value && !cli_value->empty()) {
    out.path = *cli_value;
    out.source = Source::CommandLine;
  } else if (auto env = env_path(L"FC_GAME_DIR")) {
    out.path = *env;
    out.source = Source::Environment;
  } else if (auto json = read_game_dir_from_json(exe_dir / L"fishingchamp.json")) {
    out.path = *json;
    out.source = Source::ConfigFile;
  } else {
    out.path = paths::kDefaultGameDir;
    out.source = Source::Default;
  }
  std::error_code ec;
  out.looks_valid = std::filesystem::is_regular_file(out.path / L"Models" / L"NGR.IGD", ec);
  return out;
}

std::filesystem::path resolve_profile_dir(const std::optional<std::filesystem::path>& cli_value) {
  if (cli_value && !cli_value->empty()) return std::filesystem::absolute(*cli_value);
  if (auto env = env_path(L"FC_PROFILE_DIR")) return std::filesystem::absolute(*env);
  return paths::default_profile_dir();
}

}  // namespace fc::config
