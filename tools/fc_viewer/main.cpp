// fc_viewer: look at the original models through the rewrite's renderer (phase R2).
//
//   fc_viewer --model <file>  [--clip <n|name>] [options]   one .i3d (fish, item, map object)
//   fc_viewer --avatar <1..4> [--equip k,k,...] [--clip <n|name>] [--fishing] [options]
//   fc_viewer --map <index|name> [--time hh:mm] [--cam ...] [--shot out.png]  (R3, map_view.cpp)
//   fc_viewer --mpd <Screen> [--warp] [--hidden] [--frames N] [--shot out.png] [--game-dir D]
//             a Models\Menu screen through the U1 UI toolkit (tools/fc_viewer/mpd_view.cpp)
//
// <file>: a path relative to <game>\Models ("Fishes/F000100_H.i3d"), relative to the game folder
// ("Models/Item/Bag/C01_B001.i3d"), absolute, or an archive entry ("Aquarium.IGD/X.I3D").
// --avatar builds a character the way the game does (CHARACTER.FOB parts + ITEM models, rod and
// bag on the body's dummy nodes). --equip takes ITEM keys as 6 hex digits (category, region,
// number: 080101 = Basic Rod, 070101 = Tin Robot bag, 060101 = Sunglasses, 010101 = hair).
// --clip: for --model a clip index or name of the file; for --avatar an index into the game's
// animation table (0 = FB000 ... 54 = SM000) or a clip name.
//
// Options:
//   --shot <png>      render one frame offscreen, write it, exit (no window)
//   --warp            WARP software rasterizer (deterministic)
//   --time <s>        play the clip for this many seconds before the shot (30 frames per second)
//   --frame <f>       jump to this clip frame instead
//   --bind            show the bind pose (no clip)
//   --yaw <deg> --pitch <deg> --zoom <x>   camera (yaw 0 = from the front, -Z; default: fish
//                                          and other long models from the side)
//   --size <W>x<H>    image size (default 1024x768, the original window)
//   --bg #RRGGBB      clear colour (default #404850)
//   --game-dir <dir>  the original install (default: the usual resolution order)
//   --list-clips      print the clips and exit
//   --fishing         fishing mode: the animated rod (C0x_FL###) instead of the rod in hand
//   --shop-body       build the avatar on C0x_0002.i3d (the shop preview body with SM000..SM003)
// Interactive window (no --shot): drag = rotate, wheel = zoom, Space = pause, Left/Right = clip,
// Up/Down = scrub, B = bind pose, Esc = quit.
// Exit codes: 0 ok, 1 failure (missing file, missing texture, render error), 2 usage.
#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "engine/assets/i3d.h"
#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "engine/platform/window.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/device.h"
#include "engine/render/ffp_device.h"
#include "engine/render/model.h"
#include "fl_objects/avatar_model_mng.h"
#include "fl_data/item_manager.h"
#include "fl_objects/base_avatar.h"
#include "tools/fc_viewer/map_view.h"

namespace {

using namespace fc;
namespace i3d = assets::i3d;

constexpr int kExitOk = 0, kExitFail = 1, kExitUsage = 2;

struct Args {
  std::string model;
  int avatar = 0;
  std::vector<std::uint32_t> equip;
  std::string clip;
  std::optional<std::filesystem::path> shot;
  std::optional<std::filesystem::path> game_dir;
  bool warp = false, bind = false, fishing = false, list_clips = false, shop_body = false;
  float time = 0;
  std::optional<float> frame, yaw;
  float pitch = 10, zoom = 1;
  int width = 1024, height = 768;
  std::uint32_t bg = 0xFF404850;
};

const char* kUsage =
    "usage: fc_viewer (--model <file> | --avatar <1..4> [--equip k,k]) [--clip n|name]\n"
    "       fc_viewer --mpd <Screen> [--warp] [--hidden] [--frames N] [--shot out.png]   (U1 screens)\n"
    "       [--shot out.png] [--warp] [--time s | --frame f | --bind] [--fishing] [--shop-body]\n"
    "       [--yaw d] [--pitch d] [--zoom x] [--size WxH] [--bg #RRGGBB] [--game-dir D] [--list-clips]\n";

bool parse(int argc, wchar_t** argv, Args& a, std::string& err) {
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
      if (k == "--model") a.model = next();
      else if (k == "--avatar") a.avatar = std::stoi(next());
      else if (k == "--equip") {
        const std::string v = next();
        std::size_t p = 0;
        while (p < v.size()) {
          std::size_t q = v.find(',', p);
          if (q == std::string::npos) q = v.size();
          std::string tok = v.substr(p, q - p);
          if (tok.starts_with("0x") || tok.starts_with("0X")) tok = tok.substr(2);
          a.equip.push_back(static_cast<std::uint32_t>(std::stoul(tok, nullptr, 16)));
          p = q + 1;
        }
      } else if (k == "--clip") a.clip = next();
      else if (k == "--shot") a.shot = std::filesystem::path(text::utf8_to_wide(next()));
      else if (k == "--game-dir") a.game_dir = std::filesystem::path(text::utf8_to_wide(next()));
      else if (k == "--warp") a.warp = true;
      else if (k == "--bind") a.bind = true;
      else if (k == "--fishing") a.fishing = true;
      else if (k == "--shop-body") a.shop_body = true;
      else if (k == "--list-clips") a.list_clips = true;
      else if (k == "--time") a.time = std::stof(next());
      else if (k == "--frame") a.frame = std::stof(next());
      else if (k == "--yaw") a.yaw = std::stof(next());
      else if (k == "--pitch") a.pitch = std::stof(next());
      else if (k == "--zoom") a.zoom = std::stof(next());
      else if (k == "--size") {
        const std::string v = next();
        const auto x = v.find('x');
        if (x == std::string::npos) {
          err = "--size wants WxH";
          return false;
        }
        a.width = std::stoi(v.substr(0, x));
        a.height = std::stoi(v.substr(x + 1));
      } else if (k == "--bg") {
        std::string v = next();
        if (v.starts_with("#")) v = v.substr(1);
        a.bg = 0xFF000000u | static_cast<std::uint32_t>(std::stoul(v, nullptr, 16));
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
  if (a.model.empty() == (a.avatar == 0)) {
    err = "give exactly one of --model or --avatar";
    return false;
  }
  if (a.width < 16 || a.height < 16) {
    err = "--size too small";
    return false;
  }
  return true;
}

// The model file: <game>\Models\<p>, <game>\<p>, an absolute path, or an archive entry.
bool read_model_file(const assets::Vfs& vfs, const std::string& p, std::vector<std::uint8_t>& out,
                     std::string& vpath, std::string& err) {
  const std::filesystem::path abs(text::utf8_to_wide(p));
  if (abs.is_absolute()) {
    FILE* f = _wfopen(abs.c_str(), L"rb");
    if (!f) {
      err = "cannot open " + p;
      return false;
    }
    std::fseek(f, 0, SEEK_END);
    out.resize(static_cast<std::size_t>(std::ftell(f)));
    std::fseek(f, 0, SEEK_SET);
    const bool ok = std::fread(out.data(), 1, out.size(), f) == out.size();
    std::fclose(f);
    vpath = p;
    return ok;
  }
  const std::string under_models = "Models/" + p;
  for (const std::string& cand : {under_models, p}) {
    std::string e;
    if (vfs.read(cand, out, e)) {
      vpath = cand;
      return true;
    }
  }
  err = "model not found: " + p;
  return false;
}

// What is on screen: one model or one avatar.
struct Scene {
  ID3D11Device* device = nullptr;
  assets::Vfs vfs;
  render::TextureCache textures;  // the global texture manager (declared before its users)
  data::ItemManager tables;
  objects::AvatarModelMng mng;
  objects::BaseAvatar avatar;
  std::shared_ptr<render::ModelResource> res;
  std::unique_ptr<render::ModelInstance> inst;
  bool is_avatar = false;
  bool long_model = false;  // longest along Z: look from the side
  std::vector<std::string> warnings;

  bool load(const Args& a, std::string& err) {
    const auto gd = config::resolve_game_dir(a.game_dir, paths::exe_dir());
    std::string merr;
    if (!vfs.mount(gd.path, merr)) {
      err = std::format("cannot mount the game folder {}: {}", text::wide_to_utf8(gd.path.wstring()), merr);
      return false;
    }
    if (a.avatar) {
      is_avatar = true;
      data::LoadLog log;
      if (!data::load_item_manager(vfs, tables, log)) {
        err = log.errors.empty() ? "FOB tables did not load" : log.errors.front();
        return false;
      }
      if (!mng.init(device, textures, vfs, tables, err)) return false;
      const std::string body = a.shop_body ? std::format("C{:02d}_0002.i3d", a.avatar) : std::string();
      if (!avatar.init(mng, a.avatar - 1, err, body)) return false;
      if (!avatar.wear_defaults(err)) return false;
      for (std::uint32_t key : a.equip) {
        const int idx = mng.find_item(key);
        if (idx < 0) {
          err = std::format("no ITEM with key {:06X}", key);
          return false;
        }
        const data::ItemRecord& item = tables.items.records[idx];
        if (!avatar.wear(item.category(), idx, err)) return false;
        std::printf("worn: %06X %s (%s)\n", key, item.name.c_str(), item.model.c_str());
      }
      avatar.set_fishing_mode(a.fishing);
      for (const auto& r : mng.loaded())
        for (const auto& w : r->warnings()) warnings.push_back(w);
      return true;
    }
    std::vector<std::uint8_t> bytes;
    std::string vpath;
    if (!read_model_file(vfs, a.model, bytes, vpath, err)) return false;
    auto model = std::make_shared<i3d::Model>();
    if (!i3d::parse_i3d(bytes, *model, err)) return false;
    res = std::make_shared<render::ModelResource>();
    if (!res->create(device, textures, model, vpath, err)) return false;
    warnings = res->warnings();
    inst = std::make_unique<render::ModelInstance>();
    if (!inst->create(device, res, err)) return false;
    float ext[3] = {0, 0, 0};
    render::Bounds b;
    inst->bounds(b);
    for (int i = 0; i < 3; ++i) ext[i] = b.max[i] - b.min[i];
    long_model = ext[2] > ext[0] && ext[2] > ext[1];
    return true;
  }

  void list_clips() const {
    if (is_avatar) {
      const auto& clips = avatar.body()->model().clips;
      for (std::size_t i = 0; i < objects::kAnimationNames.size(); ++i) {
        const int c = avatar.body()->model().find_clip(objects::kAnimationNames[i]);
        std::printf("%2zu %s %s\n", i, objects::kAnimationNames[i],
                    c < 0 ? "(no clip)" : std::format("frames {}..{}", clips[c].start_frame, clips[c].end_frame).c_str());
      }
      return;
    }
    const auto& clips = inst->model().clips;
    for (std::size_t i = 0; i < clips.size(); ++i)
      std::printf("%2zu %s frames %g..%g\n", i, clips[i].name.c_str(), clips[i].start_frame, clips[i].end_frame);
  }

  // Picks the clip: a number or a name. Returns false when it does not exist.
  bool select_clip(const std::string& clip, std::string& err) {
    if (is_avatar) {
      int idx = -1;
      if (!clip.empty() && std::isdigit(static_cast<unsigned char>(clip[0]))) idx = std::stoi(clip);
      else if (!clip.empty()) {
        for (std::size_t i = 0; i < objects::kAnimationNames.size(); ++i)
          if (_stricmp(objects::kAnimationNames[i], clip.c_str()) == 0) idx = static_cast<int>(i);
      } else idx = 0;
      if (!avatar.set_animation(idx, true)) {
        err = "the avatar has no animation " + clip;
        return false;
      }
      return true;
    }
    if (inst->model().clips.empty()) return true;  // static model
    bool ok;
    if (clip.empty()) ok = inst->set_animation_index(0, true);
    else if (std::isdigit(static_cast<unsigned char>(clip[0]))) ok = inst->set_animation_index(std::stoi(clip), true);
    else ok = inst->set_animation(clip, true);
    if (!ok) err = "no clip " + clip;
    return ok;
  }

  void bind_pose() {
    if (is_avatar) {
      avatar.apply_bind_pose();
    } else {
      inst->apply_bind_pose();
    }
  }

  void step(float seconds) {
    if (is_avatar) avatar.animate_seconds(seconds);
    else inst->advance_seconds(seconds);
  }

  void set_frame(float f) {
    if (is_avatar) {
      avatar.body()->set_frame(f);
      avatar.animate(0);  // places the attachments (no time passes)
    } else {
      inst->set_frame(f);
    }
  }

  render::Bounds bounds() const {
    if (is_avatar) return avatar.bounds();
    render::Bounds b;
    inst->bounds(b);
    return b;
  }

  void draw(render::FfpDevice& ffp) const {
    if (is_avatar) avatar.draw(ffp);
    else inst->draw(ffp);
  }
};

void render_frame(render::FfpDevice& ffp, const Scene& s, const Args& a, float yaw, float pitch,
                  float zoom, int w, int h) {
  using namespace render::d3d9;
  ffp.clear(clear::TARGET | clear::ZBUFFER, a.bg, 1.0f, 0);
  render::Matrix view, proj;
  render::frame_bounds(s.bounds(), yaw, pitch, static_cast<float>(w) / h, zoom, view, proj);
  ffp.set_transform(ts::VIEW, view);
  ffp.set_transform(ts::PROJECTION, proj);
  ffp.set_render_state(rs::ZENABLE, 1);
  ffp.set_render_state(rs::ZWRITEENABLE, 1);
  render::apply_scene_lighting(ffp, render::char_select_lighting());
  s.draw(ffp);
}

}  // namespace

int run_mpd_viewer(int argc, wchar_t** argv);  // mpd_view.cpp (U1)

int wmain(int argc, wchar_t** argv) {
  SDL_SetMainReady();
  if (fc::viewer::wants_map(argc, argv)) return fc::viewer::run_map(argc, argv);  // R3
  for (int i = 1; i < argc; ++i) {
    if (std::wstring_view(argv[i]) == L"--mpd") {
      const int rc = run_mpd_viewer(argc, argv);
      SDL_Quit();
      return rc;
    }
  }
  Args a;
  std::string err;
  if (!parse(argc, argv, a, err)) {
    if (err == "help") {
      std::fputs(kUsage, stdout);
      return kExitOk;
    }
    std::fprintf(stderr, "fc_viewer: %s\n%s", err.c_str(), kUsage);
    return kExitUsage;
  }

  // Device: offscreen for --shot / --list-clips, a window otherwise.
  const bool windowed = !a.shot && !a.list_clips;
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
  } else {
    if (!render::create_device(desc, device, context, err) ||
        !target.create(device.Get(), a.width, a.height, true, err)) {
      std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
      return kExitFail;
    }
  }
  render::FfpDevice ffp;
  if (!ffp.create(device.Get(), context.Get(), err)) {
    std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
    return kExitFail;
  }
  if (windowed) ffp.set_default_target(wdevice.back_buffer_rtv(), wdevice.depth_dsv(), a.width, a.height);
  else ffp.set_default_target(target.rtv(), target.dsv(), a.width, a.height);

  auto scene = std::make_unique<Scene>();
  scene->device = device.Get();
  if (!scene->load(a, err)) {
    std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
    return kExitFail;
  }
  for (const auto& w : scene->warnings) std::fprintf(stderr, "fc_viewer: warning: %s\n", w.c_str());
  if (a.list_clips) {
    scene->list_clips();
    return kExitOk;
  }
  if (!a.bind && !scene->select_clip(a.clip, err)) {
    std::fprintf(stderr, "fc_viewer: %s\n", err.c_str());
    return kExitFail;
  }
  float yaw = a.yaw.value_or(scene->long_model ? 90.0f : 0.0f);
  float pitch = a.pitch, zoom = a.zoom;

  auto pose = [&](float seconds) {
    if (a.bind) scene->bind_pose();
    else if (a.frame) scene->set_frame(*a.frame);
    else {
      scene->step(0);  // sample the start frame (attachments need a sampled pose)
      // Advance in game-sized steps (60 Hz) so looping and stopping behave as in the game.
      constexpr float kStep = 1.0f / 60.0f;
      float left = seconds;
      while (left > 1e-6f) {
        const float dt = left < kStep ? left : kStep;
        scene->step(dt);
        left -= dt;
      }
    }
  };

  if (!windowed) {
    pose(a.time);
    render_frame(ffp, *scene, a, yaw, pitch, zoom, a.width, a.height);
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
    // Coverage: share of pixels that differ from the clear colour (a quick sanity number).
    const std::uint8_t br = (a.bg >> 16) & 0xFF, bgc = (a.bg >> 8) & 0xFF, bb = a.bg & 0xFF;
    std::size_t covered = 0;
    for (std::size_t i = 0; i < img.rgba.size(); i += 4)
      covered += img.rgba[i] != br || img.rgba[i + 1] != bgc || img.rgba[i + 2] != bb;
    std::printf("shot %s %dx%d coverage %.1f%% draws %u\n", text::wide_to_utf8(a.shot->wstring()).c_str(),
                img.width, img.height, 100.0 * covered / (img.rgba.size() / 4), ffp.stats().draws);
    return scene->warnings.empty() ? kExitOk : kExitFail;
  }

  // Interactive loop.
  bool paused = false, dragging = false, quit = false;
  int clip_sel = 0;
  window.set_event_handler([&](const SDL_Event& ev) {
    switch (ev.type) {
      case SDL_EVENT_MOUSE_BUTTON_DOWN: dragging = true; break;
      case SDL_EVENT_MOUSE_BUTTON_UP: dragging = false; break;
      case SDL_EVENT_MOUSE_MOTION:
        if (dragging) {
          yaw -= ev.motion.xrel * 0.5f;
          pitch = std::clamp(pitch + ev.motion.yrel * 0.5f, -89.0f, 89.0f);
        }
        break;
      case SDL_EVENT_MOUSE_WHEEL: zoom = std::clamp(zoom * (ev.wheel.y > 0 ? 1.1f : 1 / 1.1f), 0.1f, 20.0f); break;
      case SDL_EVENT_KEY_DOWN:
        if (ev.key.key == SDLK_ESCAPE) quit = true;
        else if (ev.key.key == SDLK_SPACE) paused = !paused;
        else if (ev.key.key == SDLK_B) scene->bind_pose(), paused = true;
        else if (ev.key.key == SDLK_RIGHT || ev.key.key == SDLK_LEFT) {
          clip_sel += ev.key.key == SDLK_RIGHT ? 1 : -1;
          if (clip_sel < 0) clip_sel = 0;
          std::string e;
          if (scene->select_clip(std::to_string(clip_sel), e)) {
            std::printf("clip %d\n", clip_sel);
          } else {
            --clip_sel;
          }
          paused = false;
        } else if (ev.key.key == SDLK_UP || ev.key.key == SDLK_DOWN) {
          paused = true;
          scene->step(ev.key.key == SDLK_UP ? 1.0f / 30 : 0.0f);
        }
        break;
      default: break;
    }
  });
  pose(a.time);
  auto last = std::chrono::steady_clock::now();
  while (!quit && window.pump_events()) {
    const auto now = std::chrono::steady_clock::now();
    const float dt = std::chrono::duration<float>(now - last).count();
    last = now;
    if (!paused) scene->step(std::min(dt, 0.1f));
    render_frame(ffp, *scene, a, yaw, pitch, zoom, a.width, a.height);
    if (!wdevice.present(1, err)) break;
  }
  return kExitOk;
}
