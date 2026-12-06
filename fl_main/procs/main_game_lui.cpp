#include "fl_main/procs/main_game_lui.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "engine/core/log.h"
#include "fl_2dui/ui_root.h"
#include "fl_main/client_session.h"
#include "fl_main/load_map.h"
#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/cook_handlers.h"
#include "fl_network/handlers/quest_handlers.h"
#include "fl_objects/fishing/fishing_core.h"
#include "fl_objects/my_avatar.h"
#include "fl_objects/world_scene.h"

namespace fc {

namespace ob = fc::objects;
namespace fa = fc::assets;

namespace {

constexpr float kTalkRangeSq = 16.0f;               // squared distance < 16.0
constexpr std::uint32_t kUiDurability = 0x2083801;  // FLCDurability (the repair NPC, G6)
constexpr std::uint32_t kUiKeepNet = 0x2082107;     // FlCInvenFishNetPannel

// (ray against the world box): the slab test, both directions.
bool ray_box(const ob::Ray& ray, const render::Bounds& b) {
  if (b.empty()) return false;
  const float o[3] = {ray.origin.x, ray.origin.y, ray.origin.z};
  const float d[3] = {ray.dir.x, ray.dir.y, ray.dir.z};
  float t0 = -1e30f, t1 = 1e30f;
  for (int i = 0; i < 3; ++i) {
    if (std::fabs(d[i]) < 1e-12f) {
      if (o[i] < b.min[i] || o[i] > b.max[i]) return false;
      continue;
    }
    float a = (b.min[i] - o[i]) / d[i], c = (b.max[i] - o[i]) / d[i];
    if (a > c) std::swap(a, c);
    t0 = std::max(t0, a);
    t1 = std::min(t1, c);
    if (t0 > t1) return false;
  }
  return t1 >= 0.0f;
}

// the sphere test, then the box.
bool hit(const ob::MapObject& o, const ob::Ray& ray) {
  if (!o.visible || !o.inst) return false;
  if (ob::ray_sphere_test(o.centre, o.radius, ray) < 0.0f) return false;
  return ray_box(ray, o.bounds);
}

}  // namespace

MainGameLui::MainGameLui(const Env& env) : env_(env), rng_(env.seed) {}

int MainGameLui::npc_under(const ob::Ray& ray, int kind) const {
  if (!env_.map || !env_.world) return -1;
  const auto& objs = env_.world->objects().objects();
  for (int i : env_.map->npcs) {  // LeHMap (the visible NPCs, object order)
    if (i < 0 || i >= static_cast<int>(objs.size())) continue;
    if (static_cast<int>(env_.map->flm.objects[static_cast<std::size_t>(i)].npc_kind) != kind) continue;
    if (hit(objs[static_cast<std::size_t>(i)], ray)) return i;
  }
  return -1;
}

// The head after the chair test (no chair under the cursor).
int MainGameLui::hover(const ob::Ray& ray) {
  bait_hover_ = false;
  if (!env_.map || !env_.world) return 0;
  const auto& objs = env_.world->objects().objects();
  const int bait = env_.map->bait_name_object;
  int id = 0;
  if (bait >= 0 && bait < static_cast<int>(objs.size()) && hit(objs[static_cast<std::size_t>(bait)], ray)) {
    bait_hover_ = true;  // (the collection marker is not drawn, A-LUI-09)
    id = kCursorBait;
  } else {
    for (int i : env_.map->cook_tiles) {
      if (i >= 0 && i < static_cast<int>(objs.size()) && hit(objs[static_cast<std::size_t>(i)], ray)) {
        id = kCursorCook;
        break;
      }
    }
    if (id == 0 && npc_under(ray, 1) >= 0) id = kCursorQuest;
    if (id == 0 && npc_under(ray, 2) >= 0) id = kCursorRepair;
  }
  last_cursor_ = id;
  return id;
}

// the branches between the chair and the height-mesh tests.
MainGameLui::Pick MainGameLui::pick(const ob::Ray& ray) {
  if (!env_.avatar || !env_.session) return Pick::kNone;
  for (int kind : {1, 2}) {
    const int i = npc_under(ray, kind);
    if (i < 0) continue;
    const ob::MapObject& o = env_.world->objects().objects()[static_cast<std::size_t>(i)];
    const ob::Vec3 me = env_.avatar->position();
    const float dx = o.position.x - me.x, dy = o.position.y - me.y, dz = o.position.z - me.z;
    if (dx * dx + dy * dy + dz * dz >= kTalkRangeSq) {
      env_.avatar->set_ground_target(o.position);  // walk to the NPC
      last_pick_ = kind == 1 ? "quest npc (walk)" : "repair npc (walk)";
      return Pick::kWalk;
    }
    net::GameGlobals& g = env_.session->globals();
    if (kind == 1) {
      const int r = net::quest_talk(g, *env_.session);
      ++talks_;
      last_pick_ = std::format("quest npc (talk {})", r);
      log::linef("MainGame: quest NPC talk -> {}", r);
      // (r != 4: the NPC's talk clip; A-LUI-09)
    } else {
      last_pick_ = "repair npc";
      if (g.player.equipment[8].item_key != 0) env_.session->ui_broadcast(kUiDurability, 2, 0, 0);
    }
    return Pick::kHandled;
  }
  return Pick::kNone;
}

// tail: the click went through and the bait spot is hovered.
void MainGameLui::clicked(bool picked) {
  collect_click_ = picked && bait_hover_;
  if (collect_click_) last_pick_ = "bait spot";
}

bool MainGameLui::in_bait_box(float x, float z) const {
  if (!env_.map || !env_.world) return false;
  const int bait = env_.map->bait_name_object;
  const auto& objs = env_.world->objects().objects();
  if (bait < 0 || bait >= static_cast<int>(objs.size())) return false;
  const render::Bounds& b = objs[static_cast<std::size_t>(bait)].bounds;
  if (b.empty()) return false;
  // builds the quad (min x, min z) (min x, max z) (max x, max z) (max x, min z) from the
  // world box; on an axis-aligned quad is this inside test.
  return x >= b.min[0] && x <= b.max[0] && z >= b.min[2] && z <= b.max[2];
}

void MainGameLui::update(int fsm_before) {
  if (!env_.avatar || !env_.session) return;
  ob::MyAvatar& a = *env_.avatar;
  const int fsm = a.state();
  // (S0 update): the collection branch.
  if (collect_click_ && fsm == ob::MyAvatar::kStand && !a.seated() && !a.in_activity()) {
    collect_click_ = false;
    const ob::Vec3 p = a.position();
    if (in_bait_box(p.x, p.z)) {
      net::GameGlobals& g = env_.session->globals();
      if (const int text = net::bait_start_gate(g); text != 0) {
        env_.session->system_chat(text);  // GAMEIN 0x1C "Item has not been processed."
      } else {
        net::send_collect_bait_start(env_.session->net(), g, rng_.rand());
        ++collect_sent_;
        log::linef("MainGame: CollectBaitStartReq at ({:.2f}, {:.2f})", p.x, p.z);
      }
    } else {
      log::linef("MainGame: bait click outside the spot at ({:.2f}, {:.2f})", p.x, p.z);
    }
  }
  // case 0: a walk that stops in a cooking area after a cooking-tile click shows the
  // keep-net panel when it holds a fish.
  if (fsm_before == ob::MyAvatar::kWalk && fsm == ob::MyAvatar::kStand && a.cooking_area() && a.cooking_click()) {
    const net::GameGlobals& g = env_.session->globals();
    const bool fish = std::any_of(g.player.keep_net.begin(), g.player.keep_net.end(),
                                  [](const net::FishEntry& e) { return e.fish_id >= 0; });
    if (fish) {
      env_.session->ui_broadcast(kUiKeepNet, 2, 0, 0);
      ++keep_net_opens_;
    }
  }
}

// The bait / cooking handlers' avatar side (vcalls).
bool MainGameLui::cook_event(net::CookEvent ev, std::int32_t object_id, std::int32_t value) {
  if (!env_.session || !env_.avatar || !env_.core) return false;
  net::GameGlobals& g = env_.session->globals();
  if (object_id != g.my_object_id) return false;  // other avatars: L6
  switch (ev) {
    case net::CookEvent::kBaitStart:
      bait_a_ = static_cast<int>(static_cast<std::uint32_t>(g.cook.bait_time) ^ static_cast<std::uint32_t>(value));
      env_.avatar->start_activity(fishing::kCollectBait, bait_a_, 0);
      break;
    case net::CookEvent::kBaitResult:
      env_.core->set_activity_value(bait_a_, value);
      break;
    case net::CookEvent::kCookStart:
      if (value >= 0) cook_kind_ = value;
      env_.avatar->start_activity(fishing::kState11, cook_kind_, 0);
      break;
    case net::CookEvent::kCookFinish:
      cook_kind_ = value;
      env_.core->set_activity_value(cook_kind_, 1);
      break;
    default: break;
  }
  return true;
}

void MainGameLui::bait_progress(int& done, int& total) const {
  done = total = 0;
  if (!env_.core || env_.core->state() != fishing::kCollectBait) return;
  total = 4;
  done = std::clamp(4 - env_.core->activity_count(), 0, 4);
  if (env_.core->anim() >= 0x2B) done = 4;  // BC003.. after the last loop
}

nlohmann::json MainGameLui::json() const {
  return {{"bait_hover", bait_hover_},  {"collect_click", collect_click_}, {"collect_sent", collect_sent_},
          {"talks", talks_},            {"keep_net_opens", keep_net_opens_}, {"cursor", last_cursor_},
          {"last_pick", last_pick_},    {"activity", env_.avatar && env_.avatar->in_activity()},
          {"bait_a", bait_a_},          {"cook_kind", cook_kind_}};
}

namespace {
int target_object(const fl_main::LoadedMap& map, int target) {
  auto npc = [&](int kind) {
    for (int i : map.npcs) {
      if (static_cast<int>(map.flm.objects[static_cast<std::size_t>(i)].npc_kind) == kind) return i;
    }
    return -1;
  };
  if (target == 1000) return npc(1);
  if (target == 1001) return npc(2);
  if (target == 1002) return map.bait_name_object;
  const int k = target - 1100;
  if (k >= 0 && k < static_cast<int>(map.cook_tiles.size())) return map.cook_tiles[static_cast<std::size_t>(k)];
  return -1;
}
}  // namespace

bool MainGameLui::target_centre(int target, ob::Vec3& out) const {
  if (!env_.map || !env_.world) return false;
  const int i = target_object(*env_.map, target);
  const auto& objs = env_.world->objects().objects();
  if (i < 0 || i >= static_cast<int>(objs.size())) return false;
  out = objs[static_cast<std::size_t>(i)].centre;
  return true;
}

bool MainGameLui::target_hit(int target, const ob::Ray& ray) const {
  if (!env_.map || !env_.world) return false;
  const int i = target_object(*env_.map, target);
  if (i < 0) return false;
  if (target == 1000 || target == 1001) return npc_under(ray, target == 1000 ? 1 : 2) == i;
  const auto& objs = env_.world->objects().objects();
  if (target == 1002) return hit(objs[static_cast<std::size_t>(i)], ray);
  // cooking tile k: the hover order (the bait spot first) and this tile
  if (env_.map->bait_name_object >= 0 && hit(objs[static_cast<std::size_t>(env_.map->bait_name_object)], ray)) return false;
  return hit(objs[static_cast<std::size_t>(i)], ray);
}

}  // namespace fc
