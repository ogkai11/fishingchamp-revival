// FishingChamp.exe entry point.
//
// WinMain. Startup order of the original (R02 §2.1):
//   1  FindWindow("FishingChamp") -> quit silently if already running   [P0]
//   2  crash/leak reporter                                               [dropped]
//   3  open Log.txt, "Application Start!"                                [P0]
//   4  RegisterWindowMessage (ImP2 anti-cheat)                           [dropped]
//   5  new FLApp, initial state 1, "Game Application Create!"            [G1]
//   6  FLGameInfo (options, IGD files)                                   [A1/G1]
//   7  FLItemManager + FOBs ("... DATA READ OK!!")                       [A2]
//   8  cash-shop FOBs                                                    [A2]
//   9  player data, word filter                                          [later]
//  10  window 1024x768 "FishingChamp"                                    [P0]
//  11  system spec dump                                                  [later]
//  12  packet prototypes + handlers                                      [W1, W2 session handlers]
//      + the offline world service and its save file                    [W2]
//  13  FLApp::Create: D3D device, input, sound, UI, text, fonts          [P0: D3D, G1: input, R1: FFP,
//                                                                        U1: FL2DUI]
//  15 main loop FLApp::Run [G1: states + input]
#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <windows.h>

#include <psapi.h>

#include <chrono>
#include <cstdio>
#include <format>
#include <string>
#include <vector>

#include "engine/core/config.h"
#include "engine/core/log.h"
#include "engine/core/msvc_rand.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "engine/core/timer.h"
#include "engine/assets/vfs.h"
#include "engine/audio/device.h"
#include "engine/platform/input.h"
#include "engine/platform/window.h"
#include "engine/render/debug_overlay.h"
#include "engine/render/device.h"
#include "engine/render/ffp_device.h"
#include "fl_data/game_data.h"
#include "fl_main/client_session.h"
#include "fl_main/fl_app.h"
#include "fl_main/game_options.h"
#include "fl_2dui/panels/options_panel.h"
#include "fl_2dui/ui_root.h"
#include "fl_main/hud_context.h"
#include "fl_main/lui_glue.h"
#include "fl_main/tmt_glue.h"
#include "fl_main/front_screens.h"
#include "fl_main/options.h"
#include "fl_main/scenario_runner.h"
#include "fl_main/sound_mgr.h"
#include "world/profile.h"
#include "world/rules.h"
#include "fl_main/ui_hooks.h"
#include "fl_main/item_ui_glue.h"
#include "fl_main/main_game.h"
#include "fl_main/fx_front_probe.h"
#include "fl_main/procs/aquarium_proc_host.h"

namespace {

#include "autoplay_fishing.inc"  // kAutoplayFishingScript (data/autoplay_fishing.fcs, Q1)

// Q1: memory and frame-time lines for soak runs: every `interval` seconds of real time,
// "[perf] t=.. frames=.. fps=.. frame_ms avg=.. max=.. private_mb=.. working_mb=..".
class PerfLog {
 public:
  explicit PerfLog(double interval_s) : interval_(interval_s) {}
  void frame() {
    const auto now = std::chrono::steady_clock::now();
    if (frames_ == 0 && total_frames_ == 0) {
      start_ = last_ = window_start_ = now;
    } else {
      const double ms = std::chrono::duration<double, std::milli>(now - last_).count();
      sum_ms_ += ms;
      max_ms_ = std::max(max_ms_, ms);
      ++frames_;
    }
    last_ = now;
    ++total_frames_;
    if (interval_ > 0.0 && std::chrono::duration<double>(now - window_start_).count() >= interval_) report();
  }
  double elapsed_s() const {
    return total_frames_ == 0 ? 0.0 : std::chrono::duration<double>(last_ - start_).count();
  }
  void report() {
    if (interval_ <= 0.0) return;
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof pmc;
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof pmc);
    const double window = std::chrono::duration<double>(last_ - window_start_).count();
    fc::log::linef("[perf] t={:.0f}s frames={} fps={:.1f} frame_ms avg={:.2f} max={:.2f} private_mb={:.1f} working_mb={:.1f}",
                   elapsed_s(), total_frames_, window > 0.0 ? frames_ / window : 0.0,
                   frames_ ? sum_ms_ / frames_ : 0.0, max_ms_, pmc.PrivateUsage / 1048576.0,
                   pmc.WorkingSetSize / 1048576.0);
    window_start_ = last_;
    frames_ = 0;
    sum_ms_ = 0.0;
    max_ms_ = 0.0;
  }

 private:
  double interval_;
  std::chrono::steady_clock::time_point start_{}, last_{}, window_start_{};
  std::uint64_t frames_ = 0, total_frames_ = 0;
  double sum_ms_ = 0.0, max_ms_ = 0.0;
};

// L9: `expect world /options/...`: options.json's values and the live, in front of
// the other world probes.
class OptionsProbe final : public fc::scenario::WorldProbe {
 public:
  OptionsProbe(const fc::OptionsStore& store, const int& reel_scheme) : store_(store), reel_(reel_scheme) {}
  fc::scenario::WorldProbe* fallback = nullptr;
  fc::ui::UiRoot* ui = nullptr;
  const fc::SoundMgr* sound = nullptr;
  std::optional<nlohmann::json> query(std::string_view ptr) override {
    if (ptr.substr(0, 8) == "/options") {
      const fc::GameOptions& v = store_.values();
      nlohmann::json j = {{"MapOption", v.map_option},
                          {"bUsePoll", v.reel_scheme},
                          {"FishingPoll", {v.fishing_poll[0], v.fishing_poll[1]}},
                          {"bMotor", v.motor},
                          {"reel_scheme", reel_},
                          {"file_exists", std::filesystem::exists(store_.file())}};
      if (v.stream_volume) j["StreamVolum"] = *v.stream_volume;
      if (v.effect_volume) j["EffectVolum"] = *v.effect_volume;
      if (sound) j["live"] = {{"stream_volume", sound->stream_volume()}, {"effect_volume", sound->effect_volume()}};
      nlohmann::json page = {{"visible", false}};
      if (fc::ui::OptionsPanel* o = ui ? fc::ui::options_panel(*ui) : nullptr) {
        auto checked = [](const fc::ui::CheckButton* c) { return c && c->checked(); };
        page = {{"visible", o->visible()},
                {"tab", o->tab()},
                {"pending", o->pending_scheme()},
                {"keys_checked", checked(o->scheme_check(0))},
                {"mouse_checked", checked(o->scheme_check(1))},
                {"bgm_on", checked(o->mute_check(0))},
                {"effect_on", checked(o->mute_check(1))},
                {"high_checked", checked(o->texture_radio(0))},
                {"low_checked", checked(o->texture_radio(1))},
                {"slider0", o->slider(0) ? o->slider(0)->pos() : -1},
                {"slider1", o->slider(1) ? o->slider(1)->pos() : -1}};
      }
      j["page"] = page;
      try {
        const nlohmann::json r = j.at(nlohmann::json::json_pointer(std::string(ptr.substr(8))));
        return r;
      } catch (const std::exception&) {
        return std::nullopt;
      }
    }
    return fallback ? fallback->query(ptr) : std::nullopt;
  }

 private:
  const fc::OptionsStore& store_;
  const int& reel_;
};

// Q1: a GUI-subsystem exe has no console. Startup errors of an interactive run go to a message
// box as well as Log.txt; automated runs (scenarios, --frames, the soak bot) only log them.
void report_startup_error(const fc::Options& opt, const std::string& text) {
  fc::log::line(text);
  if (!opt.automated()) {
    MessageBoxW(nullptr, fc::text::utf8_to_wide(text).c_str(), L"FishingChamp", MB_OK | MB_ICONERROR);
  }
}

// --help and argument errors: write to the console the exe was started from (if any), since a
// GUI program has no stdout of its own unless the parent redirected it (bash, ctest).
void attach_parent_console() {
  const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
  if (out != nullptr && out != INVALID_HANDLE_VALUE && GetFileType(out) != FILE_TYPE_UNKNOWN) return;
  if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;
  FILE* f = nullptr;
  freopen_s(&f, "CONOUT$", "w", stdout);
  freopen_s(&f, "CONOUT$", "w", stderr);
}

int run(const fc::Options& opt) {
  using namespace fc;

  // 1. Single instance (interactive runs only: automated runs may overlap, e.g. parallel tests).
  if (!opt.automated() && !opt.multi_instance && platform::another_instance_running()) {
    return kExitOk;  // the original quits silently
  }

  // 3. Log.txt
  const std::filesystem::path profile_dir = config::resolve_profile_dir(opt.profile_dir);
  const std::filesystem::path log_file = profile_dir / L"Log.txt";
  if (!log::open(log_file)) {
    std::fprintf(stderr, "warning: cannot open log file %s\n", text::wide_to_utf8(log_file.wstring()).c_str());
  }
  log::line("Application Start!");

  int exit_code = kExitOk;
  {
    MsvcRand rng(opt.seed);
    (void)rng;  // gameplay systems take their seed from here once they exist (G1+)

    const config::GameDir game = config::resolve_game_dir(opt.game_dir, paths::exe_dir());
    log::linef("Game folder: {} ({}){}", text::wide_to_utf8(game.path.wstring()),
               config::to_string(game.source), game.looks_valid ? "" : " - Models\\NGR.IGD NOT FOUND");
    if (!game.looks_valid && !opt.automated()) {
      // Q1: without the original files the game cannot show anything; say how to point at them.
      report_startup_error(opt, std::format(
          "The original Fishing Champ files were not found in\n{}\n\nInstall the game, or tell the "
          "rewrite where it is: start it with --game-dir \"<folder>\", set the environment variable "
          "FC_GAME_DIR, or put fishingchamp.json next to FishingChamp.exe containing\n"
          "{{ \"game_dir\": \"C:/path/to/FishingChamp\" }}",
          text::wide_to_utf8(game.path.wstring())));
      log::close();
      return kExitStartupError;
    }

    // L9: the options (FLGameInfo / FLFishingPoll / FLSoundMgr: registry
    // Software\BETO\FishingOn + SoundLog.ini) from <profile-dir>\options.json (A-L9-01).
    OptionsStore game_options(profile_dir / L"options.json");
    {
      std::string e;
      if (!game_options.load(e)) log::line("Options: " + e + " (defaults used)");
      const GameOptions& v = game_options.values();
      log::linef("Options: {} (bUsePoll {}, MapOption {}{})", text::wide_to_utf8(game_options.file().filename().wstring()),
                 v.reel_scheme, v.map_option, std::filesystem::exists(game_options.file()) ? "" : ", new");
    }
    auto save_options = [&game_options] {
      std::string e;
      if (!game_options.save(e)) log::line("Options: save failed: " + e);
    };
    // the fight's reel input: options.json bUsePoll, `--reel` for this run, the
    // soak bot always reels with circles.
    int reel_scheme = opt.autoplay_fishing ? 1 : opt.reel_scheme.value_or(game_options.values().reel_scheme);
    if (opt.reel_scheme) log::linef("Options: --reel {} overrides bUsePoll for this run", *opt.reel_scheme == 1 ? "mouse" : "keyboard");

    scenario::Runner runner;
    if (opt.scenario) {
      scenario::Script script;
      std::string err;
      if (!scenario::load(*opt.scenario, script, err)) {
        log::line("Scenario error: " + err);
        log::close();
        return kExitScenarioFailed;
      }
      log::linef("Scenario: {} ({} commands)", text::wide_to_utf8(opt.scenario->filename().wstring()),
                 script.commands.size());
      runner = scenario::Runner(std::move(script));
    } else if (opt.autoplay_fishing) {
      // Q1: the soak bot = the built-in data/autoplay_fishing.fcs (a looping real-input script).
      scenario::Script script;
      std::string err;
      if (!scenario::parse(kAutoplayFishingScript, script, err)) {
        log::line("Autoplay script error: " + err);
        log::close();
        return kExitScenarioFailed;
      }
      log::linef("[autoplay] fishing bot: {} commands, {:.1f} minutes", script.commands.size(),
                 opt.autoplay_minutes);
      runner = scenario::Runner(std::move(script));
    }
    const std::filesystem::path shot_dir =
        opt.shot_dir ? std::filesystem::absolute(*opt.shot_dir) : profile_dir / L"shots";

    // 5. new FLApp, SetState(1). The state switch happens on the
    //    first tick of the main loop.
    platform::Input input;
    FLApp app(input);
    log::line("Game Application Create!");
    app.set_state(FLApp::kGameStart);
    std::uint64_t frames_done = 0;

    // 6./7. FLGameInfo opens the IGD archives, FLItemManager and the text
    //    tables load. The world service and the handlers read them (W2).
    assets::Vfs vfs;
    data::GameData game_data;
    bool vfs_ok = false;
    {
      std::string e;
      vfs_ok = game.looks_valid && vfs.mount(game.path, e);
      if (vfs_ok) {
        data::LoadLog lg;
        if (!data::load_game_data(vfs, game_data, lg)) log::line("Game data: some tables failed to load");
        for (const std::string& l : lg.lines) log::line(l);
        for (const std::string& l : lg.errors) log::line(l);
      } else {
        log::line("Game data: not loaded (" + (e.empty() ? std::string("no game folder") : e) + ")");
      }
    }

    // 12. Packets, the ported session handlers and the offline world (W2).
    world::WorldConfig world_config;
    if (opt.rules) {
      std::string e;
      if (!world::load_rules_file(*opt.rules, world_config.rules, e)) {
        report_startup_error(opt, "World rules: " + e);
        log::close();
        return kExitStartupError;
      }
      log::linef("World rules: {}", text::wide_to_utf8(opt.rules->filename().wstring()));
    }
    world_config.save_file = world::default_save_file(opt.profile_dir);
    world_config.seed = opt.seed;  // W4: the fishing generator
    if (opt.bots) world_config.rules.bots.enabled = *opt.bots;  // L6
    ClientSession session(app, std::move(world_config), vfs_ok ? &vfs : nullptr, vfs_ok ? &game_data : nullptr);
    session.set_frame_log(profile_dir / L"frames.log");  // G4a: the message sequence of the run
    session.start();
    log::linef("World: save file {}", text::wide_to_utf8(world::default_save_file(opt.profile_dir).filename().wstring()));
    app.set_world(&session);
    app.set_connections(&session);
    app.set_proc_factory([&session](int state) { return session.make_proc(state); });
    // HUD: the in-game UI's data/actions, MainGame's UI hooks, ChatNotify, `expect world /hud/..`.
    HudContext hud(session, input, vfs_ok ? &game_data : nullptr, opt.seed);
    session.set_main_game_hud(&hud);
    session.on_refresh_player_panel = [&hud] { hud.refresh_player_panel(); };
    session.on_refresh_album = [&hud] { hud.refresh_album(); };  // L11
    {
      scenario::Probes probes;
      probes.world = &hud;
      probes.messages = &session;
      probes.front = &session;
      runner.set_probes(probes);
    }

    // 10. Window
    platform::Window window;
    platform::WindowDesc wdesc;
    wdesc.hidden = opt.hidden;
    std::string err;
    if (!window.create(wdesc, err)) {
      report_startup_error(opt, "Window creation failed: " + err);
      log::close();
      return kExitStartupError;
    }
    {  // L9: the window / taskbar icon from the game folder (read only, never copied)
      const std::filesystem::path ico = game.path / L"FishingChamp.ico";
      std::string ierr;
      if (window.set_icon_file(ico.wstring(), ierr)) log::line("Window icon: FishingChamp.ico");
      else log::line("Window icon: " + text::wide_to_utf8(ico.wstring()) + " not loaded (" + ierr + ")");
    }

    // 13. FLApp::Create: D3D device, then DirectInput.
    render::Device device;
    render::DeviceDesc ddesc;
    ddesc.warp = opt.warp;
    ddesc.debug_layer = opt.d3d_debug;
    if (!device.create(window.hwnd(), window.width(), window.height(), ddesc, err)) {
      report_startup_error(opt, "Render device creation failed: " + err);
      log::close();
      return kExitStartupError;
    }
    log::linef("Render device: {} ({}), back buffer {}x{}", device.adapter(),
               device.warp() ? "WARP" : "hardware", window.width(), window.height());

    // R1: the IDirect3DDevice9 emulation the game code draws through.
    render::FfpDevice ffp;
    if (!ffp.create(device.d3d(), device.context(), err)) {
      report_startup_error(opt, "Fixed-function device creation failed: " + err);
      log::close();
      return kExitStartupError;
    }
    ffp.set_default_target(device.back_buffer_rtv(), device.depth_dsv(), device.width(), device.height());

    // S1: sound: LeCSoundMgrDS9::Init(hwnd, 2, 2, 22050, 16), then FLSoundMgr
    // loads GameEffect01-05. --no-audio (or a device failure) uses the null device: same plays,
    // same log lines, no output.
    audio::Device audio_device;
    {
      audio::Device::Desc adesc;
      adesc.null_device = opt.no_audio;
      std::string aerr;
      if (!audio_device.open(adesc, aerr)) {
        log::line("Sound device failed: " + aerr + " (null device instead)");
        adesc.null_device = true;
        audio_device.open(adesc, aerr);
      }
      log::line("Sound device: " + audio_device.description());
    }
    SoundMgr::Config sound_cfg;
    sound_cfg.vfs = vfs_ok ? &vfs : nullptr;
    sound_cfg.sound_log = vfs_ok ? &game_data.sound_log : nullptr;
    sound_cfg.device = &audio_device;
    sound_cfg.profile_dir = profile_dir;
    sound_cfg.load_volumes = [&game_options](int& stream_cb, int& effect_cb) {  // L9: options.json
      const GameOptions& v = game_options.values();
      if (!v.stream_volume || !v.effect_volume) return false;
      stream_cb = *v.stream_volume;
      effect_cb = *v.effect_volume;
      return true;
    };
    sound_cfg.save_volumes = [&game_options, &save_options](int stream_cb, int effect_cb) {
      game_options.values().stream_volume = stream_cb;
      game_options.values().effect_volume = effect_cb;
      save_options();
    };
    sound_cfg.map_index = [&session] {
      const auto j = session.query("/client/map_index");
      return j && j->is_number_integer() ? j->get<int>() : 0;
    };
    sound_cfg.rng = &rng;
    sound_cfg.log = [](const std::string& l) { log::line(l); };
    SoundMgr sound_mgr(std::move(sound_cfg));
    sound_mgr.init();
    app.set_sound(&sound_mgr);
    SoundScenarioProbe sound_probe(sound_mgr);
    {
      scenario::Probes probes;
      probes.world = &session;
      probes.messages = &session;
      probes.front = &session;
      probes.sound = &sound_probe;
      runner.set_probes(probes);
    }

    // U1: FL2DUI (FLApp::Create): the UI over the original MPD screens. It
    // reads the game folder through the VFS (read-only); without game data the app runs on
    // with no UI (UI messages are then only logged by FLApp). Texts come from FL_DATA (A2).
    ui::UiRoot ui;
    ui.log = [](const std::string& l) { log::line(l); };
    ui.request_state = [&app](int s) { app.set_state(s); };
    ui.logout = [&session] { session.disconnect_all(); };
    {
      FLApp::ExitPromptGlobals& g = app.exit_prompt_globals();
      ui.bind_exit_prompt({&g.box_mode_db56c0, g.pos_db5668, g.pos_db54e0, g.pos_db54c8, &g.suppress_next_f4});
    }
    UiBusAdapter ui_bus(ui);
    UiScenarioProbe ui_probe(ui);
    // G5UI: item / shop panel classes (before common.mpd loads in create), the item state and
    // Send* glue, and the `front item ...` scenario commands.
    ui::items::register_item_panels();
    ItemUiGlue item_glue(session.globals(), session.net(), &session, vfs_ok ? &vfs : nullptr,
                         vfs_ok ? &game_data : nullptr);
    ItemFrontProbe item_front(&session, session.globals(), &ui);
    {
      ui::UiRoot::Config ucfg;
      ucfg.vfs = &vfs;
      ucfg.device = &ffp;
      ucfg.data = &game_data;
      ucfg.screen_w = window.width();
      ucfg.screen_h = window.height();
      std::string uerr;
      if (opt.no_ui) {
        log::line("UI: off (--no-ui)");
      } else if (!vfs_ok) {
        log::line("UI: off (no game data)");
      } else if (ui.create(ucfg, uerr)) {
        app.set_ui_bus(&ui_bus);
        hud.set_ui(&ui);
        item_glue.attach(ui);
        scenario::Probes probes;
        probes.world = &hud;
        probes.messages = &session;
        probes.front = &item_front;
        probes.ui = &ui_probe;
        probes.sound = &sound_probe;
        runner.set_probes(probes);
      } else {
        log::line("UI creation failed: " + uerr);
      }
    }

    // G2: the front screens (intro pictures, Map Select, character select/create) on top of the
    // session; without a UI the W2 headless procs stay (FrontScreens::make_proc falls back).
    FrontScreens front(app, session, &ui, &ffp, vfs_ok ? &vfs : nullptr, vfs_ok ? &game_data : nullptr);
    ui.set_game(&front);
    app.set_proc_factory([&front](int state) { return front.make_proc(state); });

    // G3: the zone (state 7: map, avatar, camera, picking, chairs) for the visual runs, the
    // handlers' avatar side, and the probes `expect fsm`, `chair <n>`, `expect world /avatar/..`.
    MainGameEnv mg_env;
    mg_env.app = &app;
    mg_env.session = &session;
    mg_env.ui = &ui;
    mg_env.device = &ffp;
    mg_env.vfs = vfs_ok ? &vfs : nullptr;
    mg_env.data = vfs_ok ? &game_data : nullptr;
    mg_env.input = &input;
    mg_env.hud = &hud;
    mg_env.seed = opt.seed;
    mg_env.reel_scheme = reel_scheme;  // (L9: options.json, --reel, the bot: circles)
    MainGameHost main_game(mg_env, [&front] { return front.models(); }, runner.probes().world);
    // LUI: the quest / cooking / cash windows bound to the session (fl_main/lui_glue.*).
    LuiGlue lui_glue(session, opt.seed);
    TmtGlue tmt_glue(session);  // L4c: the tournament windows (fl_2dui/panels/tmt_panels.*)
    {  // the HUD's questions about the local avatar (phase HUD: HudAvatarHooks)
      HudAvatarHooks h;
      h.pose = [&main_game] {
        ui::HudPose p;
        if (MainGameProc* m = main_game.proc()) p.valid = m->pose(p.x, p.z, p.yaw);
        return p;
      };
      h.busy = [&main_game] { return main_game.local_avatar_busy(); };
      h.flag_100 = [&main_game] { return main_game.local_avatar_flag_100(); };
      h.seated = [&main_game] {
        MainGameProc* m = main_game.proc();
        return m && m->seated();
      };
      h.blocks_minimap = [&main_game] {
        MainGameProc* m = main_game.proc();
        return m && m->fighting();
      };
      h.action = [&main_game, &lui_glue](ui::HudAction a, int) {
        if (a == ui::HudAction::kQuest) return lui_glue.quest_button_hud();  // LUI: case 0x18
        MainGameProc* m = main_game.proc();
        if (!m || a != ui::HudAction::kStandUp) return false;
        m->stand_up();  // the bottom panel's STAND UP
        return true;
      };
      hud.set_avatar(std::move(h));
    }
    if (front.visual()) front.main_game_factory = [&main_game] { return main_game.make_proc(); };
    FxFrontProbe fx_front(runner.probes().front, main_game);  // X1: `front fx ...`
    {
      scenario::Probes probes = runner.probes();
      probes.world = &main_game;
      probes.fsm = &main_game;
      probes.chairs = &main_game;
      // LUI: `front lui ...` and `expect world /lui/...` in front of the chains.
      lui_glue.attach(ui.created() ? &ui : nullptr, &hud, [&main_game] { return main_game.proc(); }, probes.front,
                      probes.world);
      probes.front = &lui_glue;
      fx_front.set_next(probes.front);  // X1: `front fx ...` in front of the chains
      probes.front = &fx_front;
      probes.world = &lui_glue;
      runner.set_probes(probes);
    }
    // L9: the options page (FLCSoundOption) on the app's settings, and `expect world /options/..`.
    ui.options.stream_volume = [&sound_mgr] { return sound_mgr.stream_volume(); };
    ui.options.effect_volume = [&sound_mgr] { return sound_mgr.effect_volume(); };
    ui.options.set_volumes = [&sound_mgr](int stream_cb, int effect_cb) { sound_mgr.set_volumes(stream_cb, effect_cb); };
    ui.options.map_option = [&game_options] { return game_options.values().map_option; };
    ui.options.set_map_option = [&game_options, &save_options](int m) {  // (no rendering effect, A-R3-01)
      game_options.values().map_option = m;
      save_options();
    };
    ui.options.reel_scheme = [&reel_scheme] { return reel_scheme; };
    ui.options.set_reel_scheme = [&](int scheme) {
      reel_scheme = scheme;
      game_options.values().reel_scheme = scheme;
      save_options();
      main_game.set_reel_scheme(scheme);
      log::linef("Options: reel input {} (bUsePoll {})", scheme == 1 ? "mouse circles" : "keyboard + mouse buttons", scheme);
    };
    OptionsProbe options_probe(game_options, reel_scheme);
    options_probe.ui = ui.created() ? &ui : nullptr;
    options_probe.sound = &sound_mgr;
    {
      scenario::Probes probes = runner.probes();
      options_probe.fallback = probes.world;
      probes.world = &options_probe;
      runner.set_probes(probes);
    }
    MouseMessages mouse_messages;

    // --debug-ui: developer overlay (not part of the original game). It observes window events
    // next to the game's input handler.
    render::DebugOverlay overlay;
    if (opt.debug_ui) {
      if (overlay.init(window.sdl(), device.d3d(), device.context(), device.width(), device.height(), err)) {
        window.set_event_hook([&overlay](const SDL_Event& ev) { overlay.process_event(ev); });
        log::line("Debug overlay: on");
      } else {
        log::line("Debug overlay failed: " + err);
      }
    }

    // mouse bounds (0, 0, width, height), wheel 0..1000.
    input.mouse().set_bounds(0, 0, window.width(), window.height(), 0, 1000);
    // QPF timer (FrameTimer); the loop measures the time per frame.
    FrameTimer timer;
    // Q1: [perf] lines (memory and real frame time); on by default for the soak bot.
    PerfLog perf(opt.perf_log_s > 0.0 ? opt.perf_log_s : (opt.autoplay_fishing ? 10.0 : 0.0));
    timer.set_fixed_dt(opt.fixed_dt);

    // L1c: the aquarium (state 5): FLAquaControl's screens, the tank room and the shop preview.
    AquariumHostEnv aq_env;
    aq_env.app = &app;
    aq_env.session = &session;
    aq_env.ui = ui.created() ? &ui : nullptr;
    aq_env.device = &ffp;
    aq_env.vfs = vfs_ok ? &vfs : nullptr;
    aq_env.data = vfs_ok ? &game_data : nullptr;
    aq_env.seed = opt.seed;
    aq_env.clock_ms = [&timer] { return static_cast<std::uint32_t>(timer.total() * 1000.0); };
    AquariumHost aquarium(aq_env);
    if (front.visual()) front.aquarium_factory = [&aquarium] { return aquarium.make_proc(); };
    // State changes with the frame number and the game time (sum of frame times): with
    // --fixed-dt both are reproducible, so two runs give the same log (tools/log_diff.py).
    app.set_trace([&frames_done, &timer](const char* what, int state) {
      if (what[0] == 'u') return;  // updates run every frame
      log::linef("State {} {} ({}) at frame {}, t={:.4f}", what, state, FLApp::state_name(state), frames_done,
                 timer.total());
    });
    if (opt.fixed_dt > 0.0) {
      // Reproducible runs: click timestamps follow the game time, not timeGetTime(), and the
      // double-click window is the Windows default instead of the user's setting.
      input.mouse().set_clock([&timer] { return static_cast<std::uint32_t>(timer.total() * 1000.0); });
      input.mouse().set_double_click_ms(500);
    }
    // A scripted run takes input only from the script.
    input.set_device_events_enabled(!runner.has_script());
    window.set_event_handler([&input](const SDL_Event& ev) { input.handle_sdl_event(ev); });
    log::line("Initialize Game Application OK!");

    // PrintScreen in states 2 and 4 saves a screenshot.
    std::vector<std::string> pending_shots;
    int print_screen_count = 0;
    app.set_screenshot_handler([&] { pending_shots.push_back(std::format("ScreenShot{:03}", print_screen_count++)); });

    struct AppHost final : scenario::Host {
      FLApp& app;
      explicit AppHost(FLApp& a) : app(a) {}
      platform::Input& input() override { return app.input(); }
      int active_state() const override { return app.active_state(); }
      void request_state(int state) override { app.set_state(state); }
    } host(app);

    auto log_actions = [](const scenario::FrameActions& a) {
      for (const std::string& l : a.log) log::line(l);
      if (a.failed) log::line("Scenario FAILED: " + a.error);
    };

    const unsigned sync_interval = opt.vsync ? *opt.vsync : (opt.warp ? 0u : 1u);
    const render::Color clear = render::Color::from_argb(opt.clear_argb);

    // 15. Main loop (FLApp::Run). Per frame: window messages -> frame time ->
    //     scenario step -> key messages (F4 branch) -> world tick, watchdog, state tick, clock
    //     -> render -> present.
    for (;;) {
      if (!window.pump_events()) {
        log::line("Window closed.");
        break;
      }
      const double dt = timer.tick();
      perf.frame();
      if (opt.autoplay_fishing && perf.elapsed_s() >= opt.autoplay_minutes * 60.0) {
        const auto caught = session.query("/client/fishing/caught");
        const auto lost = session.query("/client/fishing/lost");
        log::linef("[autoplay] time is up after {:.1f} min: {} catches, {} lost fights, {} frames",
                   perf.elapsed_s() / 60.0, caught ? caught->dump() : "?", lost ? lost->dump() : "?",
                   frames_done);
        perf.report();
        break;
      }
      const scenario::FrameActions actions = runner.step(host);
      log_actions(actions);
      if (actions.failed) {
        exit_code = kExitScenarioFailed;
        break;
      }

      const auto key_messages = input.take_key_messages();
      for (platform::Dik key : key_messages) app.handle_key_message(key);
      // U1: window messages to the UI (WndProc): mouse, keys, typed text. G3: the
      // mouse messages the UI does not take go to the current proc (proc).
      const std::string typed = input.take_text();
      mouse_messages.feed(ui.created() ? &ui : nullptr, input, [&app](int t, int x, int y, int z) {
        if (Proc* p = app.proc()) p->mouse_message(t, x, y, z);
      });
      if (ui.created()) feed_ui_input(ui, input, {key_messages.begin(), key_messages.end()}, typed, false);
      app.frame(static_cast<float>(dt));
      sound_mgr.frame(dt);  // S1: sound clock + feed the audio device
      item_glue.on_frame(app.active_state());  // G5UI: state 7 in-game UI
      if (ui.created()) ui.update(static_cast<float>(dt));

      // Render step (shape): clear, the state's drawing through the
      // FFP device (procs draw here once R2/R3/U1 exist), the developer overlay last.
      // Clear with FLApp (G2: white during the intro), then the
      // background page, the proc's drawing, the UI.
      device.clear(front.visual() ? render::Color::from_argb(front.clear_color()) : clear);
      ffp.reset_frame_stats();
      if (ui.created()) {
        ui.render_background();
        front.render_proc(ffp);
        ui.render_foreground();
      }
      if (overlay.initialized()) {
        render::OverlayInfo info;
        info.frame = frames_done;
        info.frame_ms = dt * 1000.0;
        info.adapter = device.adapter();
        info.warp = device.warp();
        info.game_state = app.active_state();
        overlay.render(device.context(), device.back_buffer_rtv(), info, &ffp);
      }

      std::vector<std::string> shots = actions.shots;
      shots.insert(shots.end(), pending_shots.begin(), pending_shots.end());
      pending_shots.clear();
      for (const std::string& name : shots) {
        render::Image image;
        const std::filesystem::path file = shot_dir / (name + ".png");
        if (!device.capture_back_buffer(image, err) || !render::write_png_rgb(file, image, err)) {
          log::linef("Screenshot '{}' failed: {}", name, err);
          exit_code = kExitScenarioFailed;
          break;
        }
        log::linef("Screenshot: {} ({}x{}, frame {})", text::wide_to_utf8(file.filename().wstring()),
                   image.width, image.height, frames_done);
      }
      if (exit_code != kExitOk) break;

      if (!device.present(sync_interval, err)) {
        log::line("Present failed: " + err);
        exit_code = kExitStartupError;
        break;
      }
      ++frames_done;

      if (app.quit_requested()) {
        // State 8 posted the quit message: the loop ends like GetMessage() returning 0.
        log::linef("Quit message after {} frames.", frames_done);
        if (runner.has_script()) {
          const scenario::FrameActions fin = runner.finish_after_app_quit(host);
          log_actions(fin);
          if (fin.failed) exit_code = kExitScenarioFailed;
        }
        break;
      }
      if (actions.quit) {
        log::linef("Scenario quit after {} frames.", frames_done);
        break;
      }
      if (runner.has_script() && runner.finished()) {
        log::linef("Scenario finished after {} frames.", frames_done);
        break;
      }
      if (opt.frames && frames_done >= *opt.frames) {
        log::linef("Frame limit reached ({} frames).", frames_done);
        break;
      }
    }
    window.set_event_hook(nullptr);
    window.set_event_handler(nullptr);
    app.release_current_proc();  // before the front screens and the UI it uses go away
    ui.set_game(nullptr);
    app.set_sound(nullptr);
    log::linef("Sound: {} frames mixed, {} voices playing at exit", audio_device.mixer().frames_mixed(),
               audio_device.mixer().playing_count());
  }
  log::close();
  return exit_code;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  SDL_SetMainReady();
  std::vector<std::wstring> args(argv + 1, argv + argc);
  fc::Options opt;
  std::string error;
  if (!fc::parse_options(args, opt, error)) {
    attach_parent_console();
    std::fprintf(stderr, "FishingChamp: %s\n\n%s", error.c_str(), fc::usage_text());
    return fc::kExitStartupError;
  }
  if (opt.help) {
    attach_parent_console();
    std::fputs(fc::usage_text(), stdout);
    return fc::kExitOk;
  }
  const int code = run(opt);
  SDL_Quit();
  return code;
}
