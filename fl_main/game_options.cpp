#include "fl_main/game_options.h"

#include <windows.h>

#include <fstream>
#include <sstream>
#include <system_error>

#include <nlohmann/json.hpp>

namespace fc {

namespace {
using nlohmann::json;

std::optional<int> int_field(const json& j, const char* key) {
  auto it = j.find(key);
  if (it == j.end() || !it->is_number_integer()) return std::nullopt;
  return it->get<int>();
}
}  // namespace

bool load_game_options(const std::filesystem::path& file, GameOptions& out, std::string& error) {
  out = GameOptions{};
  std::error_code ec;
  if (!std::filesystem::exists(file, ec)) return true;
  std::ifstream in(file, std::ios::binary);
  if (!in) {
    error = "cannot open " + file.string();
    return false;
  }
  std::stringstream ss;
  ss << in.rdbuf();
  json j = json::parse(ss.str(), nullptr, false);
  if (j.is_discarded() || !j.is_object()) {
    error = file.filename().string() + " is not a JSON object";
    return false;
  }
  // DirectSound volumes: -10000 (silence) .. 0 (full).
  if (auto v = int_field(j, "StreamVolum"); v && *v >= -10000 && *v <= 0) out.stream_volume = *v;
  if (auto v = int_field(j, "EffectVolum"); v && *v >= -10000 && *v <= 0) out.effect_volume = *v;
  if (auto v = int_field(j, "MapOption"); v && (*v == 0 || *v == 1)) out.map_option = *v;
  if (auto v = int_field(j, "bUsePoll"); v && (*v == 0 || *v == 1)) out.reel_scheme = *v;
  if (auto it = j.find("FishingPoll"); it != j.end() && it->is_array() && it->size() == 2 &&
                                       (*it)[0].is_number_integer() && (*it)[1].is_number_integer()) {
    out.fishing_poll = {(*it)[0].get<int>() & 0xFF, (*it)[1].get<int>() & 0xFF};
  }
  if (auto v = int_field(j, "bMotor"); v) out.motor = *v;
  return true;
}

bool save_game_options(const std::filesystem::path& file, const GameOptions& in, std::string& error) {
  json j = json::object();
  if (in.stream_volume) j["StreamVolum"] = *in.stream_volume;
  if (in.effect_volume) j["EffectVolum"] = *in.effect_volume;
  j["MapOption"] = in.map_option;
  j["bUsePoll"] = in.reel_scheme;
  j["FishingPoll"] = json::array({in.fishing_poll[0], in.fishing_poll[1]});
  j["bMotor"] = in.motor;
  const std::string text = j.dump(2) + "\n";
  std::error_code ec;
  if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
  const std::filesystem::path tmp = std::filesystem::path(file).concat(L".tmp");
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) {
      error = "cannot create " + tmp.string();
      return false;
    }
    out << text;
    if (!out.flush()) {
      error = "cannot write " + tmp.string();
      return false;
    }
  }
  if (!MoveFileExW(tmp.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    DeleteFileW(tmp.c_str());
    error = "cannot replace " + file.string();
    return false;
  }
  return true;
}

OptionsStore::OptionsStore(std::filesystem::path file) : file_(std::move(file)) {}

bool OptionsStore::load(std::string& error) { return load_game_options(file_, values_, error); }

bool OptionsStore::save(std::string& error) const {
  if (file_.empty()) return true;
  return save_game_options(file_, values_, error);
}

}  // namespace fc
