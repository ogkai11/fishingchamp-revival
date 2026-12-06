// fc_viewer --mpd (phase U1): the original UI screens through the U1 toolkit.
//
//   fc_viewer --mpd <Screen> [--warp] [--hidden] [--frames N] [--shot out.png] [--game-dir D]
//
// --mpd shows a Models\Menu screen through the U1 toolkit (fl_2dui::UiRoot::show_screen):
// "MapSelect", "CharCreate" and "CharSelect" open the way the game opens them (panels shown
// and hidden by the managers); any other file name ("Shop", "GameInUI.mpd", ...) is shown with
// every control as stored in the file. The mouse works (hover, push, radio/check toggles, edit
// boxes take typed text). --shot writes the frame after N frames (default 2) and exits; with
// no --frames/--shot the window stays open until it is closed. Later phases add --model/--map.
#include <SDL3/SDL.h>

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "engine/platform/input.h"
#include "engine/platform/window.h"
#include "engine/render/device.h"
#include "engine/render/ffp_device.h"
#include "engine/render/image.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"

namespace {

int usage() {
  std::fputs(
      "usage: fc_viewer --mpd <Screen> [--warp] [--hidden] [--frames N] [--shot out.png] [--game-dir D]\n"
      "  <Screen>: MapSelect | CharCreate | CharSelect | any Models\\Menu file (Shop, GameInUI.mpd, ...)\n",
      stderr);
  return 2;
}

}  // namespace

// Called by fc_viewer's wmain when the arguments contain --mpd.
int run_mpd_viewer(int argc, wchar_t** argv) {
  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) args.push_back(fc::text::wide_to_utf8(argv[i]));
  std::optional<std::string> mpd, shot;
  std::optional<std::filesystem::path> game_cli;
  bool warp = false, hidden = false;
  int frames = -1;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& a = args[i];
    if (a == "--mpd" && i + 1 < args.size()) mpd = args[++i];
    else if (a == "--shot" && i + 1 < args.size()) shot = args[++i];
    else if (a == "--game-dir" && i + 1 < args.size()) game_cli = std::filesystem::path(fc::text::utf8_to_wide(args[++i]));
    else if (a == "--frames" && i + 1 < args.size()) frames = std::atoi(args[++i].c_str());
    else if (a == "--warp") warp = true;
    else if (a == "--hidden") hidden = true;
    else return usage();
  }
  if (!mpd) return usage();
  if (shot && frames < 0) frames = 2;

  const auto game = fc::config::resolve_game_dir(game_cli, fc::paths::exe_dir());
  fc::assets::Vfs vfs;
  std::string err;
  if (!vfs.mount(game.path, err)) {
    std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
    return 1;
  }
  fc::data::GameData game_data;  // texts of the message boxes and notices (FL_DATA)
  {
    fc::data::LoadLog lg;
    fc::data::load_game_data(vfs, game_data, lg);
  }
  int code = 0;
  {
    fc::platform::Window window;
    fc::platform::WindowDesc wd;
    wd.hidden = hidden;
    wd.title = "fc_viewer - " + *mpd;
    if (!window.create(wd, err)) {
      std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
      return 1;
    }
    fc::render::Device device;
    fc::render::DeviceDesc dd;
    dd.warp = warp;
    if (!device.create(window.hwnd(), window.width(), window.height(), dd, err)) {
      std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
      return 1;
    }
    fc::render::FfpDevice ffp;
    if (!ffp.create(device.d3d(), device.context(), err)) {
      std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
      return 1;
    }
    ffp.set_default_target(device.back_buffer_rtv(), device.depth_dsv(), device.width(), device.height());

    fc::ui::UiRoot ui;
    ui.log = [](const std::string& l) { std::printf("%s\n", l.c_str()); };
    fc::ui::UiRoot::Config cfg;
    cfg.vfs = &vfs;
    cfg.device = &ffp;
    cfg.data = &game_data;
    if (!ui.create(cfg, err) || !ui.show_screen(*mpd, err)) {
      std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
      return 1;
    }
    fc::platform::Input input;
    window.set_event_handler([&input](const SDL_Event& ev) { input.handle_sdl_event(ev); });
    int frame = 0;
    for (;;) {
      if (!window.pump_events()) break;
      std::vector<fc::ui::UiInput> keys;
      ui.feed_frame_input({input.cursor_x(), input.cursor_y()}, input.mouse().live_button(fc::platform::MouseButton::Left),
                          input.mouse().live_button(fc::platform::MouseButton::Right));
      for (wchar_t c : fc::text::utf8_to_wide(input.take_text())) {
        fc::ui::UiInput in;
        in.kind = fc::ui::UiInput::Kind::Char;
        in.ch = c;
        ui.input(in);
      }
      (void)input.take_key_messages();
      ui.update(1.0f / 60.0f);
      device.clear(fc::render::Color::from_argb(0xFF000000));
      ui.render();
      ++frame;
      if (frames >= 0 && frame >= frames) {
        if (shot) {
          fc::render::Image img;
          if (!device.capture_back_buffer(img, err) ||
              !fc::render::write_png_rgb(std::filesystem::path(fc::text::utf8_to_wide(*shot)), img, err)) {
            std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
            code = 1;
          } else {
            std::printf("Screenshot: %s\n", shot->c_str());
          }
        }
        break;
      }
      if (!device.present(warp ? 0u : 1u, err)) break;
    }
    window.set_event_handler(nullptr);
  }
  return code;
}
