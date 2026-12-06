// WorldService, phase L3: bait collection and cooking (world/bait_collection.*, world/cooking.*),
// and the temporary-inventory reward record.
// docs/cooking_rules.md documents the rules.
#include <format>

#include "engine/core/log.h"
#include "fl_data/game_data.h"
#include "fl_network/generated/messages.h"
#include "world/world_service.h"

namespace fc::world {

namespace msg = fc::net::msg;

namespace {

template <class... Args>
void wlogf(std::format_string<Args...> fmt, Args&&... args) {
  fc::log::line("[world] " + std::format(fmt, std::forward<Args>(args)...));
}

}  // namespace

void WorldService::create_cook_services() {
  auto host = [this](bool for_cooking) {
    CookHost h;
    h.character = [this] { return selected(); };
    h.send = [this](const net::Message& m) { send(game_conn_, m); };
    h.save = [this] { save(); };
    h.position = [this] { return player_position(); };
    h.blocked = [this, for_cooking]() -> std::string {
      if (fishing_->seat() >= 0) return std::format("seated on fishing seat {}", fishing_->seat());
      if (for_cooking && bait_ && bait_->busy()) return "collecting bait";
      if (!for_cooking && cooking_ && cooking_->busy()) return "cooking";
      return {};
    };
    if (config_.data) {
      h.item = [this](std::uint32_t key) { return item_info(config_.data->items.items, key); };
    }
    h.next_uid = [this] { return next_item_uid(); };
    return h;
  };
  // Separate generators so the fishing draws (W4 golden hash) are not disturbed.
  bait_ = std::make_unique<BaitCollectionService>(config_.rules.cooking.bait, host(false), config_.seed * 31 + 3);
  cooking_ = std::make_unique<CookingService>(config_.rules.cooking.cook, host(true), config_.seed * 31 + 4);
}

const std::optional<CookMap>& WorldService::cook_map(int map_index) {
  auto it = cook_map_cache_.find(map_index);
  if (it == cook_map_cache_.end()) {
    std::optional<CookMap> m;
    if (config_.cook_maps) m = config_.cook_maps(map_index);
    it = cook_map_cache_.emplace(map_index, std::move(m)).first;
    if (it->second) {
      const CookMap& cm = *it->second;
      wlogf("cooking map {}: bait spot {}, {} cooking area(s), {} cooker(s)", map_index,
            cm.has_bait_spot ? std::format("{} ({:.2f}..{:.2f}, {:.2f}..{:.2f})", cm.bait_model, cm.bait_min[0],
                                           cm.bait_max[0], cm.bait_min[2], cm.bait_max[2])
                             : std::string("none"),
            cm.cooking_area_points().size(), cm.cookers.size());
    }
  }
  return it->second;
}

void WorldService::register_cook_handlers() {
  using net::Connection;
  auto in_zone = [this](Connection& c) {
    if (&c != &game_conn_) {
      fc::log::line("[world] request on the wrong connection ignored");
      return false;
    }
    if (session_.in_zone) return true;
    fc::log::line("[world] bait/cooking request outside a zone ignored");
    return false;
  };
  packets_.replace_handler<msg::CollectBaitStartReq>([this, in_zone](Connection& c, msg::CollectBaitStartReq& m) {
    if (in_zone(c)) bait_->on_start(m);
  });
  packets_.replace_handler<msg::CollectBaitFinishReq>([this, in_zone](Connection& c, msg::CollectBaitFinishReq& m) {
    if (in_zone(c)) bait_->on_finish(m);
  });
  packets_.replace_handler<msg::StartCookingReq>([this, in_zone](Connection& c, msg::StartCookingReq& m) {
    if (in_zone(c)) cooking_->on_start(m);
  });
  packets_.replace_handler<msg::FinishCookingReq>([this, in_zone](Connection& c, msg::FinishCookingReq& m) {
    if (in_zone(c)) cooking_->on_finish(m);
  });
  // The player's position for the range checks comes from MoveCompleteReq, recorded by the
  // walking handlers in world_service.cpp (O1, A-O1-05; A-L3-01).
}

void WorldService::cook_enter_zone(const CharacterRecord& c) {
  const std::optional<CookMap>& m = cook_map(session_.map_index);
  bait_->enter_zone(session_.map_index, session_.object_id, m);
  cooking_->enter_zone(session_.map_index, session_.object_id, m);
  // A reward still in the temporary inventory (saved before a restart) is offered again the way
  // it first came: CollectBaitFinishReply puts it back into the client's record (A-L3-11).
  if (const auto& t = c.inventory.temp()) {
    send(game_conn_, temp_reward_reply(&*t, 0));
    wlogf("pending reward {:06x} x{} (uid {}) offered again", t->key, t->count, t->uid);
  }
}

void WorldService::cook_leave_zone() {
  if (bait_) bait_->leave_zone();
  if (cooking_) cooking_->leave_zone();
}

void WorldService::cook_tick(float dt) {
  bait_->tick(dt);
  cooking_->tick(dt);
}

nlohmann::json WorldService::cook_state_json() const {
  nlohmann::json j;
  j["bait"] = bait_->state_json();
  j["cook"] = cooking_->state_json();
  const CharacterRecord* c = selected();
  j["temp"] = c && c->inventory.temp() ? c->inventory.temp()->to_json() : nlohmann::json(nullptr);
  const auto& m = bait_->map();
  j["map"] = m ? m->to_json() : nlohmann::json(nullptr);
  return j;
}

}  // namespace fc::world
