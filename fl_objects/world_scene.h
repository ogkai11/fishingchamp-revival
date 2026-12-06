// The main-game world at draw time (phase R3): terrain, water, sky and stars, placed objects and
// NPC models, sun light and the day/night clock, street-lamp light, cooker light, weather fog.
// One frame follows the original MainGame render after the per-frame scene state
//
//   scene state   material, light 0 (sun), light 1 (cooker), ambient, LIGHTING on, stage 0
//                 colour = TEXTURE * CURRENT, alpha = TEXTURE
//   fog weather 7 only: linear vertex fog 0 .. end, colour 0xE3DDDD
//   terrain FLTerrain -> LeHMap: cull, sky + stars, tiles, objects
//                 (render queue), street-lamp ground light
//   (avatars, lamp moths: later phases)
//   water (fogged)
//   cooker light  light 1 at the nearest visible cooker within 15 of the avatar, lamps on only
//   sorted pass faded tall objects + street-lamp glows (FLStreetLamp),
//                 farthest first, no fog
//
// The clock (LeSkyBox) drives the sun direction
// and colours, the lamps (on before 06:09 and from 20:30) and the sky.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "engine/assets/flm.h"
#include "engine/assets/itf.h"
#include "engine/assets/vfs.h"
#include "engine/core/msvc_rand.h"
#include "engine/render/model.h"
#include "engine/render/texture.h"
#include "fl_objects/camera.h"
#include "fl_objects/map_objects.h"
#include "fl_objects/sky.h"
#include "fl_objects/sun_light.h"
#include "fl_objects/terrain.h"

namespace fc::objects {

struct WorldSource {
  const assets::FlmMap* flm = nullptr;
  std::vector<const assets::ItfFile*> tile_packs;  // ITC order (nullptr = did not load)
  const assets::ItfFile* water = nullptr;           // first water body's frames
};

struct WorldStats {
  int visible_tiles = 0;
  int lit_tiles = 0;
  int water_quads = 0;
  int objects_total = 0;   // object instances created (== FLM objects when every model loads)
  int objects_drawn = 0;   // instances drawn this frame (queue + faded)
  int groups_drawn = 0;
  int faded = 0;
  int lamp_glows = 0;
  bool cooker_light = false;
  std::uint32_t draws = 0;  // FfpDevice draw calls this frame
};

class WorldScene {
 public:
  bool create(ID3D11Device* device, render::TextureCache& cache, const assets::Vfs& vfs,
              const WorldSource& src, std::string& error);

  // while in state 7: the game clock (hour 0..23, minute 0..59).
  void set_clock(int hour, int minute);
  // Weather 7: fog on with its end distance (470 when it starts, settles at 70).
  void set_fog(bool on, float end = 70.0f) {
    fog_ = on;
    fog_end_ = end;
  }
  // (the parts that belong to the world): NPC idle clips, sky update.
  void update(float dt);
  // One frame. `avatar` = the player position (camera target in tools). `cull` false draws
  // every tile and object (overview pictures, tests).
  void render(render::FfpDevice& dev, const FLCamera& camera, const Vec3& avatar,
              std::uint64_t now_ms, float dt, bool cull = true);

  // G3: the MainGame avatar pass (avatar per avatar), drawn after the
  // objects and before the water with the scene's lights and transforms set.
  std::function<void(render::FfpDevice&)> draw_avatars;
  // the avatars' second pass after the water: the cast cursor and the
  // CKWAVE ring (G4a). Called with WORLD = identity.
  std::function<void(render::FfpDevice&)> draw_avatars_late;

  // X1 (fl_sfx/world_effects.h): the effect passes.
  // FLTerrain (the avatar shadow texture) before LeHMap culls and draws.
  std::function<void(render::FfpDevice&)> before_terrain;
  // After the avatar pass, before the water: the street-lamp moths.
  std::function<void(render::FfpDevice&)> after_avatars;
  // the cooker smoke with WORLD = the cooker's matrix.
  std::function<void(render::FfpDevice&, const render::Matrix&)> draw_cooker;
  // more entries of the back-to-front pass (the world effect list).
  struct SortedExtra {
    float dist_sq = 0;
    std::function<void(render::FfpDevice&)> draw;
  };
  std::function<void(std::vector<SortedExtra>&)> sorted_extra;
  Terrain& terrain_mut() { return terrain_; }

  const WorldStats& stats() const { return stats_; }
  std::vector<std::string> warnings() const;
  const Terrain& terrain() const { return terrain_; }
  const render::Texture* water_texture() const { return terrain_.water_texture(); }
  const MapObjects& objects() const { return objects_; }
  const SkyBox& sky() const { return sky_; }
  const SunLight& sun() const { return sun_; }
  bool lamps_on() const { return lamps_on_; }
  int lightmap_index() const { return lightmap_; }
  float clock() const { return clock_; }

 private:
  void draw_lamp_glow(render::FfpDevice& dev, const assets::FlmLight& lamp, const Vec3& eye) const;

  const assets::FlmMap* flm_ = nullptr;
  Terrain terrain_;
  MapObjects objects_;
  SkyBox sky_;
  SunLight sun_;
  std::array<render::Texture, 9> lightmaps_;  // LIGHTMAP000..008.TGA (FLStreetLamp)
  render::Texture bulb_;                       // LUMINANTBULB.TGA (texture 9)
  render::VertexBuffer glow_vb_;
  MsvcRand rng_{1};
  bool lamps_on_ = false;
  int lightmap_ = -1;
  float clock_ = 0;
  bool fog_ = false;
  float fog_end_ = 470.0f;
  bool cooker_light_on_ = false;   // MainGame
  bool cooker_light_armed_ = true; // MainGame
  render::Light cooker_light_;
  std::vector<FadedObject> faded_;
  WorldStats stats_;
  std::vector<std::string> warnings_;
};

}  // namespace fc::objects
