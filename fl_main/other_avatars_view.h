// The other avatars in the MainGame (phase L6c): one FLOtherAvatar object (fl_objects/
// other_avatar.*) with its model per record of net::OtherAvatars (the list the L6
// handlers fill), driven by the same handler calls, updated, animated and drawn every frame.
//
//   AddPCNotify      new object: model of the kind (avatar slot - 1) assembled like the local
//                    avatar (R2 BaseAvatar: body, defaults, equipment slots 1..13
//                    default hair when slot 1 is empty), float / bait (slots 11 / 10), position
//   DeleteObject     the object goes
//   the rest         the FLMoveFishingPacket virtual calls (see other_avatar.h)
//   FishUpNotify     the zone notice FlCFishRelayPannel (UI 0x2082131): the text goes into its
//                    edit box (control 1) before the handler shows the panel
// Per frame (MainGame Update, the avatar list): FSM tick, animate
// (dt * 30 frames), the rod line; the record's position is written back so
// that the handlers' distance tests see the live position, as in the
// original where handler and update share one object.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "engine/render/ffp_state.h"
#include "fl_main/name_tag.h"

namespace fc::render {
class FfpDevice;
class TextureCache;
}
namespace fc::assets {
class Vfs;
}
namespace fc::objects {
class AvatarModelMng;
}
namespace fc::net {
struct OtherAvatars;
struct OtherAvatar;
}  // namespace fc::net
namespace fc::ui {
class UiRoot;
}

namespace fc::fl_main {

struct LoadedMap;

class OtherAvatarsView {
 public:
  struct Env {
    render::FfpDevice* device = nullptr;      // null: headless (FSM only, no models)
    objects::AvatarModelMng* models = nullptr;
    render::TextureCache* textures = nullptr;  // the MainGame's (FishingVisuals' cursor model)
    const assets::Vfs* vfs = nullptr;          // CKWAVE textures (Effect.IGD)
    const LoadedMap* map = nullptr;
    net::OtherAvatars* others = nullptr;
    ui::UiRoot* ui = nullptr;
    // The chair object's world matrix of seat n (MainGame chair list); nullopt = none.
    std::function<std::optional<render::Matrix>(int seat)> chair;
    std::uint32_t seed = 1;
  };
  explicit OtherAvatarsView(Env env);
  ~OtherAvatarsView();
  OtherAvatarsView(const OtherAvatarsView&) = delete;
  OtherAvatarsView& operator=(const OtherAvatarsView&) = delete;

  // Installs the handler hook and the chair lookup, and adopts the records already in the list.
  void begin();
  void end();

  void update(float dt, float game_hour);
  void draw(render::FfpDevice& dev) const;       // the avatar pass (before the water)
  void draw_late(render::FfpDevice& dev) const;  // after the water (CKWAVE)
  void tags(std::vector<NameTagEntry>& out) const;
  // X1 (fl_sfx): the avatar models only (the shadow texture pass), each avatar's effect
  // anchor (by object id), and a hook around every avatar's draw (the lamp light of the
  // avatar loop: `before_draw` returns true when it set something for `after_draw`).
  void draw_bodies(render::FfpDevice& dev) const;
  std::optional<objects::Vec3> effect_anchor(std::int32_t object_id) const;
  std::function<bool(render::FfpDevice&, const objects::Vec3&)> before_draw;
  std::function<void(render::FfpDevice&)> after_draw;
  nlohmann::json json() const;  // "/avatar/others" probe
  std::size_t size() const { return objs_.size(); }

  struct Obj;

 private:
  void on_event(const net::OtherAvatar& a, std::uint16_t opcode, float px, float py, float pz, int value);
  Obj* create(const net::OtherAvatar& a);
  void adopt(const net::OtherAvatar& a);
  void fish_up(int notice);

  Env env_;
  std::map<std::int32_t, std::unique_ptr<Obj>> objs_;
  bool hooked_ = false;
  int fish_up_shown_ = 0;
  int lifts_ = 0;  // FIX3: other avatars that lifted a caught fish (state 8, FLFish state 2)
};

}  // namespace fc::fl_main
