// R2 acceptance on WARP with the REAL models (label "render"; fails, never skips, without the game).
//
//   render.models_fish        all 181 fish render with a centred silhouette covering 2%..80%
//   render.models_avatars     C01..C04 assemble with all 6 parts, each part visible on screen
//   render.models_textures    every material texture of every shipped model resolves
//   render.models_clip_timing a clip of frames 10..50 lasts 40/30 s at the game's 30 fps
//
// Images go to build/win64/test_out/render/r2_*.png for review.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "engine/assets/i3d.h"
#include "engine/assets/i3d_anim.h"
#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/model.h"
#include "fl_objects/avatar_model_mng.h"
#include "fl_data/item_manager.h"
#include "fl_objects/base_avatar.h"
#include "render_support.h"

using namespace fc;
using namespace fc::render;
using namespace fc::render::d3d9;
namespace i3d = fc::assets::i3d;

namespace {

constexpr std::uint32_t kClear = 0xFF404850;

std::filesystem::path game_dir() {
  return config::resolve_game_dir(std::nullopt, paths::exe_dir()).path;
}

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

std::vector<std::filesystem::path> models_below(const std::filesystem::path& dir) {
  std::vector<std::filesystem::path> out;
  for (const auto& e : std::filesystem::recursive_directory_iterator(dir)) {
    if (e.is_regular_file() && _wcsicmp(e.path().extension().c_str(), L".i3d") == 0) out.push_back(e.path());
  }
  std::sort(out.begin(), out.end());
  return out;
}

struct Coverage {
  double fraction = 0;  // covered pixels / all pixels
  double cx = 0, cy = 0;  // centroid of the covered pixels, 0..1
  std::size_t pixels = 0;
};

Coverage coverage(const Image& img, std::uint32_t clear_argb) {
  const std::uint8_t r = (clear_argb >> 16) & 0xFF, g = (clear_argb >> 8) & 0xFF, b = clear_argb & 0xFF;
  Coverage c;
  double sx = 0, sy = 0;
  for (int y = 0; y < img.height; ++y)
    for (int x = 0; x < img.width; ++x) {
      const auto* p = img.pixel(x, y);
      if (p[0] != r || p[1] != g || p[2] != b) {
        ++c.pixels;
        sx += x + 0.5;
        sy += y + 0.5;
      }
    }
  c.fraction = static_cast<double>(c.pixels) / (static_cast<double>(img.width) * img.height);
  if (c.pixels) {
    c.cx = sx / c.pixels / img.width;
    c.cy = sy / c.pixels / img.height;
  }
  return c;
}

std::size_t differing_pixels(const Image& a, const Image& b) {
  std::size_t n = 0;
  for (std::size_t i = 0; i < a.rgba.size(); i += 4)
    n += a.rgba[i] != b.rgba[i] || a.rgba[i + 1] != b.rgba[i + 1] || a.rgba[i + 2] != b.rgba[i + 2];
  return n;
}

// Clears, sets the camera on `bounds` and the character-select lighting.
void begin_frame(FfpDevice& dev, const Bounds& bounds, float yaw, int w, int h) {
  dev.clear(clear::TARGET | clear::ZBUFFER, kClear, 1.0f, 0);
  Matrix view, proj;
  frame_bounds(bounds, yaw, 10.0f, static_cast<float>(w) / h, 1.0f, view, proj);
  dev.set_transform(ts::VIEW, view);
  dev.set_transform(ts::PROJECTION, proj);
  apply_scene_lighting(dev, char_select_lighting());
}

// A grid of small images for review.
struct Sheet {
  int cell, cols, rows;
  Image img;
  Sheet(int cell_size, int columns, int count) : cell(cell_size), cols(columns), rows((count + columns - 1) / columns) {
    img.width = cell * cols;
    img.height = cell * rows;
    img.rgba.assign(static_cast<std::size_t>(img.width) * img.height * 4, 0);
  }
  void put(int index, const Image& src) {
    const int ox = (index % cols) * cell, oy = (index / cols) * cell;
    for (int y = 0; y < cell; ++y)
      for (int x = 0; x < cell; ++x) {
        const auto* s = src.pixel(x * src.width / cell, y * src.height / cell);
        std::copy(s, s + 4, img.pixel(ox + x, oy + y));
      }
  }
};

}  // namespace

TEST_CASE("render.models_fish", "[render]") {
  const auto dir = game_dir() / L"Models" / L"Fishes";
  REQUIRE(std::filesystem::is_directory(dir));
  const auto files = models_below(dir);
  REQUIRE(files.size() == 181);

  constexpr int kSize = 256;
  test::WarpRig rig;
  rig.init(kSize, kSize);
  Sheet sheet(96, 14, static_cast<int>(files.size()));
  double min_cov = 1, max_cov = 0;
  int index = 0;
  for (const auto& file : files) {
    const std::string rel = text::wide_to_utf8(file.lexically_relative(dir).generic_wstring());
    INFO(rel);
    auto model = std::make_shared<i3d::Model>();
    std::string err;
    REQUIRE(i3d::parse_i3d(read_file(file), *model, err));
    TextureCache cache;
    auto res = std::make_shared<ModelResource>();
    REQUIRE(res->create(rig.device.Get(), cache, model, rel, err));
    INFO("warnings: " << (res->warnings().empty() ? std::string() : res->warnings().front()));
    CHECK(res->warnings().empty());
    ModelInstance inst;
    REQUIRE(inst.create(rig.device.Get(), res, err));
    if (!model->clips.empty()) {
      REQUIRE(inst.set_animation_index(0, true));
      inst.advance(0);  // the clip's start frame, as the game shows it after SetAnimation
    }
    Bounds b;
    REQUIRE(inst.bounds(b));
    // Fixed camera rule: from the side (fish are long along Z), 10 degrees above, FOV pi/4, at the
    // distance where the model's bounding sphere fits (one fish is 0.1 units long, most 1.0).
    begin_frame(rig.ffp, b, 90.0f, kSize, kSize);
    inst.draw(rig.ffp);
    CHECK(rig.ffp.last_error().empty());
    const Image img = rig.read();
    const Coverage c = coverage(img, kClear);
    INFO(std::format("coverage {:.1f}% centroid ({:.2f}, {:.2f})", c.fraction * 100, c.cx, c.cy));
    CHECK(c.fraction >= 0.02);
    CHECK(c.fraction <= 0.80);
    CHECK(std::abs(c.cx - 0.5) < 0.2);
    CHECK(std::abs(c.cy - 0.5) < 0.2);
    min_cov = std::min(min_cov, c.fraction);
    max_cov = std::max(max_cov, c.fraction);
    sheet.put(index++, img);
  }
  test::save_png(sheet.img, "r2_fish_sheet");
  WARN(std::format("181 fish: coverage {:.1f}%..{:.1f}%", min_cov * 100, max_cov * 100));
}

namespace {

struct AvatarRig {
  test::WarpRig rig;
  assets::Vfs vfs;
  TextureCache textures;
  data::ItemManager tables;
  objects::AvatarModelMng mng;

  void init(int w, int h) {
    rig.init(w, h);
    std::string err;
    INFO(err);
    REQUIRE(vfs.mount(game_dir(), err));
    data::LoadLog log;
    REQUIRE(data::load_item_manager(vfs, tables, log));
    REQUIRE(mng.init(rig.device.Get(), textures, vfs, tables, err));
  }

  Image render(const objects::BaseAvatar& a, const Bounds& b, int w, int h) {
    begin_frame(rig.ffp, b, 0.0f, w, h);
    a.draw(rig.ffp);
    return rig.read();
  }
};

}  // namespace

TEST_CASE("render.models_avatars", "[render]") {
  constexpr int kW = 384, kH = 512;
  AvatarRig ar;
  ar.init(kW, kH);
  REQUIRE(ar.tables.characters.characters.size() >= 4);
  Sheet sheet(256, 4, 4);
  for (int ci = 0; ci < 4; ++ci) {
    INFO("character " << ar.tables.characters.characters[ci].code);
    objects::BaseAvatar avatar;
    std::string err;
    INFO(err);
    REQUIRE(avatar.init(ar.mng, ci, err));
    REQUIRE(avatar.wear_defaults(err));
    avatar.animate(0);  // FB000 at its start frame (SetAnimation(0, loop) in init)
    CHECK(ar.mng.tables().characters.characters[ci].code == std::format("C0{}", ci + 1));

    // The 6 parts: body (the body file still supplies the face), head (hair model), and the 4
    // clothing files whose mesh nodes replaced the body's.
    render::ModelInstance* body = avatar.body();
    REQUIRE(body != nullptr);
    REQUIRE(avatar.head() != nullptr);
    CHECK(body->count_meshes_from(&body->resource()) >= 1);
    for (int cat = objects::kCoat; cat <= objects::kShoes; ++cat) {
      INFO("category " << cat);
      REQUIRE(avatar.part_resource(cat) != nullptr);
      CHECK(body->count_meshes_from(avatar.part_resource(cat)) >= 1);
    }
    CHECK(body->meshes().size() == body->model().meshes.size());  // one for one replacement

    const Bounds b = avatar.bounds();
    const Image full = ar.render(avatar, b, kW, kH);
    CHECK(ar.rig.ffp.last_error().empty());
    const Coverage c = coverage(full, kClear);
    INFO(std::format("coverage {:.1f}%", c.fraction * 100));
    CHECK(c.fraction > 0.05);
    test::save_png(full, std::format("r2_avatar_c0{}", ci + 1));
    sheet.put(ci, full);

    // Each part is visible: hiding it changes the picture.
    struct Part {
      const char* name;
      const render::ModelResource* res;  // nullptr: the head model
    };
    const Part parts[] = {{"body/face", &body->resource()},
                          {"hair", nullptr},
                          {"coat", avatar.part_resource(objects::kCoat)},
                          {"pants", avatar.part_resource(objects::kPants)},
                          {"gloves", avatar.part_resource(objects::kGloves)},
                          {"shoes", avatar.part_resource(objects::kShoes)}};
    for (const Part& p : parts) {
      INFO("part " << p.name);
      if (p.res) body->set_resource_hidden(p.res, true);
      else avatar.head()->set_visible(false);
      const Image without = ar.render(avatar, b, kW, kH);
      if (p.res) body->set_resource_hidden(p.res, false);
      else avatar.head()->set_visible(true);
      CHECK(differing_pixels(full, without) > 100);
    }
  }
  test::save_png(sheet.img, "r2_avatars_sheet");

  // No missing textures in anything the manager loaded.
  for (const auto& r : ar.mng.loaded()) {
    INFO(r->name());
    for (const auto& w : r->warnings()) FAIL_CHECK(w);
  }
  // C02's coat is "KC_c02_c000.bmp": from it on, textures are colour keyed (see TextureCache).
  CHECK(ar.textures.color_key_mode());
}

TEST_CASE("render.models_avatar_equipment", "[render]") {
  constexpr int kW = 512, kH = 512;
  AvatarRig ar;
  ar.init(kW, kH);
  objects::BaseAvatar avatar;
  std::string err;
  INFO(err);
  REQUIRE(avatar.init(ar.mng, 0, err));
  REQUIRE(avatar.wear_defaults(err));
  // Basic Rod (rod in hand C01_FS001 + animated C01_FL001), Tin Robot bag, Sunglasses.
  for (std::uint32_t key : {0x080101u, 0x070101u, 0x060101u}) {
    const int idx = ar.mng.find_item(key);
    REQUIRE(idx >= 0);
    REQUIRE(avatar.wear(ar.tables.items.records[idx].category(), idx, err));
  }
  avatar.animate(0);
  REQUIRE(avatar.rod() != nullptr);
  REQUIRE(avatar.bag() != nullptr);
  REQUIRE(avatar.glasses() != nullptr);
  // The rod and the bag hang on the body's dummies: their world matrix is the dummy's node matrix.
  const auto& rod_dummy = avatar.body()->node_matrix(static_cast<std::uint32_t>(avatar.dummy(objects::BaseAvatar::kDumRod)));
  CHECK(avatar.rod()->world().m[3][0] == rod_dummy.m[3][0]);
  CHECK(avatar.rod()->world().m[3][1] == rod_dummy.m[3][1]);
  const Image img = ar.render(avatar, avatar.bounds(), kW, kH);
  test::save_png(img, "r2_avatar_c01_equipment");
  for (auto* m : {avatar.rod(), avatar.bag(), avatar.glasses()}) {
    m->set_visible(false);
    const Image without = ar.render(avatar, avatar.bounds(), kW, kH);
    m->set_visible(true);
    CHECK(differing_pixels(img, without) > 50);
  }
  // Fishing mode: the animated rod plays the body's clip through C01_FB000's clips.
  avatar.set_fishing_mode(true);
  REQUIRE(avatar.set_animation(8, false));  // PC001
  avatar.animate_seconds(1.0f);
  REQUIRE(avatar.rod() != nullptr);
  CHECK(avatar.rod()->clip() != nullptr);
  CHECK(avatar.rod()->clip_time().frame == avatar.body()->clip_time().frame);
  CHECK_FALSE(avatar.bag()->visible());
  test::save_png(ar.render(avatar, avatar.bounds(), kW, kH), "r2_avatar_c01_fishing");
  for (const auto& r : ar.mng.loaded())
    for (const auto& w : r->warnings()) FAIL_CHECK(w);
}

TEST_CASE("render.models_textures", "[render]") {
  // Every shipped model: all textures register, every material texture resolves (no "missing
  // texture"), and no texture needs the power-of-two resample.
  test::WarpRig rig;
  rig.init(16, 16);
  TextureCache cache;
  const auto root = game_dir() / L"Models";
  const auto files = models_below(root);
  REQUIRE(files.size() == 1276);
  std::size_t textures = 0, not_pow2 = 0;
  std::string odd;
  for (const auto& file : files) {
    const std::string rel = text::wide_to_utf8(file.lexically_relative(root).generic_wstring());
    INFO(rel);
    auto model = std::make_shared<i3d::Model>();
    std::string err;
    REQUIRE(i3d::parse_i3d(read_file(file), *model, err));
    for (const auto& t : model->textures) {
      ++textures;
      const auto pow2 = [](int v) { return v > 0 && (v & (v - 1)) == 0; };
      if (!pow2(t.image.width) || !pow2(t.image.height)) {
        ++not_pow2;
        odd += std::format(" {} {}x{} ({})", t.key, t.image.width, t.image.height, rel);
      }
    }
    ModelResource res;
    REQUIRE(res.create(rig.device.Get(), cache, model, rel, err));
    for (const auto& w : res.warnings()) FAIL_CHECK(w);
  }
  WARN(std::format("{} embedded textures, {} not a power of two:{}", textures, not_pow2, odd));
  CHECK(textures > 1000);
  // The few that are not are rounded up like D3DX_DEFAULT does (bilinear, ASSUMPTION A-R2-03).
  CHECK(not_pow2 <= 3);
}

TEST_CASE("render.models_clip_timing", "[render]") {
  // A hand-built model with one node and a clip of frames 10..50 (position keys 0 -> 40).
  auto model = std::make_shared<i3d::Model>();
  i3d::Node n;
  n.id = 0;
  n.parent = -1;
  n.name = "Bone01";
  n.quat = {0, 0, 0, 1};
  n.bind = assets::Mat4::identity();
  n.inv_bind = assets::Mat4::identity();
  model->nodes.push_back(n);
  i3d::Clip clip;
  clip.name = "TEST";
  clip.start_frame = 10;
  clip.end_frame = 50;
  i3d::Track tr;
  tr.node_id = 0;
  tr.has_pos = tr.has_rot = true;
  tr.pos = {{10, {0, 0, 0}}, {50, {40, 0, 0}}};
  tr.rot = {{10, {0, 0, 0, 1}}, {50, {0, 0, 0, 1}}};
  clip.tracks.push_back(tr);
  model->clips.push_back(clip);

  test::WarpRig rig;
  rig.init(16, 16);
  TextureCache cache;
  auto res = std::make_shared<ModelResource>();
  std::string err;
  REQUIRE(res->create(rig.device.Get(), cache, model, "timing", err));
  ModelInstance inst;
  REQUIRE(inst.create(rig.device.Get(), res, err));

  // Not looping: plays exactly (50 - 10) / 30 s, then stops on the end frame.
  REQUIRE(inst.set_animation("test", false));
  constexpr float kDt = 1.0f / 60.0f;  // a 60 Hz game frame
  int frames = 0;
  while (inst.clip_time().frame < 50.0f - 1e-3f && frames < 1000) {
    inst.advance_seconds(kDt);
    ++frames;
  }
  const float played = frames * kDt;
  INFO("played " << played << " s");
  CHECK(std::abs(played - 40.0f / 30.0f) <= kDt * 0.5f);  // 80 game frames at 60 Hz
  inst.advance_seconds(kDt);  // past the end: stops on the end frame
  CHECK_FALSE(inst.playing());
  CHECK(inst.clip_time().frame == 50.0f);
  CHECK(inst.node_matrix(0).m[3][0] == 40.0f);  // the last key

  // Halfway: frame 30 after 20/30 s, position 20.
  REQUIRE(inst.set_animation("TEST", false));
  inst.advance_seconds(20.0f / 30.0f);
  CHECK(std::abs(inst.clip_time().frame - 30.0f) < 1e-4f);
  CHECK(std::abs(inst.node_matrix(0).m[3][0] - 20.0f) < 1e-3f);

  // Looping: past the end it jumps back to the start frame (not modulo), and keeps playing.
  REQUIRE(inst.set_animation("TEST", true));
  inst.advance_seconds(39.0f / 30.0f);
  CHECK(std::abs(inst.clip_time().frame - 49.0f) < 1e-3f);
  inst.advance_seconds(5.0f / 30.0f);
  CHECK(inst.clip_time().frame == 10.0f);
  CHECK(inst.playing());

  // A real clip: C01 FM001 (frames 10..40) on the assembled avatar lasts 30 / 30 = 1 s.
  AvatarRig ar;
  ar.init(64, 64);
  objects::BaseAvatar avatar;
  INFO(err);
  REQUIRE(avatar.init(ar.mng, 0, err));
  REQUIRE(avatar.set_animation(1, false));  // FM001
  const i3d::Clip* fm = avatar.body()->clip();
  REQUIRE(fm != nullptr);
  CHECK(fm->start_frame == 10.0f);
  CHECK(fm->end_frame == 40.0f);
  // Time until the end frame is reached (the clip stops on the step after it passes the end).
  int steps = 0;
  while (avatar.body()->clip_time().frame < fm->end_frame - 1e-3f && steps < 1000) {
    avatar.body()->advance_seconds(kDt);
    ++steps;
  }
  CHECK(std::abs(steps * kDt - 1.0f) <= kDt * 0.5f);
  avatar.body()->advance_seconds(kDt);
  CHECK_FALSE(avatar.body()->playing());
}
