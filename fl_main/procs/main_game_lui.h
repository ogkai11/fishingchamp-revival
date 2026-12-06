// The world-side picks and activities of the main game (phase LUI), split out of MainGameProc:
//
//   hover the head after the chair test: bait spot (FLApp
//             cursor 2), cooking tile (cursor 4), quest NPC
//             cursor 6, repair NPC (cursor 8)
//   pick the NPC branches of the click target search: within 4 units (squared
//             distance < 16) the quest NPC talks and the repair NPC opens the
//             durability window (0x2083801) when a rod is worn; farther away the avatar walks to
//             the NPC
//   clicked tail: a click while the bait spot is hovered sets
//   update S0's collection branch (inside the bait spot's quad, no pending reward ->
//             CollectBaitStartReq(rand())) and S1's stop in a cooking area after a cooking-tile
//             click (case 0: the keep-net panel 0x2082107)
//   cook_event the bait / cooking handlers (L3) into the fishing core's activity states:
//             CollectBaitStartNotify -> S10, CollectBaitFinishNotify -> its result,
//             StartCookingReply -> S11, FinishCookingNotify -> its kind
#pragma once

#include <cstdint>
#include <string>

#include <nlohmann/json.hpp>

#include "engine/core/msvc_rand.h"
#include "fl_objects/picking.h"

namespace fc {
class ClientSession;
namespace fl_main {
struct LoadedMap;
}
namespace objects {
class WorldScene;
class MyAvatar;
}  // namespace objects
namespace fishing {
class FishingCore;
}
namespace net {
enum class CookEvent;
}
namespace ui {
class UiRoot;
}

class MainGameLui {
 public:
  struct Env {
    ClientSession* session = nullptr;
    ui::UiRoot* ui = nullptr;
    const fl_main::LoadedMap* map = nullptr;
    const objects::WorldScene* world = nullptr;
    objects::MyAvatar* avatar = nullptr;
    fishing::FishingCore* core = nullptr;
    std::uint32_t seed = 1;
  };
  enum class Pick { kNone, kHandled, kWalk };
  // Cursor ids of FLMouse (CURSOR_%03d.BMP).
  static constexpr int kCursorBait = 2, kCursorCook = 4, kCursorQuest = 6, kCursorRepair = 8;

  explicit MainGameLui(const Env& env);

  int hover(const objects::Ray& ray);       // cursor id, 0 = nothing of these
  void clear_hover() { bait_hover_ = false; }
  Pick pick(const objects::Ray& ray);        // the NPC branches
  void clicked(bool picked);
  void update(int fsm_before);               // after the avatar's FSM tick
  bool cook_event(net::CookEvent ev, std::int32_t object_id, std::int32_t value);
  void bait_progress(int& done, int& total) const;
  nlohmann::json json() const;
  // Scenario `pick` targets (1000 quest NPC, 1001 repair NPC, 1002 bait spot, 1100 + k cooking
  // tile k): the object's bounding-sphere centre, and whether a ray resolves to it in the order
  // the picks run (hover for the bait spot / tiles, for the NPCs).
  bool target_centre(int target, objects::Vec3& out) const;
  bool target_hit(int target, const objects::Ray& ray) const;

 private:
  bool in_bait_box(float x, float z) const;
  int npc_under(const objects::Ray& ray, int kind) const;

  Env env_;
  MsvcRand rng_;          // the CRT rand() (A-LUI-05: seeded with --seed)
  bool bait_hover_ = false;   // FLApp
  bool collect_click_ = false;
  int bait_a_ = 0;        // S10's ^ (what CollectBaitFinishReq carries)
  int cook_kind_ = 0;     // S11's
  int talks_ = 0, collect_sent_ = 0, keep_net_opens_ = 0, last_cursor_ = 0;
  std::string last_pick_;
};

}  // namespace fc
