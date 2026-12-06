#include "fl_main/options.h"

#include <charconv>
#include <format>

#include "engine/core/text.h"

namespace fc {
namespace {

template <class T>
bool parse_number(std::string_view s, T& out) {
  auto [p, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
  return ec == std::errc{} && p == s.data() + s.size();
}

}  // namespace

bool parse_color(std::string_view text, std::uint32_t& argb) {
  std::uint32_t value = 0;
  if (text.starts_with("0x") || text.starts_with("0X")) {
    std::string_view hex = text.substr(2);
    if (hex.size() != 8) return false;
    auto [p, ec] = std::from_chars(hex.data(), hex.data() + hex.size(), value, 16);
    if (ec != std::errc{} || p != hex.data() + hex.size()) return false;
    argb = value;
    return true;
  }
  if (text.starts_with('#')) text.remove_prefix(1);
  if (text.size() != 6) return false;
  auto [p, ec] = std::from_chars(text.data(), text.data() + text.size(), value, 16);
  if (ec != std::errc{} || p != text.data() + text.size()) return false;
  argb = 0xFF000000u | value;
  return true;
}

bool parse_options(const std::vector<std::wstring>& args, Options& out, std::string& error) {
  for (size_t i = 0; i < args.size(); ++i) {
    const std::string arg = text::wide_to_utf8(args[i]);
    auto value = [&](std::string& v) -> bool {
      if (i + 1 >= args.size()) {
        error = std::format("{} needs a value", arg);
        return false;
      }
      v = text::wide_to_utf8(args[++i]);
      return true;
    };
    auto path_value = [&](std::optional<std::filesystem::path>& p) -> bool {
      if (i + 1 >= args.size()) {
        error = std::format("{} needs a path", arg);
        return false;
      }
      p = std::filesystem::path(args[++i]);
      return true;
    };
    std::string v;

    if (arg == "--warp") {
      out.warp = true;
    } else if (arg == "--hidden") {
      out.hidden = true;
    } else if (arg == "--d3d-debug") {
      out.d3d_debug = true;
    } else if (arg == "--debug-ui") {
      out.debug_ui = true;
    } else if (arg == "--no-ui") {
      out.no_ui = true;
    } else if (arg == "--no-audio") {
      out.no_audio = true;
    } else if (arg == "--bots" || arg == "--no-bots") {
      out.bots = arg == "--bots";  // L6: the last one wins
    } else if (arg == "--multi-instance") {
      out.multi_instance = true;
    } else if (arg == "--help" || arg == "-h" || arg == "/?") {
      out.help = true;
    } else if (arg == "--frames") {
      std::uint64_t n = 0;
      if (!value(v)) return false;
      if (!parse_number(v, n)) {
        error = "--frames needs a whole number, got '" + v + "'";
        return false;
      }
      out.frames = n;
    } else if (arg == "--shot-dir") {
      if (!path_value(out.shot_dir)) return false;
    } else if (arg == "--scenario") {
      if (!path_value(out.scenario)) return false;
    } else if (arg == "--game-dir") {
      if (!path_value(out.game_dir)) return false;
    } else if (arg == "--rules") {
      if (!path_value(out.rules)) return false;
    } else if (arg == "--profile-dir") {
      if (!path_value(out.profile_dir)) return false;
    } else if (arg == "--fixed-dt") {
      if (!value(v)) return false;
      if (!parse_number(v, out.fixed_dt) || out.fixed_dt < 0.0) {
        error = "--fixed-dt needs seconds >= 0, got '" + v + "'";
        return false;
      }
    } else if (arg == "--seed") {
      if (!value(v)) return false;
      if (!parse_number(v, out.seed)) {
        error = "--seed needs a 32-bit unsigned number, got '" + v + "'";
        return false;
      }
    } else if (arg == "--clear-color") {
      if (!value(v)) return false;
      if (!parse_color(v, out.clear_argb)) {
        error = "--clear-color needs #RRGGBB or 0xAARRGGBB, got '" + v + "'";
        return false;
      }
    } else if (arg == "--vsync") {
      unsigned n = 0;
      if (!value(v)) return false;
      if (!parse_number(v, n) || n > 4) {
        error = "--vsync needs 0..4, got '" + v + "'";
        return false;
      }
      out.vsync = n;
    } else if (arg == "--reel") {
      if (!value(v)) return false;
      if (v == "keyboard") out.reel_scheme = 0;
      else if (v == "mouse") out.reel_scheme = 1;
      else {
        error = "--reel needs keyboard or mouse, got '" + v + "'";
        return false;
      }
    } else if (arg == "--autoplay-fishing") {
      out.autoplay_fishing = true;
    } else if (arg == "--autoplay-minutes" || arg == "--perf-log") {
      double d = 0.0;
      if (!value(v)) return false;
      if (!parse_number(v, d) || d < 0.0) {
        error = arg + " needs a number >= 0, got '" + v + "'";
        return false;
      }
      (arg == "--perf-log" ? out.perf_log_s : out.autoplay_minutes) = d;
    } else {
      error = "unknown option '" + arg + "' (see --help)";
      return false;
    }
  }
  return true;
}

const char* usage_text() {
  return "Usage: FishingChamp.exe [options]\n"
         "  --warp                 render with WARP (software, deterministic)\n"
         "  --hidden               do not show the window\n"
         "  --frames N             quit after N frames\n"
         "  --scenario FILE.fcs    run an automation script (see scenario_runner.h)\n"
         "  --shot-dir DIR         where 'shot' writes PNGs (default <profile>/shots)\n"
         "  --game-dir DIR         original install (else FC_GAME_DIR, fishingchamp.json, default path)\n"
         "  --profile-dir DIR      log/save folder (else FC_PROFILE_DIR, %LOCALAPPDATA%\\FishingChampRewrite)\n"
         "  --rules FILE.json      world rules replacing the built-in data/world_rules.json\n"
         "  --fixed-dt SECONDS     fixed frame step for reproducible runs\n"
         "  --seed N               MSVC rand() seed (default 1)\n"
         "  --clear-color #RRGGBB  frame clear colour (default: original 0xFF000000)\n"
         "  --vsync 0|1            present interval (default 1 on hardware, 0 on WARP)\n"
         "  --d3d-debug            enable the D3D11 debug layer\n"
         "  --debug-ui             show the developer overlay (Dear ImGui)\n"
         "  --no-ui                run without FL2DUI (UI messages only logged; G1 skeleton tests)\n"
         "  --no-audio             null sound device (plays are still logged)\n"
         "  --bots | --no-bots     NPC fishers on / off (default: data/world_rules.json bots.enabled)\n"
         "  --multi-instance       skip the 'already running' check\n"
         "  --reel keyboard|mouse  fight reel input for this run: keys / mouse buttons or mouse circles\n"
         "                         (default: the in-game OPTION page choice, options.json bUsePoll)\n"
         "  --autoplay-fishing     debug soak bot: plays the fishing loop (sit, cast, strike, reel,\n"
         "                         sell, buy bait) until --autoplay-minutes M (default 30) passed\n"
         "  --perf-log S           log memory and frame time every S seconds ([perf] lines)\n"
         "Exit codes: 0 ok, 1 startup error, 2 scenario failure.\n";
}

}  // namespace fc
