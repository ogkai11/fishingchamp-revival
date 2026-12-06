#include "world/cooking.h"

#include <format>

#include "engine/core/log.h"
#include "world/bait_collection.h"

namespace fc::world {

namespace msg = fc::net::msg;

namespace {

template <class... Args>
void klog(std::format_string<Args...> fmt, Args&&... args) {
  fc::log::line("[world] " + std::format(fmt, std::forward<Args>(args)...));
}

constexpr std::uint8_t kKeepNetContainer = 3;  // StartCookingReq (pushes 3)

}  // namespace

std::uint32_t dish_of_fish(const CookRules& rules, std::uint32_t fish_id) {
  if (rules.dishes.empty()) return 0;
  return rules.dishes[static_cast<std::size_t>(fish_id % rules.dishes.size())];
}

CookingService::CookingService(const CookRules& rules, CookHost host, std::uint64_t seed)
    : rules_(rules), host_(std::move(host)), rng_(seed) {}

void CookingService::enter_zone(int map_index, std::int32_t object_id, std::optional<CookMap> map) {
  s_ = Session{};
  map_index_ = map_index;
  object_id_ = object_id;
  map_ = std::move(map);
}

void CookingService::leave_zone() {
  if (s_.active) klog("cooking dropped on leaving the zone (the fish was used at the start)");
  s_ = Session{};
  map_index_ = -1;
  map_.reset();
}

void CookingService::tick(double dt) {
  clock_ += dt;
  if (s_.active && clock_ - s_.started > rules_.max_seconds) {
    klog("cooking abandoned after {:.0f} s (A-L3-04); the fish is gone", rules_.max_seconds);
    s_ = Session{};
  }
}

void CookingService::refuse(const std::string& why) {
  last_refusal_ = why;
  klog("StartCooking refused: {}", why);
  msg::StartCookingReply r;  // status != 1 does nothing (one-byte failure reply)
  r.status = 0;
  send(r);
}

// StartCookingReq {f0 = 0, f1 = fish id, f2 = 3 (keep-net), f3 = keep-net slot}.
void CookingService::on_start(const msg::StartCookingReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (!rules_.enabled) return refuse("cooking disabled (rules)");
  if (c == nullptr || map_index_ < 0) return refuse("not in a zone");
  if (s_.active) return refuse("already cooking");
  if (const std::string b = host_.blocked ? host_.blocked() : std::string(); !b.empty()) return refuse(b);
  if (c->inventory.temp()) return refuse("a reward is still pending (GAMEIN 0x1C)");
  if (map_) {
    const auto p = host_.position();
    if (!map_->in_cooking_area(p[0], p[1])) {
      return refuse(std::format("position ({:.2f}, {:.2f}) is not in a cooking area (tile attribute {})", p[0], p[1],
                                map_->attribute_at(p[0], p[1])));
    }
  }
  if (m.f2 != kKeepNetContainer) return refuse(std::format("container {} is not the keep-net", m.f2));
  auto& net = c->inventory.keep_net();
  if (m.f3 >= net.size() || !net[m.f3]) return refuse(std::format("keep-net slot {} is empty", m.f3));
  if (net[m.f3]->fish_id != m.f1) {
    return refuse(std::format("keep-net slot {} holds fish {}, not {}", m.f3, net[m.f3]->fish_id, m.f1));
  }
  // The fish is used now: the client clears the slot on reply 1.
  const FishInstance fish = *net[m.f3];
  net[m.f3].reset();
  host_.save();
  s_.active = true;
  s_.fish_id = fish.fish_id;
  s_.length_cm = fish.length_cm;
  s_.kind = kind_override_ ? *kind_override_ : roll_weighted3(rules_.outcome_weights, rng_);
  do {
    s_.key = static_cast<std::uint32_t>(rng_.next_u64());
  } while (s_.key == 0);
  s_.started = clock_;
  last_refusal_.clear();
  msg::StartCookingReply r;
  r.status = 1;
  r.at_05 = static_cast<std::uint8_t>(s_.kind);
  r.at_08 = s_.key;
  send(r);
  msg::StartCookingNotify n;  // the cooking state of the avatar with this id
  n.f0 = object_id_;
  send(n);
  klog("cooking fish {} ({:.2f} cm) from keep-net slot {}: kind {}, key 0x{:08X}", fish.fish_id, fish.length_cm, m.f3,
       s_.kind, s_.key);
}

// FinishCookingReq {fish id ^ key}.
void CookingService::on_finish(const msg::FinishCookingReq& m) {
  if (!s_.active) {
    klog("FinishCooking without a cooking ignored");
    return;
  }
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  const double elapsed = clock_ - s_.started;
  const std::uint32_t expect = s_.fish_id ^ s_.key;
  const double min_s = rules_.min_seconds[static_cast<std::size_t>(s_.kind)];
  int kind = s_.kind;
  std::string why;
  if (static_cast<std::uint32_t>(m.f0) != expect) {
    why = std::format("wrong check value 0x{:08X} (expected 0x{:08X})", static_cast<std::uint32_t>(m.f0), expect);
  } else if (elapsed + 1e-9 < min_s) {
    why = std::format("too early ({:.2f} s < {:.2f} s)", elapsed, min_s);
  } else if (c == nullptr) {
    why = "no character";
  }
  if (!why.empty()) kind = 0;  // A-L3-09: a refused finish ends as a burnt dish
  const Session done = s_;
  s_ = Session{};
  msg::FinishCookingNotify n;  // kind 0..2 -> avatar
  n.f0 = static_cast<std::uint8_t>(kind);
  n.f1 = object_id_;
  send(n);
  last_kind_ = kind;
  if (!why.empty()) {
    last_refusal_ = why;
    klog("cooking failed: {}", why);
    return;
  }
  last_refusal_.clear();
  ++cooked_;
  const int count = rules_.dish_count[static_cast<std::size_t>(kind)];
  if (count <= 0) {
    klog("cooking after {:.2f} s: kind {} (burnt), no dish", elapsed, kind);
    return;
  }
  const std::uint32_t dish = dish_of_fish(rules_, done.fish_id);
  ItemInstance given;
  if (!give_temp_reward(*c, host_, dish, count, &given)) {
    klog("cooking: dish {:06x} x{} not given (temporary record busy or unknown item)", dish, count);
    return;
  }
  host_.save();
  klog("cooking after {:.2f} s: kind {}, dish {:06x} x{} (uid {}) -> temporary inventory", elapsed, kind, given.key,
       given.count, given.uid);
}

nlohmann::json CookingService::state_json() const {
  return nlohmann::json{{"active", s_.active},
                        {"fish_id", s_.fish_id},
                        {"kind", s_.kind},
                        {"key", s_.key},
                        {"elapsed", s_.active ? clock_ - s_.started : 0.0},
                        {"last_kind", last_kind_},
                        {"last_refusal", last_refusal_},
                        {"cooked", cooked_}};
}

}  // namespace fc::world
