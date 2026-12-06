// World-space EFFECT.FOB effects over the avatars (phase X1): the level-up burst, the tournament
// rank badges, the cooking and item buffs. FLSpriteEffect FL_SFX\FLSpriteEffect.cpp
// on its base FLEffectObject (ctor). The screen-space ones
// (FIGHTING, WIN, LOSE, COMBO ...) are G4b's fl_2dui/fight/sprite_effects.
//
// MainGame "play effect": EFFECT.FOB row `row` (copies the
//      0x4C-byte record; -> FLSpriteEffect; 2 -> an unused model effect, no
//      shipped row has it). A row already in a list: a new FLSpriteEffect cloned from it
//      active, owner, id, added
//      to the same list. A new row: Load(Effect.IGD, record) (failure:
//      line 0x92D), then (the I2E screen flag) picks the list: screen -> (G4b),
//      world -> (here).
// (MainGame update): every effect's Update; 0 -> deleted.
// Update: (the anchor, below; 0 only for an inactive effect). Frame timing: the
//      current frame lasts record ms (QPC; frame time here, A-X1-02); then the next frame;
//      past the last: id 0x1A holds the last frame; 0x21 plays effect 0x22; 0x22 calls the
//      tension HUD (fight effects, not world rows); the timers reset and a non-looping effect
//      returns 0. Then: the world quad = the frame's 4 corners and
//      per-corner UVs (grid mode is never set), position anchor.
// the anchor (matrix): owner -1 -> MainGame; else the avatar of the
//      list whose object id is the owner (none: keep the last anchor), and
//      unless: case 0 (every world row) = the avatar
//      world with y +, the world y of the node matrix the avatar's head
//      attachment rides on (x world). Here: the Dum_Hair node of
//      the current pose (A-X1-01).
// sorted pass: every world effect joins the faded objects and lamp glows, ordered
//      by the squared distance of its anchor to the eye, farthest first.
// Render (world branch): WORLD = the camera's view rotation inverted
//      (a billboard) with translation; LIGHTING 0, ALPHABLEND SRCALPHA / INVSRCALPHA,
//      TFACTOR = frame alpha << 24 | 0xFFFFFF, stage 0 alpha MODULATE(TFACTOR, TEXTURE),
//      ALPHATEST NOTEQUAL 0, FVF 0x102, DrawPrimitiveUP(TRIANGLESTRIP, 2) of corners TL, TR, BL,
//      BR; then texture NULL, LIGHTING 1, ALPHATEST 0, ALPHABLEND 0. (Z test and write stay on.)
#pragma once

#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

#include "engine/assets/i2e.h"
#include "engine/render/ffp_state.h"
#include "engine/render/texture.h"
#include "fl_objects/le3d_math.h"

struct ID3D11Device;

namespace fc::assets {
class Vfs;
}
namespace fc::data {
struct EffectTable;
}
namespace fc::render {
class FfpDevice;
}

namespace fc::sfx {

class WorldSpriteEffects {
 public:
  // Answers: the anchor point of `owner` (object id; -1 = MainGame), or
  // nullopt when no avatar has that id.
  using AnchorFn = std::function<std::optional<objects::Vec3>(std::int32_t owner)>;

  void init(ID3D11Device* device, const assets::Vfs* vfs, const data::EffectTable* table);

  enum class PlayResult { kStarted, kScreenSpace, kUnknownRow, kLoadFailed, kNotSprite };
  // for the world list. kScreenSpace: the row is a screen effect (G4b's list).
  PlayResult play(int row, std::int32_t owner, std::string* why = nullptr);
  // Is `row` a world-space sprite effect (loads it to find out)?
  bool is_world(int row);

  // loop (per effect).
  void update(float dt, const AnchorFn& anchor);

  struct Sorted {
    float dist_sq;
    int index;  // into the active list (draw_one)
  };
  // The effects for the sorted pass, with their squared distance to `eye`.
  void sorted(const objects::Vec3& eye, std::vector<Sorted>& out) const;
  // (world branch) for active effect `index`.
  void draw_one(render::FfpDevice& dev, int index, const render::Matrix& view) const;
  // All of them back to front (tools / tests).
  void draw_all(render::FfpDevice& dev, const objects::Vec3& eye, const render::Matrix& view) const;

  void clear() { active_.clear(); }
  std::size_t size() const { return active_.size(); }
  int started() const { return started_; }
  nlohmann::json json() const;

 private:
  struct Loaded {
    int row = -1;
    std::string file;
    assets::I2eFile i2e;
    render::Texture texture;
    bool texture_ok = false;
    bool valid = false;
  };
  struct Active {
    const Loaded* fx = nullptr;
    std::int32_t owner = -1;
    int frame = 0;
    float t = -1.0f;          // frame timer; < 0: not timing
    objects::Vec3 pos;
    bool anchored = false;
  };
  const Loaded* load(int row, std::string* why);

  ID3D11Device* device_ = nullptr;
  const assets::Vfs* vfs_ = nullptr;
  const data::EffectTable* table_ = nullptr;
  std::map<int, std::unique_ptr<Loaded>> cache_;
  std::vector<Active> active_;
  int started_ = 0;
};

}  // namespace fc::sfx
