#include "world/bait_collection.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "engine/core/log.h"

namespace fc::world {

namespace msg = fc::net::msg;

namespace {

template <class... Args>
void blog(std::format_string<Args...> fmt, Args&&... args) {
  fc::log::line("[world] " + std::format(fmt, std::forward<Args>(args)...));
}

}  // namespace

int roll_weighted3(const std::array<int, 3>& w, WorldRng& rng) {
  const int total = w[0] + w[1] + w[2];
  if (total <= 0) return 0;
  const int r = static_cast<int>(rng.next_u64() % static_cast<std::uint64_t>(total));
  if (r < w[0]) return 0;
  if (r < w[0] + w[1]) return 1;
  return 2;
}

std::optional<std::pair<std::uint32_t, int>> roll_item(const std::vector<WeightedItem>& items, WorldRng& rng) {
  int total = 0;
  for (const WeightedItem& i : items) total += i.weight;
  if (items.empty() || total <= 0) return std::nullopt;
  int r = static_cast<int>(rng.next_u64() % static_cast<std::uint64_t>(total));
  for (const WeightedItem& i : items) {
    if (r < i.weight) {
      const int span = i.count_max - i.count_min + 1;
      const int n = i.count_min + static_cast<int>(rng.next_u64() % static_cast<std::uint64_t>(span));
      return std::make_pair(i.key, n);
    }
    r -= i.weight;
  }
  return std::nullopt;
}

bool give_temp_reward(CharacterRecord& c, const CookHost& host, std::uint32_t key, int count, ItemInstance* given) {
  auto& slot = c.inventory.temp();
  if (slot) return false;
  ItemInstance it;
  if (const auto info = host.item ? host.item(key) : std::nullopt) {
    it.key = info->key;
    it.stats = info->stats;
    it.durability = info->category == kEquipRod ? info->durability : 0;  // like make_item
  } else if (host.item) {
    return false;  // an ITEM code the tables do not know
  } else {
    it.key = key;  // no tables (rule tests): the bare key
  }
  it.uid = host.next_uid();
  it.count = static_cast<std::uint8_t>(std::clamp(count, 1, 255));
  slot = it;
  if (given) *given = it;
  host.send(temp_reward_reply(&*slot, 0));
  return true;
}

BaitCollectionService::BaitCollectionService(const BaitCollectRules& rules, CookHost host, std::uint64_t seed)
    : rules_(rules), host_(std::move(host)), rng_(seed) {}

void BaitCollectionService::enter_zone(int map_index, std::int32_t object_id, std::optional<CookMap> map) {
  s_ = Session{};
  map_index_ = map_index;
  object_id_ = object_id;
  map_ = std::move(map);
}

void BaitCollectionService::leave_zone() {
  s_ = Session{};
  map_index_ = -1;
  map_.reset();
}

void BaitCollectionService::tick(double dt) {
  clock_ += dt;
  if (s_.active && clock_ - s_.started > rules_.max_seconds) {
    blog("bait collection abandoned after {:.0f} s (A-L3-04)", rules_.max_seconds);
    s_ = Session{};
  }
}

void BaitCollectionService::refuse(const std::string& why) {
  last_refusal_ = why;
  blog("CollectBaitStart refused: {}", why);
}

// CollectBaitStartReq {client time}. A refusal sends nothing: the client stays in its idle state
// (already cleared its request flag) and simply does not animate.
void BaitCollectionService::on_start(const msg::CollectBaitStartReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (!rules_.enabled) return refuse("bait collection disabled (rules)");
  if (c == nullptr || map_index_ < 0) return refuse("not in a zone");
  if (s_.active) return refuse("a collection is already running");
  if (const std::string b = host_.blocked ? host_.blocked() : std::string(); !b.empty()) return refuse(b);
  if (c->inventory.temp()) return refuse("a reward is still pending (GAMEIN 0x1C)");
  if (map_) {
    if (!map_->has_bait_spot) return refuse(std::format("map {} has no bait spot", map_index_));
    const auto p = host_.position();
    if (!map_->in_bait_spot(p[0], p[1], rules_.spot_margin)) {
      return refuse(std::format("position ({:.2f}, {:.2f}) is outside the bait spot ({:.2f}..{:.2f}, {:.2f}..{:.2f})",
                                p[0], p[1], map_->bait_min[0], map_->bait_max[0], map_->bait_min[2], map_->bait_max[2]));
    }
  }
  s_.active = true;
  s_.client_time = m.f0;
  do {
    s_.key = static_cast<std::uint32_t>(rng_.next_u64());
  } while (s_.key == 0);
  s_.started = clock_;
  last_refusal_.clear();
  msg::CollectBaitStartNotify n;  // avatar -> bait state
  n.f0 = object_id_;
  n.f1 = static_cast<std::int32_t>(s_.key);
  send(n);
  blog("bait collection started on map {} (client time {}, key 0x{:08X})", map_index_, m.f0, s_.key);
}

// CollectBaitFinishReq {time ^ key}. Always answered with CollectBaitFinishNotify while a
// collection runs, so the avatar leaves its bait state (case 0x2B waits for).
void BaitCollectionService::on_finish(const msg::CollectBaitFinishReq& m) {
  if (!s_.active) {
    blog("CollectBaitFinish without a collection ignored");
    return;
  }
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  const double elapsed = clock_ - s_.started;
  const std::uint32_t expect = static_cast<std::uint32_t>(s_.client_time) ^ s_.key;
  int result = 0;
  std::string why;
  if (static_cast<std::uint32_t>(m.f0) != expect) {
    why = std::format("wrong check value 0x{:08X} (expected 0x{:08X})", static_cast<std::uint32_t>(m.f0), expect);
  } else if (elapsed + 1e-9 < rules_.min_seconds) {
    why = std::format("too early ({:.2f} s < {:.2f} s)", elapsed, rules_.min_seconds);
  } else if (c == nullptr) {
    why = "no character";
  } else {
    result = roll_weighted3(rules_.result_weights, rng_);
  }
  std::optional<std::pair<std::uint32_t, int>> find;
  if (result == 1) find = roll_item(rules_.found, rng_);
  if (result == 2) find = roll_item(rules_.special, rng_);
  if (result != 0 && !find) result = 0;
  s_ = Session{};
  msg::CollectBaitFinishNotify n;
  n.f0 = static_cast<std::uint8_t>(result);
  n.f1 = object_id_;
  send(n);
  last_result_ = result;
  if (!why.empty()) {
    last_refusal_ = why;
    blog("bait collection failed: {}", why);
    return;
  }
  last_refusal_.clear();
  if (result == 0) {
    blog("bait collection after {:.2f} s: nothing found", elapsed);
    return;
  }
  ItemInstance given;
  if (!give_temp_reward(*c, host_, find->first, find->second, &given)) {
    blog("bait collection: reward {:06x} x{} not given (temporary record busy or unknown item)", find->first,
         find->second);
    return;
  }
  ++collected_;
  host_.save();
  blog("bait collection after {:.2f} s: result {}, {:06x} x{} (uid {}) -> temporary inventory", elapsed, result,
       given.key, given.count, given.uid);
}

nlohmann::json BaitCollectionService::state_json() const {
  return nlohmann::json{{"active", s_.active},
                        {"key", s_.key},
                        {"elapsed", s_.active ? clock_ - s_.started : 0.0},
                        {"last_result", last_result_},
                        {"last_refusal", last_refusal_},
                        {"collected", collected_},
                        {"has_bait_spot", map_ ? map_->has_bait_spot : false}};
}

}  // namespace fc::world
