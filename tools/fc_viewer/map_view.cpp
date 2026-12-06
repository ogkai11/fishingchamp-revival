// fc_viewer --map <file|index> [--time hh:mm] [--cam x,z | x,y,z[,yaw[,pitch]]] [--mode 0|1|2]
//           [--shot out.png] [--warp] [--overview] [--no-cull] [--fog] [--frames n] [--bench n]
//           [--dist d] [--far f] [--size WxH] [--game-dir D]
//
// Loads a shipped map with the LoadMap port (fl_main/load_map, the 11-row table: index 0..10 or a
// name such as Forest / Forest.flm) and draws it with the R3 world scene (fl_objects/world_scene).
//   --cam      the camera target (the avatar position of the game): x,z (y = walk height) or
//              x,y,z, then the FLCamera yaw and pitch in degrees. Default: the map centre, yaw 0,
//              the preset pitch of the mode.
//   --mode     FLCamera preset 0 (default), 1 or 2.
//   --overview top-down picture of the whole map (pitch 89.9, far plane 1000, no culling) for
//              comparison with the A4b plots: x to the right, z up.
//   --frames   frames rendered before the shot at 60 Hz (default 2: animated NPCs pick a clip in
//              the update after their first visible frame).
//   --bench n  render n frames, waiting for the GPU each frame, and print the mean frame time.
// Without --shot a window opens: WASD / arrows move, drag = rotate, wheel = zoom, T = +30 min,
// F = fog, 1/2/3 = camera mode, O = toggle culling, Esc = quit.
// Exit codes: 0 ok, 1 failure (load error, missing texture or model, render error), 2 usage.
#include "tools/fc_viewer/map_view.h"

#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>

#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "engine/platform/window.h"
#include "engine/render/device.h"
#include "engine/render/ffp_device.h"
#include "engine/render/model.h"
#include "fl_main/load_map.h"
#include "fl_objects/camera.h"
#include "fl_objects/world_scene.h"

namespace fc::viewer {
namespace {

constexpr int kExitOk = 0, kExitFail = 1, kExitUsage = 2;
constexpr float kDeg = 3.14159265358979f / 180.0f;

struct MapArgs {
  std::string map;
  int hour = 12, minute = 0;
  std::vector<float> cam;
  int mode = 0;
  std::optional<std::filesystem::path> shot, game_dir;
  bool warp = false, overview = false, no_cull = false, fog = false;
  int frames = 2, bench = 0;
  std::optional<float> dist, far_plane;
  int width = 1024, height = 768;
};

const char* kMapUsage =
    "usage: fc_viewer --map <index|name> [--time hh:mm] [--cam x,z|x,y,z[,yaw[,pitch]]] [--mode 0|1|2]\n"
    "       [--shot out.png] [--warp] [--overview] [--no-cull] [--fog] [--frames n] [--bench n]\n"
    "       [--dist d] [--far f] [--size WxH] [--game-dir D]\n";

bool parse(int argc, wchar_t** argv, MapArgs& a, std::string& err) {
  for (int i = 1; i < argc; ++i) {
    const std::string k = text::wide_to_utf8(argv[i]);
    auto next = [&]() -> std::string {
      if (i + 1 >= argc) {
        err = k + " needs a value";
        return {};
      }
      return text::wide_to_utf8(argv[++i]);
    };
    try {
      if (k == "--map") a.map = next();
      else if (k == "--time") {
        const std::string v = next();
        const auto c = v.find(':');
        a.hour = std::stoi(v.substr(0, c));
        a.minute = c == std::string::npos ? 0 : std::stoi(v.substr(c + 1));
        if (a.hour < 0 || a.hour > 23 || a.minute < 0 || a.minute > 59) {
          err = "--time wants hh:mm (00:00..23:59)";
          return false;
        }
      } else if (k == "--cam") {
        const std::string v = next();
        std::size_t p = 0;
        while (p <= v.size()) {
          std::size_t q = v.find(',', p);
          if (q == std::string::npos) q = v.size();
          a.cam.push_back(std::stof(v.substr(p, q - p)));
          p = q + 1;
        }
        if (a.cam.size() < 2 || a.cam.size() > 5) {
          err = "--cam wants x,z or x,y,z[,yaw[,pitch]]";
          return false;
        }
      } else if (k == "--mode") a.mode = std::stoi(next());
      else if (k == "--shot") a.shot = std::filesystem::path(text::utf8_to_wide(next()));
      else if (k == "--game-dir") a.game_dir = std::filesystem::path(text::utf8_to_wide(next()));
      else if (k == "--warp") a.warp = true;
      else if (k == "--overview") a.overview = true;
      else if (k == "--no-cull") a.no_cull = true;
      else if (k == "--fog") a.fog = true;
      else if (k == "--frames") a.frames = std::max(1, std::stoi(next()));
      else if (k == "--bench") a.bench = std::max(1, std::stoi(next()));
      else if (k == "--dist") a.dist = std::stof(next());
      else if (k == "--far") a.far_plane = std::stof(next());
      else if (k == "--size") {
        const std::string v = next();
        const auto x = v.find('x');
        if (x == std::string::npos) {
          err = "--size wants WxH";
          return false;
        }
        a.width = std::stoi(v.substr(0, x));
        a.height = std::stoi(v.substr(x + 1));
      } else if (k == "--help" || k == "-h") {
        err = "help";
        return false;
      } else {
        err = "unknown option " + k;
        return false;
      }
    } catch (const std::exception&) {
      err = "bad value for " + k;
      return false;
    }
    if (!err.empty()) return false;
  }
  if (a.mode < 0 || a.mode > 2) {
    err = "--mode is 0, 1 or 2";
    return false;
  }
  return true;
}

// "6", "Forest", "forest.flm", "Models/Map/Forest.flm" -> 6
int map_index(const std::string& s) {
  if (!s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; })) {
    const int i = std::stoi(s);
    return i >= 0 && i < assets::kMapCount ? i : -1;
  }
  std::string name = s;
  const auto slash = name.find_last_of("/\\");
  if (slash != std::string::npos) name = name.substr(slash + 1);
  for (int i = 0; i < assets::kMapCount; ++i) {
    std::string f = assets::kMapFiles[i];
    if (_stricmp(f.c_str(), name.c_str()) == 0) return i;
    if (_stricmp(f.substr(0, f.size() - 4).c_str(), name.c_str()) == 0) return i;
  }
  return -1;
}

struct MapScene {
  fl_main::LoadedMap map;
  render::TextureCache textures;
  objects::WorldScene world;
};

}  // namespace

bool wants_map(int argc, wchar_t** argv) {
  for (int i = 1; i < argc; ++i)
    if (std::wstring(argv[i]) == L"--map") return true;
  return false;
}

int run_map(int argc, wchar_t** argv) {
  MapArgs a;
  std::string err;
  if (!parse(argc, argv, a, err)) {
    if (err == "help") {
      std::fputs(kMapUsage, stdout);
      return kExitOk;
    }
    std::fprintf(stderr, "fc_viewer: %s\n%s", err.c_str(), kMapUsage);
    return kExitUsage;
  }
  const int index = map_index(a.map);
  if (index < 0) {
    std::fprintf(stderr, "fc_viewer: unknown map %s (0..10 or a name of the 11-row table)\n", a.map.c_str());
    return kExitUsage;
  }

  const bool windowed = !a.shot && a.bench == 0;
  platform::Window window;
  render::Device wdevice;
  render::ComPtr<ID3D11Device> device;
  render::ComPtr<ID3D11DeviceContext> context;
  render::RenderTarget target;
  render::DeviceDesc desc;
  desc.warp = a.warp;
  if (windowed) {
    platform::WindowDesc wd;
    wd.width = a.width;
    wd.height = a.height;
    wd.title = "fc_viewer";
    if (!window.create(wd, err) || !wdevice.create(window.hwnd(), a.width, a.height, desc, err)) {
      std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
      return kExitFail;
    }
    device = wdevice.d3d();
    context = wdevice.context();
  } else if (!render::create_device(desc, device, context, err) ||
             !target.create(device.Get(), a.width, a.height, true, err)) {
    std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
    return kExitFail;
  }
  render::FfpDevice ffp;
  if (!ffp.create(device.Get(), context.Get(), err)) {
    std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
    return kExitFail;
  }
  if (windowed) ffp.set_default_target(wdevice.back_buffer_rtv(), wdevice.depth_dsv(), a.width, a.height);
  else ffp.set_default_target(target.rtv(), target.dsv(), a.width, a.height);

  assets::Vfs vfs;
  const auto gd = config::resolve_game_dir(a.game_dir, paths::exe_dir());
  if (!vfs.mount(gd.path, err)) {
    std::fprintf(stderr, "fc_viewer: cannot mount the game folder: %s\n", err.c_str());
    return kExitFail;
  }
  auto scene = std::make_unique<MapScene>();
  const auto t0 = std::chrono::steady_clock::now();
  if (!fl_main::load_map(vfs, index, scene->map, err)) {
    std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
    return kExitFail;
  }
  objects::WorldSource src;
  src.flm = &scene->map.flm;
  for (const auto& p : scene->map.tile_textures) src.tile_packs.push_back(p.loaded ? &p.itf : nullptr);
  if (!scene->map.water_textures.empty() && scene->map.water_textures[0].loaded) src.water = &scene->map.water_textures[0].itf;
  if (!scene->world.create(device.Get(), scene->textures, vfs, src, err)) {
    std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
    return kExitFail;
  }
  const double load_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  const auto warnings = scene->world.warnings();
  for (const auto& w : warnings) std::printf("fc_viewer: warning: %s\n", w.c_str());
  scene->world.set_clock(a.hour, a.minute);
  scene->world.set_fog(a.fog);

  // Camera: target = the avatar position.
  const assets::FlmTerrain& t = scene->map.flm.terrain;
  const float cx = static_cast<float>(t.grid_x) * t.scale * 0.5f, cz = static_cast<float>(t.grid_z) * t.scale * 0.5f;
  objects::Vec3 avatar{cx, 0, cz};
  bool explicit_y = false;
  if (a.cam.size() == 2) avatar = {a.cam[0], 0, a.cam[1]};
  else if (a.cam.size() >= 3) avatar = {a.cam[0], a.cam[1], a.cam[2]}, explicit_y = true;
  auto ground = [&](objects::Vec3& p) {
    const fl_main::WalkSample ws = fl_main::walk_sample(scene->map, p.x, p.y, p.z);
    if (ws.on_height_mesh || ws.tile >= 0) p.y = ws.y;
  };
  if (!explicit_y) ground(avatar);
  objects::FLCamera cam;
  cam.set_aspect(static_cast<float>(a.height) / static_cast<float>(a.width));
  cam.set_mode(a.mode);
  const bool cull = !(a.no_cull || a.overview);
  if (a.overview) {
    cam.set_far(1000.0f);
    cam.update(avatar);
    cam.set_pitch(89.9f * kDeg);
    cam.set_distance(static_cast<float>(std::max(t.grid_x, t.grid_z)) * t.scale * 1.25f);
  }
  if (a.far_plane) cam.set_far(*a.far_plane);
  objects::Vec3 aux{0, 0, 1};
  cam.update(avatar, aux);
  if (a.cam.size() >= 4) cam.set_yaw(a.cam[3] * kDeg);
  if (a.cam.size() >= 5) cam.set_pitch(a.cam[4] * kDeg);
  if (a.dist) cam.set_distance(*a.dist);

  constexpr float kDt = 1.0f / 60.0f;
  std::uint64_t now_ms = 0;
  auto frame = [&](float dt) {
    scene->world.update(dt);
    scene->world.render(ffp, cam, avatar, now_ms, dt, cull);
    now_ms += static_cast<std::uint64_t>(dt * 1000.0f + 0.5f);
  };
  auto print_stats = [&]() {
    const auto& s = scene->world.stats();
    std::printf(
        "map %s (index %d) time %02d:%02d mode %d target (%.2f, %.2f, %.2f) eye (%.2f, %.2f, %.2f) "
        "tiles %d water %d lit %d objects %d/%d groups %d faded %d glows %d draws %u sky %d stars %d "
        "lamps %s warnings %zu load %.0f ms\n",
        scene->map.file_name.c_str(), index, a.hour, a.minute, a.mode, avatar.x, avatar.y, avatar.z,
        cam.eye().x, cam.eye().y, cam.eye().z, s.visible_tiles, s.water_quads, s.lit_tiles, s.objects_drawn,
        s.objects_total, s.groups_drawn, s.faded, s.lamp_glows, s.draws, scene->world.sky().sky_index(),
        scene->world.sky().star_mode(), scene->world.lamps_on() ? "on" : "off", warnings.size(), load_ms);
  };

  if (a.bench > 0) {
    D3D11_QUERY_DESC qd{D3D11_QUERY_EVENT, 0};
    render::ComPtr<ID3D11Query> q;
    device->CreateQuery(&qd, &q);
    frame(kDt);  // warm-up (shader variants, uploads)
    frame(kDt);
    const auto b0 = std::chrono::steady_clock::now();
    for (int i = 0; i < a.bench; ++i) {
      frame(kDt);
      context->End(q.Get());
      while (context->GetData(q.Get(), nullptr, 0, 0) == S_FALSE) {
      }
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - b0).count() / a.bench;
    print_stats();
    std::printf("bench %s %d frames %.3f ms/frame adapter %s\n", scene->map.file_name.c_str(), a.bench, ms,
                render::adapter_name(device.Get()).c_str());
    if (!a.shot) return warnings.empty() ? kExitOk : kExitFail;
  }

  if (!windowed) {
    for (int i = 0; i < a.frames; ++i) frame(kDt);
    if (!ffp.last_error().empty()) {
      std::fprintf(stderr, "fc_viewer: render error: %s\n", ffp.last_error().c_str());
      return kExitFail;
    }
    render::Image img;
    if (!render::read_texture_rgba(device.Get(), context.Get(), target.texture(), img, err) ||
        !render::write_png_rgb(*a.shot, img, err)) {
      std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
      return kExitFail;
    }
    // Variance of the luminance (a quick "not blank" number).
    double sum = 0, sum2 = 0;
    const std::size_t n = img.rgba.size() / 4;
    for (std::size_t i = 0; i < img.rgba.size(); i += 4) {
      const double l = 0.299 * img.rgba[i] + 0.587 * img.rgba[i + 1] + 0.114 * img.rgba[i + 2];
      sum += l;
      sum2 += l * l;
    }
    const double mean = sum / n, var = sum2 / n - mean * mean;
    print_stats();
    std::printf("shot %s %dx%d mean %.1f variance %.1f\n", text::wide_to_utf8(a.shot->wstring()).c_str(), img.width,
                img.height, mean, var);
    for (const auto& u : ffp.unsupported()) std::printf("fc_viewer: unsupported state %s\n", u.c_str());
    return warnings.empty() ? kExitOk : kExitFail;
  }

  // Interactive window.
  bool dragging = false, quit = false, cull_on = cull;
  int hour = a.hour, minute = a.minute;
  bool keys[6] = {};
  window.set_event_handler([&](const SDL_Event& ev) {
    switch (ev.type) {
      case SDL_EVENT_MOUSE_BUTTON_DOWN: dragging = true; break;
      case SDL_EVENT_MOUSE_BUTTON_UP: dragging = false; break;
      case SDL_EVENT_MOUSE_MOTION:
        if (dragging) cam.rotate(ev.motion.xrel * 0.01f);
        break;
      case SDL_EVENT_MOUSE_WHEEL: cam.zoom(ev.wheel.y < 0); break;
      case SDL_EVENT_KEY_DOWN:
      case SDL_EVENT_KEY_UP: {
        const bool down = ev.type == SDL_EVENT_KEY_DOWN;
        const SDL_Keycode k = ev.key.key;
        if (k == SDLK_W || k == SDLK_UP) keys[0] = down;
        else if (k == SDLK_S || k == SDLK_DOWN) keys[1] = down;
        else if (k == SDLK_A || k == SDLK_LEFT) keys[2] = down;
        else if (k == SDLK_D || k == SDLK_RIGHT) keys[3] = down;
        if (!down) break;
        if (k == SDLK_ESCAPE) quit = true;
        else if (k == SDLK_T) {
          minute += 30;
          if (minute >= 60) minute -= 60, hour = (hour + 1) % 24;
          scene->world.set_clock(hour, minute);
          std::printf("time %02d:%02d\n", hour, minute);
        } else if (k == SDLK_F) {
          a.fog = !a.fog;
          scene->world.set_fog(a.fog);
        } else if (k == SDLK_O) cull_on = !cull_on;
        else if (k == SDLK_1 || k == SDLK_2 || k == SDLK_3) cam.set_mode(static_cast<int>(k - SDLK_1));
        else if (k == SDLK_P) print_stats();
        break;
      }
      default: break;
    }
  });
  auto last = std::chrono::steady_clock::now();
  while (!quit && window.pump_events()) {
    const auto nowt = std::chrono::steady_clock::now();
    const float dt = std::min(std::chrono::duration<float>(nowt - last).count(), 0.1f);
    last = nowt;
    const float yaw = cam.yaw();
    const objects::Vec3 fwd{std::sin(yaw), 0, std::cos(yaw)}, right{std::cos(yaw), 0, -std::sin(yaw)};
    const float speed = 6.0f * dt;
    if (keys[0]) avatar = avatar + fwd * speed;
    if (keys[1]) avatar = avatar - fwd * speed;
    if (keys[2]) avatar = avatar - right * speed;
    if (keys[3]) avatar = avatar + right * speed;
    ground(avatar);
    cam.update(avatar, aux);
    scene->world.update(dt);
    scene->world.render(ffp, cam, avatar, now_ms, dt, cull_on);
    now_ms += static_cast<std::uint64_t>(dt * 1000.0f);
    if (!wdevice.present(1, err)) break;
  }
  return kExitOk;
}

}  // namespace fc::viewer
