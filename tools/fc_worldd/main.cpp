// fc_worldd: our world service (world/, W2+) over TCP, for the ORIGINAL client (phase O1).
//
//   fc_worldd [--game-dir D] [--profile-dir D] [--rules F] [--no-level-gate] [--time HH:MM]
//             [--login-port N] [--frame-log F] [--hex N] [--compat LIST] [--seconds N]
//
// The patched original FishingChamp_local.exe connects its login socket to 127.0.0.1:4000 and
// its game socket to the ServerList host/port of the clicked Map Select slot (127.0.0.1,
// 4100 + slot). Every frame in both directions is written to the frame log, decoded with the W1
// codec; a frame our codec cannot decode exactly is flagged. See docs/oracle.md.
#include <windows.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/log.h"
#include "engine/core/text.h"
#include "fl_data/game_data.h"
#include "tools/fc_worldd/frame_log.h"
#include "tools/fc_worldd/tcp_bridge.h"
#include "world/profile.h"
#include "world/rules.h"
#include "world/world_service.h"

namespace {

volatile bool g_stop = false;

BOOL WINAPI on_ctrl(DWORD) {
  g_stop = true;
  return TRUE;
}

const char* kUsage =
    "fc_worldd - the rewrite's world service over TCP for the original client (phase O1)\n"
    "\n"
    "  --game-dir D       original install (default: same resolution as FishingChamp.exe)\n"
    "  --profile-dir D    save file + logs (default %LOCALAPPDATA%\\FishingChampRewrite\\worldd)\n"
    "  --rules F          world rules JSON (default: the embedded data/world_rules.json)\n"
    "  --no-level-gate    allow every map at level 1 (oracle captures on Forest etc., A-O1-03)\n"
    "  --time HH:MM       fixed server clock (GameTime/ServerList time) for reproducible captures\n"
    "  --login-port N     login port (default 4000, the patched client's port)\n"
    "  --frame-log F      frame log (default <profile-dir>\\frames.log)\n"
    "  --hex N            body bytes printed per frame (default 96, 0 = none)\n"
    "  --compat LIST      adapter workarounds for world bugs the original client trips on\n"
    "                     (comma list or 'all'; rules in tools/fc_worldd/compat.h, docs/oracle.md)\n"
    "  --seconds N        exit after N seconds (default: run until Ctrl+C)\n";

struct Args {
  std::optional<std::filesystem::path> game_dir, profile_dir, rules, frame_log;
  bool no_level_gate = false;
  std::optional<std::pair<int, int>> time;
  int login_port = 4000;
  std::size_t hex = 96;
  std::string compat;
  double seconds = 0;
};

bool parse(int argc, wchar_t** argv, Args& a, std::string& err) {
  for (int i = 1; i < argc; ++i) {
    const std::wstring k = argv[i];
    auto next = [&]() -> std::optional<std::wstring> {
      if (i + 1 >= argc) return std::nullopt;
      return std::wstring(argv[++i]);
    };
    auto need = [&](std::optional<std::wstring>& v) {
      v = next();
      if (!v) err = "missing value after " + fc::text::wide_to_utf8(k);
      return v.has_value();
    };
    std::optional<std::wstring> v;
    if (k == L"--help" || k == L"-h") {
      err = "help";
      return false;
    } else if (k == L"--no-level-gate") {
      a.no_level_gate = true;
    } else if (k == L"--game-dir") {
      if (!need(v)) return false;
      a.game_dir = *v;
    } else if (k == L"--profile-dir") {
      if (!need(v)) return false;
      a.profile_dir = *v;
    } else if (k == L"--rules") {
      if (!need(v)) return false;
      a.rules = *v;
    } else if (k == L"--frame-log") {
      if (!need(v)) return false;
      a.frame_log = *v;
    } else if (k == L"--time") {
      if (!need(v)) return false;
      int h = -1, m = -1;
      if (swscanf_s(v->c_str(), L"%d:%d", &h, &m) != 2 || h < 0 || h > 23 || m < 0 || m > 59) {
        err = "--time needs HH:MM";
        return false;
      }
      a.time = std::pair{h, m};
    } else if (k == L"--login-port") {
      if (!need(v)) return false;
      a.login_port = _wtoi(v->c_str());
    } else if (k == L"--hex") {
      if (!need(v)) return false;
      a.hex = static_cast<std::size_t>(_wtoi(v->c_str()));
    } else if (k == L"--compat") {
      if (!need(v)) return false;
      a.compat = fc::text::wide_to_utf8(*v);
    } else if (k == L"--seconds") {
      if (!need(v)) return false;
      a.seconds = _wtof(v->c_str());
    } else {
      err = "unknown option " + fc::text::wide_to_utf8(k);
      return false;
    }
  }
  return true;
}

std::filesystem::path exe_dir() {
  wchar_t buf[MAX_PATH] = {};
  GetModuleFileNameW(nullptr, buf, MAX_PATH);
  return std::filesystem::path(buf).parent_path();
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  using namespace fc;
  Args args;
  std::string err;
  if (!parse(argc, argv, args, err)) {
    std::fputs(kUsage, err == "help" ? stdout : stderr);
    if (err != "help") std::fprintf(stderr, "\nerror: %s\n", err.c_str());
    return err == "help" ? 0 : 1;
  }

  std::filesystem::path profile_dir = args.profile_dir ? *args.profile_dir : [] {
    auto base = config::resolve_profile_dir(std::nullopt);
    return base / "worldd";
  }();
  std::error_code ec;
  std::filesystem::create_directories(profile_dir, ec);
  log::open(profile_dir / "fc_worldd.log");
  log::set_echo(true);
  log::line("fc_worldd start");

  // Frame log (every frame both ways).
  const auto frame_log_path = args.frame_log ? *args.frame_log : profile_dir / "frames.log";
  std::ofstream frames(frame_log_path, std::ios::binary | std::ios::trunc);
  if (!frames) {
    log::line("cannot open the frame log " + text::wide_to_utf8(frame_log_path.wstring()));
    log::close();
    return 1;
  }
  log::line("frame log: " + text::wide_to_utf8(frame_log_path.wstring()));

  // Original tables (map names from TXTDATA ;MapName, CHARACTER.FOB avatars).
  const config::GameDir game = config::resolve_game_dir(args.game_dir, exe_dir());
  assets::Vfs vfs;
  auto data = std::make_unique<data::GameData>();
  bool data_ok = false;
  {
    std::string e;
    if (game.looks_valid && vfs.mount(game.path, e)) {
      data::LoadLog lg;
      data_ok = data::load_game_data(vfs, *data, lg);
      for (const std::string& l : lg.errors) log::line(l);
    }
    log::line(std::format("game data: {} ({})", data_ok ? "loaded" : "NOT loaded", text::wide_to_utf8(game.path.wstring())));
  }

  world::WorldConfig wc;
  if (args.rules) {
    std::string e;
    if (!world::load_rules_file(*args.rules, wc.rules, e)) {
      log::line("rules: " + e);
      log::close();
      return 1;
    }
  }
  if (args.no_level_gate) wc.rules.enforce_map_min_level = false;  // ASSUMPTION A-O1-03
  if (args.time) {
    wc.rules.fixed_time = true;
    wc.rules.fixed_hour = args.time->first;
    wc.rules.fixed_minute = args.time->second;
  }
  wc.save_file = profile_dir / "profile.json";
  wc.data = data_ok ? data.get() : nullptr;
  if (data_ok) wc.cook_maps = world::flm_cook_map_source(vfs);  // L3: bait spot / cooking areas
  if (data_ok) {  // W4 chairs and L6 NPC fishers from the real maps
    wc.seats = world::flm_seat_source(vfs);
    wc.bot_maps = world::flm_bot_map_source(vfs);
  }
  world::WorldService world(std::move(wc));
  if (std::string e; !world.load(e)) log::line("profile: " + e);
  log::line("save file: " + text::wide_to_utf8((profile_dir / "profile.json").wstring()));

  const auto t0 = std::chrono::steady_clock::now();
  auto ms_now = [&] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count(); };
  std::uint64_t seq = 0, flagged = 0;
  worldd::CompatFilter compat;
  if (std::string e; !compat.enable(args.compat, e)) {
    log::line("--compat: " + e);
    log::close();
    return 1;
  }
  for (const auto& r : worldd::CompatFilter::rule_names())
    log::line(std::format("compat rule {}: {}", r, compat.enabled(r) ? "ON" : "off"));
  worldd::BridgeConfig bc;
  bc.compat = &compat;
  bc.login_port = static_cast<std::uint16_t>(args.login_port);
  bc.on_frame = [&](worldd::Dir dir, const std::string& link, std::span<const std::uint8_t> f) {
    const worldd::FrameInfo fi = worldd::inspect_frame(f);
    const std::string line = worldd::format_frame_line(ms_now(), dir, link, ++seq, fi, f, args.hex);
    frames << line << "\r\n";
    frames.flush();
    if (!fi.clean()) {
      ++flagged;
      log::line("FRAME PROBLEM: " + line);
    } else {
      log::line(std::format("{} {} 0x{:04X} {} ({} bytes)", dir == worldd::Dir::kClientToServer ? "C->S" : "S->C",
                            link, fi.opcode, fi.name, fi.body_len));
    }
  };
  bc.on_event = [&](const std::string& t) {
    log::line("[tcp] " + t);
    frames << std::format("{:10.1f} ---- {}", ms_now(), t) << "\r\n";
    frames.flush();
  };
  worldd::TcpBridge bridge(world, bc);
  if (std::string e; !bridge.start(e)) {
    log::line("start failed: " + e);
    log::close();
    return 1;
  }
  SetConsoleCtrlHandler(on_ctrl, TRUE);
  while (!g_stop) {
    if (!bridge.step(20)) break;
    if (args.seconds > 0 && ms_now() >= args.seconds * 1000.0) break;
  }
  const auto& st = bridge.stats();
  log::line(std::format("fc_worldd stop: {} frame(s) in, {} out, {} flagged; login accepts {}, game accepts {}",
                        st.frames_in, st.frames_out, flagged, st.login_accepts, st.game_accepts));
  bridge.stop();
  log::close();
  return 0;
}
