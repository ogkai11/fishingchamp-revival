// Cooking a keep-net fish (phase L3), the server half.
//
//   StartCookingReq {0, fish id, 3, keep-net slot} (fish id and slot
//        are the keep-net panel's selected entry, container 3 = keep-net)
//     -> StartCookingReply {1, kind, key} (avatar
//        cooking state; cooking frame; keep-net slot cleared)
//        or StartCookingReply {0}                        (refused: the client does nothing)
//     -> StartCookingNotify {object id} (the avatar's cooking state;
//        broadcast to the zone like CollectBaitStartNotify, harmless for the cook himself)
//   (the cooking frame's gauge runs to 65 / 95..99 / 100: net::CookingGauge, 8.4..15.8 s)
//   FinishCookingReq {fish id ^ key}
//     -> FinishCookingNotify {kind, object id}
//        the avatar plays CM003 then BC004/5/6 by kind
//     -> CollectBaitFinishReply {uid, dish, count, 8, 0} when the kind gives dishes (A-L3-08):
//        the dish waits in the temporary inventory like a collected bait.
//
// Rules (docs/cooking_rules.md §3): in a zone, standing, nothing else running, no pending
// reward, the player's last known position in a cooking area (tile attribute 401..499), the
// keep-net slot holds that fish. The fish leaves the keep-net at Start (the client clears the
// slot on reply 1). Kind, dish and timing from data/world_rules.json "cooking.cook".
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "fl_network/generated/messages.h"
#include "world/cook_host.h"
#include "world/cook_rules.h"
#include "world/cooking_map.h"
#include "world/fishing_rules.h"

namespace fc::world {

// The dish a fish becomes (A-L3-08): dishes[fish id % count].
std::uint32_t dish_of_fish(const CookRules& rules, std::uint32_t fish_id);

class CookingService {
 public:
  CookingService(const CookRules& rules, CookHost host, std::uint64_t seed);

  void enter_zone(int map_index, std::int32_t object_id, std::optional<CookMap> map);
  void leave_zone();
  void tick(double dt);

  void on_start(const net::msg::StartCookingReq& m);
  void on_finish(const net::msg::FinishCookingReq& m);

  bool busy() const { return s_.active; }
  const std::string& last_refusal() const { return last_refusal_; }
  int last_kind() const { return last_kind_; }
  // Forces the next outcome kind (tests); nullopt = draw it.
  void set_kind_override(std::optional<int> kind) { kind_override_ = kind; }
  nlohmann::json state_json() const;

 private:
  struct Session {
    bool active = false;
    std::uint32_t fish_id = 0;
    std::uint32_t key = 0;     // StartCookingReply +8 (avatar)
    int kind = 0;              // StartCookingReply +5 (avatar)
    float length_cm = 0.0f;
    double started = 0;
  };
  void refuse(const std::string& why);
  void send(const net::Message& m) const { host_.send(m); }

  const CookRules& rules_;
  CookHost host_;
  WorldRng rng_;
  std::optional<CookMap> map_;
  int map_index_ = -1;
  std::int32_t object_id_ = 0;
  double clock_ = 0;
  Session s_;
  std::optional<int> kind_override_;
  std::string last_refusal_;
  int last_kind_ = -1;
  int cooked_ = 0;
};

}  // namespace fc::world
