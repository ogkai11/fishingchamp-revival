// The effects of the zone in one place (phase X1): what MainGame (FLMainGameProc) owns or calls in
// FL_SFX, wired to the R3 world scene's passes. docs/effects.md has the whole picture.
//
//   FLTerrain before LeHMap avatar shadow texture -> terrain stage 1 shadow_texture.*
//   avatar loop (stage 1 per avatar)           lamp light projected on the avatars       street_lamp_fx.*
//   after the avatars, lamps on moths round the lamps street_lamp_fx.*
//   avatars' late pass fight sparks + FGTWAVE rings at the fish fish_fight_fx.*
//   cooker within 15 units, lamps irrelevant cooker smoke cooker_fx.*
//   back-to-front pass                         world EFFECT.FOB sprites (level up, rank)  sprite_effect.*
//   after the HUD snow (weather 4..6) snow.*
//   avatars' (line mode 1) rod trail (.ref) rod_trace.*
//
// Triggers: LevelUpNotify (rows 8, 9 on the object), ItemUseReply / the
// cooking (rows 0x13..0x16, 0x28..0x2A: ClientApp::avatar_motion), TMTRankNotify
// (rows 0..7, GameGlobals::tmt.effects), WeatherNotify (snow), the clock (lamps, shadow
// grey), the fishing core (the bite's size classes; S5 hooks the fish).
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "engine/render/ffp_state.h"
#include "fl_objects/le3d_math.h"
#include "fl_sfx/fish_fight_fx.h"

struct ID3D11Device;

namespace fc::assets {
class Vfs;
struct FlmMap;
}  // namespace fc::assets
namespace fc::data {
struct EffectTable;
}
namespace fc::render {
class FfpDevice;
class ModelInstance;
}  // namespace fc::render
namespace fc::objects {
class BaseAvatar;
class FLCamera;
class WorldScene;
}  // namespace fc::objects

namespace fc::sfx {

// case 0 (EFFECT, every world row): the avatar world's translation with
// y +, the world y of the node the head attachment rides; Dum_Hair of the
// current pose stands for that node (A-X1-01).
objects::Vec3 avatar_effect_anchor(const objects::BaseAvatar* body, const render::Matrix& world);

class WorldEffects {
 public:
  struct Env {
    ID3D11Device* device = nullptr;  // null: headless (logic only)
    const assets::Vfs* vfs = nullptr;
    const data::EffectTable* effects = nullptr;  // EFFECT.FOB
    const assets::FlmMap* map = nullptr;
    std::uint32_t wall_time = 0;  // time(NULL) stand-in of the init srand() calls
  };
  WorldEffects();
  ~WorldEffects();
  WorldEffects(const WorldEffects&) = delete;
  WorldEffects& operator=(const WorldEffects&) = delete;

  // MainGame Init: FLParticleData, the cookers, the street lamps
  // the shadow texture (FLTerrain), the FGTWAVE textures.
  bool create(const Env& env);
  const std::vector<std::string>& warnings() const;

  // ---- per frame (MainGame update)
  struct Frame {
    float dt = 0;
    float clock = 12;              // game hours
    bool lamps_on = false;         // LeHMap
    objects::Vec3 avatar;          // the local avatar's position
    bool seated = false;           // FLBaseAvatar
    int line_mode = 6;
    objects::Vec3 fish;            // FLFish (the cork while modes 0..2)
    bool fish_hooked = false;      // FLFish in its hooked state (at S5 .. S6; A-X1-03)
    int fish_id = -1;              // FLFish (at the bite)
    int fish_group = 0;
    int fish_rank = 0;
    const render::ModelInstance* rod_fl = nullptr;  // the animated FL rod (rod trace)
    std::uint32_t wall_time = 0;
    // the anchor of an effect owner (object id).
    std::function<std::optional<objects::Vec3>(std::int32_t)> anchor;
  };
  void update(const Frame& f);
  // The G4c seam (fish_fight_fx.h FightSource): when set, the fight sparks and rings come from
  // this source (G4c simulates them, exposed through FishingVisuals) and X1 only draws them;
  // FishFightFx's own FLFish port stops. Null = X1's own port (the default until G4c lands).
  void set_fight_source(std::function<FightSource()> source);
  // The rod of the local avatar changed (its .ref).
  void set_rod_model(const std::string& rod_model_path);

  // ---- the world scene's passes; `casters` draws the avatars into the shadow texture,
  // `view` = the camera view. Installs WorldScene hooks for one render() call.
  void install(objects::WorldScene& world, const objects::FLCamera& camera,
               std::function<void(render::FfpDevice&)> casters);
  void uninstall(objects::WorldScene& world);
  // Avatar lamp light (avatar loop) around one avatar's draw.
  bool begin_avatar(render::FfpDevice& dev, const objects::Vec3& pos);
  void end_avatar(render::FfpDevice& dev);
  // Avatars' late pass: the fish fight sparks and rings (seated only).
  void draw_late(render::FfpDevice& dev);
  // After the world: snow and the rod trail (line mode 1).
  void draw_overlay(render::FfpDevice& dev);

  // ---- triggers
  // (the world list; false for screen-space rows, G4b's).
  bool play_effect(int row, std::int32_t owner);
  // the level-up burst on an avatar (rows 8 and 9).
  void level_up(std::int32_t owner);
  // (types 4..6: snow on/off).
  void weather(int type, int value);
  // The bite's fish, or -1 when the hook is empty.
  void fish_hooked(int fish_id, int group, int rank);

  // Scenario / debug: "fx <verb> ..." (see docs/effects.md). False + error on a bad command.
  bool act(std::string_view args, std::string& error);
  nlohmann::json json() const;

  struct Impl;

 private:
  std::unique_ptr<Impl> d_;
};

}  // namespace fc::sfx
