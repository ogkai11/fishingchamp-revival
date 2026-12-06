// Command-line options of FishingChamp.exe.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace fc {

// Process exit codes.
enum ExitCode : int {
  kExitOk = 0,
  kExitStartupError = 1,    // bad arguments, window/device creation failed
  kExitScenarioFailed = 2,  // scenario parse error, failed expect/timeout, screenshot not written
};

struct Options {
  bool warp = false;             // --warp           WARP software rasterizer
  bool hidden = false;           // --hidden         never show the window
  bool d3d_debug = false;        // --d3d-debug      D3D11 debug layer
  bool debug_ui = false;         // --debug-ui       Dear ImGui developer overlay
  bool no_ui = false;            // --no-ui          no FL2DUI (UI messages only logged)
  bool no_audio = false;         // --no-audio       null sound device (S1; plays still logged)
  std::optional<bool> bots;      // --bots / --no-bots  NPC fishers on or off (L6; default: the rules)
  bool multi_instance = false;   // --multi-instance skip the "already running" check
  bool help = false;             // --help
  std::optional<std::uint64_t> frames;             // --frames N    quit after N frames
  std::optional<std::filesystem::path> shot_dir;   // --shot-dir P  where `shot` writes PNGs
  std::optional<std::filesystem::path> scenario;   // --scenario F  .fcs script
  std::optional<std::filesystem::path> game_dir;   // --game-dir P  original install
  std::optional<std::filesystem::path> profile_dir;  // --profile-dir P  log/saves folder
  std::optional<std::filesystem::path> rules;        // --rules F  world rules JSON (W2)
  double fixed_dt = 0.0;                           // --fixed-dt S  fixed frame step (0 = real clock)
  std::uint32_t seed = 1;                          // --seed N      MSVC rand seed
  std::uint32_t clear_argb = 0xFF000000u;          // --clear-color #RRGGBB | 0xAARRGGBB
  std::optional<unsigned> vsync;                   // --vsync 0|1 (default: 1 on hardware, 0 on WARP)
  std::optional<int> reel_scheme;  // --reel keyboard|mouse 0 / 1 (Q1, A-Q1-01); overrides options.json bUsePoll (L9) for this run
  bool autoplay_fishing = false;    // --autoplay-fishing  the soak bot (Q1): built-in fishing loop script
  double autoplay_minutes = 30.0;   // --autoplay-minutes M  how long the bot runs
  double perf_log_s = 0.0;          // --perf-log S  memory + frame-time line every S seconds (0 = off)

  // True when the run is automated (scenario or frame limit): no single-instance check.
  bool automated() const { return scenario.has_value() || frames.has_value() || autoplay_fishing; }
};

// Parses argv (UTF-16, as given to wmain). Returns false with a message on error.
bool parse_options(const std::vector<std::wstring>& args, Options& out, std::string& error);

// Parses "#RRGGBB", "RRGGBB" or "0xAARRGGBB" into a D3DCOLOR (alpha 0xFF unless given).
bool parse_color(std::string_view text, std::uint32_t& argb);

const char* usage_text();

}  // namespace fc
