#include "fl_objects/world_scene.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "engine/core/log.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "fl_objects/scene_texture.h"

namespace fc::objects {
namespace {

using namespace render::d3d9;
constexpr float kCookerRangeSq = 225.0f;  // (15 units)
constexpr float kGlowRangeSq = 6400.0f;   // (80 units)
constexpr std::uint32_t kFogColor = 0x00E3DDDD;

struct GlowVertex {  // FVF 0x102
  float x, y, z, u, v;
};
// a 2.4 x 2.4 quad facing -Z.
constexpr GlowVertex kGlow[4] = {
    {-1.2f, -1.2f, 0, 0, 1}, {-1.2f, 1.2f, 0, 0, 0}, {1.2f, -1.2f, 0, 1, 1}, {1.2f, 1.2f, 0, 1, 0}};

}  // namespace

bool WorldScene::create(ID3D11Device* device, render::TextureCache& cache, const assets::Vfs& vfs,
                        const WorldSource& src, std::string& error) {
  flm_ = src.flm;
  // MainGame init: sun, then LoadMap (terrain, objects, lamps), then the
  // terrain's Misc.IGD resources (LeSkyBox), then.
  if (!sun_.init(vfs, error)) {
    fc::log::line(error);
    return false;
  }
  Terrain::Source ts;
  ts.terrain = &src.flm->terrain;
  ts.lights = &src.flm->lights;
  ts.tile_packs = src.tile_packs;
  ts.water = src.water;
  if (!terrain_.create(device, ts, error)) return false;
  if (!objects_.create(device, cache, vfs, *src.flm, error)) return false;
  // FLStreetLamp (Effect.IGD): LIGHTMAP000..008.TGA + LUMINANTBULB.TGA.
  std::string e;
  for (int i = 0; i < 9; ++i) {
    const std::string name = std::format("LIGHTMAP{:03d}.TGA", i);
    if (!load_archive_texture(device, vfs, assets::ArchiveId::Effect, name, TexLoad::OneLevel, lightmaps_[i], e)) {
      fc::log::linef("{} - Load LightMap Texture FAILED!", name);
      warnings_.push_back("missing texture " + e);
    }
  }
  if (!load_archive_texture(device, vfs, assets::ArchiveId::Effect, "LUMINANTBULB.TGA", TexLoad::OneLevel, bulb_, e)) {
    warnings_.push_back("missing texture " + e);
  }
  if (!glow_vb_.create(device, sizeof(kGlow), kGlow, e)) {
    error = "lamp glow buffer: " + e;
    return false;
  }
  if (!sky_.create(device, vfs, error)) return false;
  sky_.request_reset();
  // Light 1: the cooker light, disabled.
  cooker_light_.type = light::POINT;
  cooker_light_.diffuse = {1, 1, 1, 0};
  cooker_light_.specular = {1, 1, 1, 0};
  cooker_light_.ambient = {0.95f, 0.05f, 0.15f, 0};
  cooker_light_.range = 3.0f;
  cooker_light_.attenuation0 = 0.0f;
  cooker_light_.attenuation1 = 1.0f;
  cooker_light_.attenuation2 = 0.3f;
  // The clock starts at 00:00 (sun only); the first set_clock() call picks the sky.
  clock_ = 0;
  lamps_on_ = objects::lamps_on(clock_);
  lightmap_ = lamps_on_ ? lamp_lightmap_index(clock_) : -1;
  sun_.set_time(clock_);
  return true;
}

std::vector<std::string> WorldScene::warnings() const {
  std::vector<std::string> w = warnings_;
  for (const auto& s : terrain_.warnings()) w.push_back(s);
  for (const auto& s : objects_.warnings()) w.push_back(s);
  for (const auto& s : sky_.warnings()) w.push_back(s);
  return w;
}

void WorldScene::set_clock(int hour, int minute) {
  clock_ = clock_hours(hour, minute);
  lamps_on_ = objects::lamps_on(clock_);
  lightmap_ = lamps_on_ ? lamp_lightmap_index(clock_) : -1;
  sun_.set_time(clock_);
  // LeSkyBox
  std::string e;
  sky_.set_clock(hour, minute, e);
}

void WorldScene::update(float dt) {
  objects_.update(rng_);  // NPC clip loop
  sky_.update(dt);
}

void WorldScene::draw_lamp_glow(render::FfpDevice& dev, const assets::FlmLight& lamp, const Vec3& eye) const {
  const Vec3 pos{lamp.position.x, lamp.position.y, lamp.position.z};
  const Vec3 d = pos - eye;
  if (kGlowRangeSq < length_sq(d)) return;
  constexpr double kPi = 3.141592653589793, kHalfPi = 1.5707963267948966;
  double pitch = std::atan(static_cast<double>(d.y) / std::sqrt(static_cast<double>(d.z) * d.z + static_cast<double>(d.x) * d.x));
  pitch = d.z > 0.0f ? -pitch : kPi - pitch;
  double yaw = std::atan(static_cast<double>(d.z) / static_cast<double>(d.x));
  yaw = d.x > 0.0f ? kHalfPi - yaw : -yaw - kHalfPi;
  render::Matrix world = rotation_x(static_cast<float>(pitch)) * rotation_y(static_cast<float>(yaw));
  set_translation(world, pos);
  dev.set_render_state(rs::LIGHTING, 0);
  dev.set_render_state(rs::CULLMODE, cull::NONE);
  dev.set_render_state(rs::ALPHABLENDENABLE, 1);
  dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
  dev.set_render_state(rs::DESTBLEND, blend::ONE);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  dev.set_fvf(fvf::XYZ | fvf::TEX1);
  dev.set_texture(0, &bulb_);
  dev.set_stream_source(0, &glow_vb_, 0, sizeof(GlowVertex));
  dev.set_transform(ts::WORLD, world);
  dev.draw_primitive(pt::TRIANGLESTRIP, 0, 2);
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_render_state(rs::CULLMODE, cull::CCW);
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
}

void WorldScene::render(render::FfpDevice& dev, const FLCamera& camera, const Vec3& avatar,
                        std::uint64_t now_ms, float dt, bool cull) {
  stats_ = {};
  dev.reset_frame_stats();
  // Device defaults of the D3D application: Z on, linear filtering.
  dev.set_render_state(rs::ZENABLE, 1);
  dev.set_render_state(rs::ZWRITEENABLE, 1);
  for (std::uint32_t s = 0; s < 2; ++s) {
    dev.set_sampler_state(s, samp::MAGFILTER, texf::LINEAR);
    dev.set_sampler_state(s, samp::MINFILTER, texf::LINEAR);
  }
  dev.set_sampler_state(0, samp::MIPFILTER, texf::LINEAR);
  // Clear(TARGET | ZBUFFER, colour (black), 1.0).
  dev.clear(clear::TARGET | clear::ZBUFFER, 0x00000000, 1.0f, 0);
  // VIEW + PROJECTION; material; lights; ambient; stage 0.
  const render::Matrix view = camera.view();
  dev.set_transform(ts::VIEW, view);
  dev.set_transform(ts::PROJECTION, camera.projection());
  render::Material mat;  // ASSUMPTION A-R2-02: white
  mat.diffuse = {1, 1, 1, 1};
  mat.ambient = {1, 1, 1, 1};
  dev.set_material(mat);
  dev.set_light(0, sun_.light());
  dev.light_enable(0, true);
  dev.set_light(1, cooker_light_);
  dev.light_enable(1, cooker_light_on_);
  dev.set_render_state(rs::AMBIENT, sun_.ambient_argb());
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_texture_stage_state(0, tss::COLOROP, top::MODULATE);
  dev.set_texture_stage_state(0, tss::COLORARG1, ta::TEXTURE);
  dev.set_texture_stage_state(0, tss::COLORARG2, ta::CURRENT);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);

  // fog (weather 7).
  if (fog_) {
    dev.set_render_state(rs::FOGENABLE, 1);
    dev.set_render_state(rs::FOGCOLOR, kFogColor);
    dev.set_render_state(rs::FOGVERTEXMODE, fog::LINEAR);
    dev.set_render_state(rs::FOGSTART, render::float_bits(0.0f));
    dev.set_render_state(rs::FOGEND, render::float_bits(fog_end_));
  }
  // (X1 shadow texture), then
  if (before_terrain) before_terrain(dev);
  const auto frustum = camera.frustum();
  if (cull) terrain_.cull(frustum, camera.eye());
  else terrain_.cull_none();
  if (terrain_.visible_tile_count() > 0) {
    sky_.draw(dev, camera.eye());
    terrain_.draw_tiles(dev, lamps_on_);
    faded_.clear();
    objects_.draw(dev, frustum, camera.eye(), avatar, dt, cull, faded_);
    terrain_.draw_lamp_light(dev, lightmap_ >= 0 ? &lightmaps_[static_cast<std::size_t>(lightmap_)] : nullptr);
    dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  }
  // the avatars (G3; lamp moths: later phases)
  if (draw_avatars) {
    dev.set_transform(ts::WORLD, render::Matrix{});
    draw_avatars(dev);
    dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  }
  if (after_avatars) after_avatars(dev);  // X1: lamp moths
  terrain_.draw_water(dev, view, now_ms);
  if (fog_) dev.set_render_state(rs::FOGENABLE, 0);
  // after the fog goes off (and the particles, phase X1): the avatars'
  // (G4a: cast cursor, CKWAVE ring).
  if (draw_avatars_late) {
    dev.set_transform(ts::WORLD, render::Matrix{});
    draw_avatars_late(dev);
    dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  }

  // the cooker light.
  bool near_cooker = false;
  for (int ci : objects_.cookers()) {
    const MapObject& c = objects_.objects()[static_cast<std::size_t>(ci)];
    if (!c.visible) continue;
    if (!(length_sq(c.position - avatar) < kCookerRangeSq)) continue;
    if (cooker_light_armed_ && lamps_on_) {
      cooker_light_armed_ = false;
      cooker_light_on_ = true;
      cooker_light_.position[0] = c.position.x;
      cooker_light_.position[1] = c.position.y + 0.5f;
      cooker_light_.position[2] = c.position.z;
      dev.set_light(1, cooker_light_);
      dev.light_enable(1, true);
    }
    // WORLD = cooker matrix + cooker particles (X1)
    if (draw_cooker) {
      render::Matrix cw;
      if (c.inst) cw = c.inst->world();
      else set_translation(cw, c.position);
      draw_cooker(dev, cw);
    }
    near_cooker = true;
    break;
  }
  if (!near_cooker) {
    cooker_light_armed_ = true;
    if (cooker_light_on_) {
      dev.light_enable(1, false);
      cooker_light_on_ = false;
    }
  }

  // the back-to-front pass.
  struct Item {
    float dist_sq;
    const FadedObject* faded;
    const assets::FlmLight* lamp;
    const SortedExtra* extra = nullptr;
  };
  std::vector<Item> items;
  for (const FadedObject& f : faded_) items.push_back({f.distance_sq, &f, nullptr});
  std::vector<SortedExtra> extras;  // X1: the world effect list
  if (sorted_extra) sorted_extra(extras);
  if (lamps_on_) {
    for (int i = 0; i < static_cast<int>(flm_->lights.size()); ++i) {
      if (!terrain_.lamp_visible(i)) continue;
      const assets::FlmLight& L = flm_->lights[static_cast<std::size_t>(i)];
      const Vec3 p{L.position.x, L.position.y, L.position.z};
      items.push_back({length_sq(camera.eye() - p), nullptr, &L});
    }
  }
  for (const SortedExtra& e : extras) items.push_back({e.dist_sq, nullptr, nullptr, &e});
  std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.dist_sq > b.dist_sq; });
  for (const Item& it : items) {
    if (it.extra) {
      if (it.extra->draw) it.extra->draw(dev);
    } else if (it.faded) {
      MapObjects::draw_faded(dev, *it.faded);
      ++stats_.faded;
    } else {
      const std::uint32_t before = dev.stats().draws;
      draw_lamp_glow(dev, *it.lamp, camera.eye());
      if (dev.stats().draws != before) ++stats_.lamp_glows;
    }
  }

  stats_.visible_tiles = terrain_.visible_tile_count();
  stats_.lit_tiles = terrain_.lit_tile_count();
  stats_.water_quads = terrain_.water_quads_drawn();
  stats_.objects_total = objects_.instance_count();
  stats_.objects_drawn = objects_.drawn_count();
  stats_.groups_drawn = objects_.queued_groups();
  stats_.cooker_light = cooker_light_on_;
  stats_.draws = dev.stats().draws;
}

}  // namespace fc::objects
