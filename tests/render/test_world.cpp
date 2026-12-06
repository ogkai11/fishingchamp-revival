// R3 acceptance on WARP with the REAL maps (label "render"; fails, never skips, without the game).
//
//   render.world_maps        every shipped map (LoadMap index 0..10) from the map centre with
//                            FLCamera mode 0 at 12:00 and 22:00: the frame is not blank (luminance
//                            variance), nothing is missing (no "missing texture"/model warning),
//                            one instance per FLM object, and with culling off every instance is
//                            drawn. Images: build/win64/test_out/render/r3_map<nn>_<hhmm>.png
//   render.world_day_night   the clock drives the sky (SKY_02 at noon, SKY_04 + stars at 22:00),
//                            the sun colours (SUN.INF) and the street lamps (ground light + glows)
//   render.world_water_anim  the water frame advances after 230 - 20 * 10 = 30 ms
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <format>
#include <memory>
#include <string>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/render/model.h"
#include "fl_main/load_map.h"
#include "fl_objects/camera.h"
#include "fl_objects/world_scene.h"
#include "render_support.h"

using namespace fc;

namespace {

constexpr int kW = 512, kH = 384;

struct MapRig {
  fl_main::LoadedMap map;
  render::TextureCache textures;
  objects::WorldScene world;
};

assets::Vfs& game_vfs() {
  static assets::Vfs vfs;
  static bool mounted = false;
  if (!mounted) {
    std::string err;
    const auto gd = config::resolve_game_dir(std::nullopt, paths::exe_dir());
    INFO(err);
    REQUIRE(vfs.mount(gd.path, err));
    mounted = true;
  }
  return vfs;
}

std::unique_ptr<MapRig> load(test::WarpRig& rig, int index) {
  auto m = std::make_unique<MapRig>();
  std::string err;
  INFO(std::format("map {}", index));
  REQUIRE(fl_main::load_map(game_vfs(), index, m->map, err));
  objects::WorldSource src;
  src.flm = &m->map.flm;
  for (const auto& p : m->map.tile_textures) src.tile_packs.push_back(p.loaded ? &p.itf : nullptr);
  if (!m->map.water_textures.empty() && m->map.water_textures[0].loaded) src.water = &m->map.water_textures[0].itf;
  REQUIRE(m->world.create(rig.device.Get(), m->textures, game_vfs(), src, err));
  return m;
}

objects::Vec3 centre_target(const MapRig& m) {
  const auto& t = m.map.flm.terrain;
  objects::Vec3 p{static_cast<float>(t.grid_x) * t.scale * 0.5f, 0, static_cast<float>(t.grid_z) * t.scale * 0.5f};
  const auto ws = fl_main::walk_sample(m.map, p.x, p.y, p.z);
  if (ws.on_height_mesh || ws.tile >= 0) p.y = ws.y;
  return p;
}

double luminance_variance(const render::Image& img) {
  double s = 0, s2 = 0;
  const double n = static_cast<double>(img.width) * img.height;
  for (std::size_t i = 0; i < img.rgba.size(); i += 4) {
    const double l = 0.299 * img.rgba[i] + 0.587 * img.rgba[i + 1] + 0.114 * img.rgba[i + 2];
    s += l;
    s2 += l * l;
  }
  const double mean = s / n;
  return s2 / n - mean * mean;
}

}  // namespace

TEST_CASE("render.world_maps", "[render]") {
  test::WarpRig rig;
  rig.init(kW, kH);
  int total_objects = 0;
  for (int index = 0; index < assets::kMapCount; ++index) {
    auto m = load(rig, index);
    INFO(m->map.file_name);
    const auto warnings = m->world.warnings();
    for (const auto& w : warnings) UNSCOPED_INFO(w);
    CHECK(warnings.empty());  // no missing texture / model / file
    const int objects = static_cast<int>(m->map.flm.objects.size());
    total_objects += objects;
    const objects::Vec3 target = centre_target(*m);
    objects::FLCamera cam;
    cam.set_aspect(static_cast<float>(kH) / kW);
    cam.set_mode(0);
    cam.update(target);
    for (const auto& [hour, tag] : {std::pair{12, "1200"}, std::pair{22, "2200"}}) {
      m->world.set_clock(hour, 0);
      for (int f = 0; f < 2; ++f) {
        m->world.update(1.0f / 60);
        m->world.render(rig.ffp, cam, target, static_cast<std::uint64_t>(f) * 17, 1.0f / 60);
      }
      INFO(rig.ffp.last_error());
      CHECK(rig.ffp.last_error().empty());
      const render::Image img = rig.read();
      test::save_png(img, std::format("r3_map{:02d}_{}", index, tag));
      const auto& s = m->world.stats();
      INFO(std::format("tiles {} objects {}/{} variance {:.1f}", s.visible_tiles, s.objects_drawn, s.objects_total,
                       luminance_variance(img)));
      CHECK(s.visible_tiles > 0);
      CHECK(s.objects_total == objects);            // one instance per FLM object (A4b count)
      CHECK(luminance_variance(img) > 25.0);        // not blank
    }
    // Culling off: every instance is drawn.
    m->world.render(rig.ffp, cam, target, 100, 1.0f / 60, false);
    CHECK(m->world.stats().objects_drawn == objects);
    CHECK(m->world.stats().visible_tiles == m->map.flm.terrain.tile_count());
  }
  CHECK(total_objects == 5564);  // docs/formats/flm.md §5 totals
}

TEST_CASE("render.world_day_night", "[render]") {
  test::WarpRig rig;
  rig.init(kW, kH);
  auto m = load(rig, 6);  // Forest: 3 lamps
  objects::FLCamera cam;
  cam.set_aspect(static_cast<float>(kH) / kW);
  cam.update({22.0f, -2.0f, 33.0f});  // in front of the lamp at (22, 40)

  m->world.set_clock(12, 0);
  CHECK(m->world.sky().sky_index() == 2);  // SKY_02 at 07..19 h
  CHECK(m->world.sky().star_mode() == 0);
  CHECK_FALSE(m->world.lamps_on());
  CHECK(m->world.sun().ambient_argb() == 0x00B2B2B2);  // SUN.INF 12:00 ambient 0.7
  m->world.render(rig.ffp, cam, cam.target(), 0, 1.0f / 60);
  CHECK(m->world.stats().lit_tiles == 0);
  CHECK(m->world.stats().lamp_glows == 0);
  const double noon = luminance_variance(rig.read());

  // A fresh scene at 22:00 (the first clock call picks the sky, as at MainGame start).
  auto n = load(rig, 6);
  n->world.set_clock(22, 0);
  CHECK(n->world.sky().sky_index() == 4);
  CHECK(n->world.sky().star_mode() == 2);
  CHECK(n->world.lamps_on());
  CHECK(n->world.lightmap_index() == 4);
  n->world.render(rig.ffp, cam, cam.target(), 0, 1.0f / 60);
  CHECK(n->world.stats().lit_tiles > 0);    // LIGHTMAP004 on the lamp's tiles
  CHECK(n->world.stats().lamp_glows == 1);  // LUMINANTBULB at the visible lamp
  const render::Image night = rig.read();
  test::save_png(night, "r3_forest_lamp_2200");
  CHECK(luminance_variance(night) > 25.0);
  CHECK(noon > 25.0);

  // Lamp schedule and light-map index.
  CHECK(objects::lamp_lightmap_index(20.6f) == 0);
  CHECK(objects::lamp_lightmap_index(21.1f) == 2);
  CHECK(objects::lamp_lightmap_index(2.0f) == 4);
  CHECK(objects::lamp_lightmap_index(5.3f) == 5);
  CHECK(objects::lamp_lightmap_index(6.1f) == 8);
  CHECK(objects::lamp_lightmap_index(12.0f) == -1);
  CHECK(objects::lamps_on(6.14f));
  CHECK_FALSE(objects::lamps_on(6.15f));
  CHECK(objects::lamps_on(20.5f));

  // A transition: at 19:00 SKY_03 fades in over SKY_02 (+2 alpha per second, 128 s).
  auto d = load(rig, 6);
  d->world.set_clock(18, 59);
  CHECK(d->world.sky().sky_index() == 2);
  d->world.set_clock(19, 0);
  CHECK(d->world.sky().fading());
  for (int i = 0; i < 130; ++i) d->world.update(1.01f);
  CHECK_FALSE(d->world.sky().fading());
  CHECK(d->world.sky().sky_index() == 3);
}

TEST_CASE("render.world_water_anim", "[render]") {
  test::WarpRig rig;
  rig.init(kW, kH);
  auto m = load(rig, 6);
  CHECK(m->world.terrain().water_delay_ms() == 30);  // dd80 = 10 -> 230 - 200
  objects::FLCamera cam;
  cam.set_aspect(static_cast<float>(kH) / kW);
  m->world.set_clock(12, 0);
  cam.update(centre_target(*m));
  m->world.render(rig.ffp, cam, cam.target(), 31, 0.016f);
  const int f1 = m->world.terrain().water_frame();
  m->world.render(rig.ffp, cam, cam.target(), 40, 0.016f);  // 9 ms later: same frame
  CHECK(m->world.terrain().water_frame() == f1);
  m->world.render(rig.ffp, cam, cam.target(), 80, 0.016f);  // 49 ms later: next frame
  CHECK(m->world.terrain().water_frame() == (f1 + 1) % 12);
  CHECK(m->world.stats().water_quads > 0);
}
