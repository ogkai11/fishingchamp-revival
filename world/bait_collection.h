// Bait collection at a map's bait spot (phase L3), the server half.
//
//   CollectBaitStartReq {client time} -> CollectBaitStartNotify {object id, key}
//        (the client: idle state, avatar inside the bait spot box, no pending reward;
//         it stores timeGetTime() at avatar and sends it)
//   (the avatar plays BC001, then BC002 four times: 12.67 s)
//   CollectBaitFinishReq {time ^ key} -> CollectBaitFinishNotify {result, object id}
//        (case 0x2A sends ^ key)
//                                       -> CollectBaitFinishReply {uid, key, count, 8, 0}
//                                          when something was found (temporary
//                                          inventory + UI 0x2082104)
//
// Rules (docs/cooking_rules.md §2): in a zone, standing (not seated), nothing else running, no
// pending reward, the map has a bait spot and the player's last known position is inside its
// box (+ margin); Finish must carry time ^ key and come at least min_seconds after Start. The
// result (0 nothing / 1 found / 2 special) and the find are drawn from data/world_rules.json
// "cooking.bait" (A-L3-05/06).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "fl_network/generated/messages.h"
#include "world/cook_host.h"
#include "world/cook_rules.h"
#include "world/cooking_map.h"
#include "world/fishing_rules.h"

namespace fc::world {

// Draws an index 0..2 by the three weights (sum > 0).
int roll_weighted3(const std::array<int, 3>& weights, WorldRng& rng);
// Draws one item of a weighted list and its count (count_min..count_max); nullopt for an empty list.
std::optional<std::pair<std::uint32_t, int>> roll_item(const std::vector<WeightedItem>& items, WorldRng& rng);

class BaitCollectionService {
 public:
  BaitCollectionService(const BaitCollectRules& rules, CookHost host, std::uint64_t seed);

  // `map` = the zone's cook map (nullopt = no map data: no position check, A-L3-02).
  void enter_zone(int map_index, std::int32_t object_id, std::optional<CookMap> map);
  void leave_zone();
  void tick(double dt);

  void on_start(const net::msg::CollectBaitStartReq& m);
  void on_finish(const net::msg::CollectBaitFinishReq& m);

  bool busy() const { return s_.active; }
  // Last decision, for logs and tests: "" when accepted, else why it was refused.
  const std::string& last_refusal() const { return last_refusal_; }
  int last_result() const { return last_result_; }
  const std::optional<CookMap>& map() const { return map_; }
  nlohmann::json state_json() const;

 private:
  struct Session {
    bool active = false;
    std::int32_t client_time = 0;  // CollectBaitStartReq f0 (avatar)
    std::uint32_t key = 0;         // CollectBaitStartNotify f1 (avatar)
    double started = 0;            // service clock at Start
  };
  void refuse(const std::string& why);
  void send(const net::Message& m) const { host_.send(m); }

  const BaitCollectRules& rules_;
  CookHost host_;
  WorldRng rng_;
  std::optional<CookMap> map_;
  int map_index_ = -1;
  std::int32_t object_id_ = 0;
  double clock_ = 0;  // seconds of world ticks since construction
  Session s_;
  std::string last_refusal_;
  int last_result_ = -1;
  int collected_ = 0;
};

}  // namespace fc::world
