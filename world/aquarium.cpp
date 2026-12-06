#include "world/aquarium.h"

#include <algorithm>
#include <cctype>
#include <format>

#include "engine/core/log.h"
#include "engine/core/text.h"
#include "fl_data/game_data.h"
#include "world/catch_map.h"
#include "world/inventory.h"

namespace fc::world {

namespace msg = fc::net::msg;
using nlohmann::json;

namespace {

void wlog(std::string_view text) { fc::log::line(std::string("[world] ") + std::string(text)); }

template <class... Args>
void wlogf(std::format_string<Args...> fmt, Args&&... args) {
  wlog(std::format(fmt, std::forward<Args>(args)...));
}

bool same_name(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
  }
  return true;
}

// Statuses of the replies (docs/aquarium_rules.md §3).
constexpr std::uint8_t kFailed = 0, kOk = 1, kInvalidKey = 2;
constexpr std::uint8_t kFeedNoMoney = 3, kFeedInvalid = 4;
constexpr std::uint8_t kUpNoMoney = 3, kUpLimit = 5, kUpInvalidAqua = 6;
constexpr std::uint8_t kRecommendAlready = 3;
constexpr std::uint8_t kFavouriteFull = 4;
constexpr int kAquaShopZone = 7;  // AQUASHOP.FOB (zone 7)

// One AquaRankingListReply / FavoriteAquaListNotify record: {rank, key, week, total, name,
// owner, tank item} (A-L1B-10).
template <class Rec>
void fill_rank(Rec& r, std::uint32_t rank, const Tank& t, const CharacterRecord& owner, std::int64_t week) {
  r.id = rank;
  r.owner = t.key;
  r.i0c = static_cast<std::int32_t>(t.week == week ? t.week_recommends : 0);
  r.i10 = static_cast<std::int32_t>(t.recommends);
  r.name = t.name;
  r.owner_name = owner.name;
  r.score = static_cast<std::int32_t>(t.tank_item);
}

}  // namespace

AquariumService::AquariumService(const WorldRules& rules, const data::GameData* data, AquariumHost host)
    : rules_(rules), data_(data), host_(std::move(host)) {}

void AquariumService::register_handlers(net::PacketManager& p, std::function<bool(net::Connection&)> on_game) {
  using net::Connection;
  // Every aquarium request needs a selected character (the client sends them in state 5, or in
  // state 7 for the shop panel); without one they are answered with status 0 by the handlers.
  p.replace_handler<msg::AquaSelectReq>([this, on_game](Connection& c, msg::AquaSelectReq& m) {
    if (on_game(c)) on_select(m);
  });
  p.replace_handler<msg::AquaStatusReq>([this, on_game](Connection& c, msg::AquaStatusReq& m) {
    if (on_game(c)) on_status(m);
  });
  p.replace_handler<msg::AquaFeedReq>([this, on_game](Connection& c, msg::AquaFeedReq& m) {
    if (on_game(c)) on_feed(m);
  });
  p.replace_handler<msg::AquaReplaceWaterReq>([this, on_game](Connection& c, msg::AquaReplaceWaterReq& m) {
    if (on_game(c)) on_replace_water(m);
  });
  p.replace_handler<msg::AquaUpgradeReq>([this, on_game](Connection& c, msg::AquaUpgradeReq& m) {
    if (on_game(c)) on_upgrade(m);
  });
  p.replace_handler<msg::AquaRankingListReq>([this, on_game](Connection& c, msg::AquaRankingListReq&) {
    if (on_game(c)) on_ranking_list();
  });
  p.replace_handler<msg::AquaViewReq>([this, on_game](Connection& c, msg::AquaViewReq& m) {
    if (on_game(c)) on_view(m);
  });
  p.replace_handler<msg::AquaRecommendReq>([this, on_game](Connection& c, msg::AquaRecommendReq& m) {
    if (on_game(c)) on_recommend(m);
  });
  p.replace_handler<msg::AquaRegistFavoriteReq>([this, on_game](Connection& c, msg::AquaRegistFavoriteReq& m) {
    if (on_game(c)) on_regist_favourite(m);
  });
}

// ---------------------------------------------------------------- helpers

std::vector<const Tank*> AquariumService::client_order(const AquariumData& a) {
  std::vector<const Tank*> out;
  for (int pass = 0; pass < 2; ++pass) {
    for (const Tank& t : a.tanks) {
      if ((t.tank_item == kClientBasicTank) == (pass == 0)) out.push_back(&t);
    }
  }
  return out;
}

bool AquariumService::ensure_starter(CharacterRecord& c) {
  if (!c.aquarium.tanks.empty()) return false;
  Tank t;
  t.key = (c.char_id << 8) | (c.aquarium.next_number++ & 0xFF);
  t.tank_item = rules_.aquarium.starter_tank;
  t.name = c.name;  // A-L1B-03: the starter tank carries the character's name
  t.created = static_cast<std::uint32_t>(now());
  t.updated = t.created;
  c.aquarium.tanks.push_back(std::move(t));
  wlogf("aquarium: starter tank {} for '{}'", c.aquarium.tanks.back().key, text::cp949_to_utf8(c.name));
  return true;
}

// Every character of the profile, each with at least its starter tank (a character that was
// never selected has none yet; other characters' aquariums take part in rankings and visits).
std::vector<CharacterRecord*> AquariumService::all_characters() {
  std::vector<CharacterRecord*> v;
  if (!host_.characters) return v;
  bool made = false;
  for (CharacterRecord* c : host_.characters()) {
    if (!c) continue;
    made = ensure_starter(*c) || made;
    v.push_back(c);
  }
  if (made) host_.save();
  return v;
}

AquariumService::Found AquariumService::find_any(std::uint32_t key) {
  for (CharacterRecord* c : all_characters()) {
    if (Tank* t = c ? c->aquarium.find(key) : nullptr) return {c, t};
  }
  return {};
}

Tank* AquariumService::own_tank(std::uint32_t key) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  return c ? c->aquarium.find(key) : nullptr;
}

Tank* AquariumService::selected_tank() {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (!c) return nullptr;
  if (Tank* t = c->aquarium.find(selected_)) return t;
  const auto order = client_order(c->aquarium);  // the client selects list entry 0
  return order.empty() ? nullptr : const_cast<Tank*>(order.front());
}

std::uint32_t AquariumService::item_price(std::uint32_t key, std::int32_t fallback) const {
  if (data_) {
    if (const auto info = item_info(data_->items.items, key)) return info->buy;  // ITEM v70
  }
  return static_cast<std::uint32_t>(std::max(fallback, 0));
}

// The longest fish a tank takes: ITEM v54 of its tank item ("stat b", the exhibit
// filter and the original's exhibit check); 0 = no limit (no ITEM.FOB).
std::uint32_t AquariumService::tank_max_length(const Tank& t) const {
  if (!data_) return 0;
  const auto info = item_info(data_->items.items, t.tank_item);
  return info ? info->stats[2] : 0;
}

int AquariumService::fish_capacity() const {
  // InvenSizeNotify byte (at most 0x32), A-W2-10.
  return std::clamp<int>(rules_.aqua_fish, 1, kAquaFishRecords);
}

void AquariumService::send_gold(const CharacterRecord& c) {
  msg::UpdateGoldNotify g;
  g.gold = c.gold;
  g.second_currency = c.second_currency;
  host_.send(g);
}

// ---------------------------------------------------------------- pushes

// AquaListNotify (handler) after CharSelectReply 1 (docs/aquarium_rules.md §2).
void AquariumService::on_char_selected() {
  selected_ = 0;
  opened_ = false;
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (!c) return;
  if (ensure_starter(*c)) host_.save();
  send_list();
}

void AquariumService::send_list() {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (!c) return;
  msg::AquaListNotify l;
  l.char_slot = static_cast<std::uint8_t>(c->slot);
  for (const Tank& t : c->aquarium.tanks) {  // purchase order; the client sorts
    msg::AquaListNotify::AquariumsEntry e;
    e.id = t.key;
    e.owner = static_cast<std::int32_t>(t.tank_item);
    e.kind = 0;  // A-L1B-02
    e.name = t.name;
    e.f4 = static_cast<float>(t.water);
    l.aquariums.push_back(std::move(e));
  }
  host_.send(l);
}

// AquaStatusReply 1 (handler): one record per bag slot below the capacity (an empty
// slot as fish id 0xFFFFFFFF, which empties; A-L1B-05) and every fish, then the water.
void AquariumService::send_status(const Tank& t) {
  msg::AquaStatusReply r;
  r.status = kOk;
  const int cap = fish_capacity();
  for (int s = 0; s < kAquaFishRecords; ++s) {
    const auto& f = t.fish[static_cast<std::size_t>(s)];
    if (!f && s >= cap) continue;
    msg::AquaStatusReply::FishEntry e;
    e.category = static_cast<std::uint8_t>(kAquaFish);
    e.slot = static_cast<std::uint8_t>(s);
    if (!f) {
      e.fish_id = 0xFFFFFFFFu;
    } else {
      e.uid = f->uid;
      e.fish_id = f->fish_id;
      e.length_cm = f->length_cm;
      e.caught_time = f->caught_time;
      e.value = catch_map_wire(f->caught_map);  // L11: the place caught (A-L11-01)
      e.f18 = static_cast<float>(f->freshness);           // <= 0 dead
      e.f1c = static_cast<float>(rules_.aquarium.freshness_max);  // [I], A-L1B-05
      e.u20 = f->exhibited;
      e.f24 = static_cast<float>(f->food);
    }
    r.fish.push_back(e);
  }
  r.at_10 = static_cast<float>(t.water);
  host_.send(r);
}

// AquaRankingListReply (handler; layout_overrides 0x171): list 1 = this week's most
// recommended, list 2 = all-time most recommended, list 3 = the 12 latest aquariums as a ring
// read from current_index - 1 backwards (A-L1B-10). Every aquarium of the profile takes part.
void AquariumService::send_rankings() {
  struct Row {
    CharacterRecord* owner;
    Tank* tank;
  };
  std::vector<Row> all;
  for (CharacterRecord* c : all_characters()) {
    for (Tank& t : c->aquarium.tanks) all.push_back({c, &t});
  }
  const std::int64_t week = aqua_week(now());
  auto week_of = [week](const Tank& t) { return t.week == week ? t.week_recommends : 0u; };
  msg::AquaRankingListReply r;
  std::vector<Row> v = all;
  std::stable_sort(v.begin(), v.end(), [&](const Row& a, const Row& b) {
    if (week_of(*a.tank) != week_of(*b.tank)) return week_of(*a.tank) > week_of(*b.tank);
    if (a.tank->recommends != b.tank->recommends) return a.tank->recommends > b.tank->recommends;
    return a.tank->key < b.tank->key;
  });
  for (std::size_t i = 0; i < r.top_a.size() && i < v.size(); ++i)
    fill_rank(r.top_a[i], static_cast<std::uint32_t>(i + 1), *v[i].tank, *v[i].owner, week);
  v = all;
  std::stable_sort(v.begin(), v.end(), [&](const Row& a, const Row& b) {
    if (a.tank->recommends != b.tank->recommends) return a.tank->recommends > b.tank->recommends;
    return a.tank->key < b.tank->key;
  });
  for (std::size_t i = 0; i < r.top_b.size() && i < v.size(); ++i)
    fill_rank(r.top_b[i], static_cast<std::uint32_t>(i + 1), *v[i].tank, *v[i].owner, week);
  v = all;
  std::stable_sort(v.begin(), v.end(), [](const Row& a, const Row& b) {
    if (a.tank->created != b.tank->created) return a.tank->created < b.tank->created;
    return a.tank->key < b.tank->key;
  });
  // The 12 latest, oldest first, written into the ring from position 0; current_index is the
  // next write position, so the client reads newest first.
  const std::size_t n = std::min<std::size_t>(v.size(), r.ranks.size());
  const std::size_t from = v.size() - n;
  for (std::size_t i = 0; i < n; ++i)
    fill_rank(r.ranks[i], static_cast<std::uint32_t>(i + 1), *v[from + i].tank, *v[from + i].owner, week);
  r.current_index = static_cast<std::int8_t>(n % r.ranks.size());
  host_.send(r);
}

// FavoriteAquaListNotify (handler): the favourites that still exist.
void AquariumService::send_favourites() {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (!c) return;
  const std::int64_t week = aqua_week(now());
  msg::FavoriteAquaListNotify l;
  std::uint32_t rank = 1;
  for (const std::uint32_t key : c->aquarium.favourites) {
    const Found f = find_any(key);
    if (!f.tank) continue;
    struct {
      std::uint32_t id, owner;
      std::int32_t i0c, i10;
      std::string name, owner_name;
      std::int32_t score;
    } r{};
    fill_rank(r, rank++, *f.tank, *f.owner, week);
    msg::FavoriteAquaListNotify::EntriesEntry e;
    e.f0 = r.id;
    e.f1 = r.owner;  // the key (stores record +4)
    e.f2 = r.i0c;
    e.f3 = r.i10;
    e.f4 = r.name;
    e.f5 = r.owner_name;
    e.f6 = r.score;
    l.entries.push_back(std::move(e));
  }
  host_.send(l);
}

// The pushes of the first AquaSelectReq of a session: what the aquarium screens show besides
// the tank (capacities, the keep-net to exhibit from, gold, rankings, favourites). Entering from
// character select there were no world-entry pushes (A-L1B-01).
void AquariumService::send_open_set(CharacterRecord& c) {
  msg::InvenSizeNotify inv;  // same bytes as the world entry
  inv.bag1 = rules_.bag1;
  inv.bag2 = rules_.bag2;
  inv.bag3 = rules_.keep_net;
  inv.fishbag = rules_.aqua_fish;
  inv.aquabag = rules_.bag4;
  inv.f5 = rules_.f952c;
  host_.send(inv);
  msg::FishListNotify l;  // category 3 = keep-net
  const auto& net = c.inventory.keep_net();
  for (std::size_t s = 0; s < net.size(); ++s) {
    if (!net[s]) continue;
    msg::FishListNotify::FishEntry e;
    e.uid = net[s]->uid;
    e.fish_id = net[s]->fish_id;
    e.length_cm = net[s]->length_cm;
    e.caught_time = net[s]->caught_time;
    e.value = catch_map_wire(net[s]->caught_map);  // L11 (A-L11-01)
    e.category = static_cast<std::uint8_t>(kKeepNet);
    e.slot = static_cast<std::uint8_t>(s);
    l.fish.push_back(e);
  }
  host_.send(l);
  send_gold(c);
  send_rankings();
  send_favourites();
}

// ---------------------------------------------------------------- requests

// AquaSelectReq {key} -> AquaSelectReply {1, key, water, recommends} (reads status and
// the last field) + AquaStatusReply of that aquarium (A-L1B-01).
void AquariumService::on_select(const msg::AquaSelectReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  Tank* t = c ? c->aquarium.find(m.aquarium_id) : nullptr;
  msg::AquaSelectReply r;
  if (!t) {
    r.status = kFailed;
    host_.send(r);
    wlogf("AquaSelect {}: not an aquarium of the character", m.aquarium_id);
    return;
  }
  const bool aged = age_tank(*t, rules_.aquarium, now());
  selected_ = t->key;
  r.status = kOk;
  r.f1 = t->key;
  r.f2 = static_cast<float>(t->water);
  r.f3 = t->recommends;
  host_.send(r);
  wlogf("AquaSelect {} ('{}', tank {:06x}): {} fish", t->key, text::cp949_to_utf8(t->name), t->tank_item,
        t->fish_count());
  if (!opened_) {
    opened_ = true;
    send_open_set(*c);
  }
  send_status(*t);
  if (aged) host_.save();
}

// AquaStatusReq {key} -> AquaStatusReply: 1 with the aged values, 2 for a key the
// character does not own, 0 without a character.
void AquariumService::on_status(const msg::AquaStatusReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (!c) {
    msg::AquaStatusReply r;
    r.status = kFailed;
    host_.send(r);
    return;
  }
  Tank* t = c->aquarium.find(m.f0);
  if (!t) {
    msg::AquaStatusReply r;
    r.status = kInvalidKey;
    host_.send(r);
    wlogf("AquaStatus {}: invalid key", m.f0);
    return;
  }
  const bool aged = age_tank(*t, rules_.aquarium, now());
  send_status(*t);
  wlogf("AquaStatus {}: {} fish ({} alive), water {:.2f}", t->key, t->fish_count(), t->living_count(), t->water);
  if (aged) host_.save();
}

// AquaFeedReq {0x100001, n1, 0x100004, n2, 0x100007, n3, key} -> AquaFeedReply.
// The feed is bought with the request (A-L1B-08).
void AquariumService::on_feed(const msg::AquaFeedReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  msg::AquaFeedReply r;
  const AquariumRules& ar = rules_.aquarium;
  Tank* t = c ? c->aquarium.find(m.f6) : nullptr;
  const std::array<std::int32_t, 3> keys = {m.f0, m.f2, m.f4};
  const std::array<std::uint32_t, 3> n = {m.f1, m.f3, m.f5};
  if (!c) {
    r.f0 = kFailed;
  } else if (!t) {
    r.f0 = kInvalidKey;
  } else {
    bool valid = (n[0] | n[1] | n[2]) != 0;
    for (std::size_t i = 0; i < 3; ++i) {
      if (static_cast<std::uint32_t>(keys[i]) != ar.feed_items[i]) valid = false;
      if (n[i] > static_cast<std::uint32_t>(ar.feed_amount_max)) valid = false;
    }
    if (!valid) {
      r.f0 = kFeedInvalid;
    } else {
      age_tank(*t, ar, now());
      std::uint64_t cost = 0;
      for (std::size_t i = 0; i < 3; ++i)
        cost += static_cast<std::uint64_t>(n[i]) * item_price(ar.feed_items[i], ar.feed_fallback_price[i]);
      if (t->living_count() == 0) {
        r.f0 = kFailed;  // nothing would eat it: not sold (A-L1B-08)
      } else if (cost > static_cast<std::uint64_t>(std::max(c->gold, 0))) {
        r.f0 = kFeedNoMoney;
      } else {
        c->gold -= static_cast<std::int32_t>(cost);
        for (const int s : feed_tank(*t, ar, feed_units(ar, n))) {
          msg::AquaFeedReply::EntriesEntry e;
          e.f0 = static_cast<std::uint8_t>(s);
          e.f1 = static_cast<float>(t->fish[static_cast<std::size_t>(s)]->food);
          r.entries.push_back(e);
        }
        r.f0 = kOk;
        wlogf("AquaFeed {}: {}/{}/{} -> {} fish fed, {} ping", t->key, n[0], n[1], n[2], r.entries.size(), cost);
      }
    }
  }
  host_.send(r);
  if (r.f0 != kOk) {
    wlogf("AquaFeed {}: status {}", m.f6, r.f0);
    return;
  }
  host_.save();
  send_gold(*c);
}

// AquaReplaceWaterReq {key} -> AquaReplaceWaterReply. The client has no "no ping"
// status here: 0 when the gold is short (docs/aquarium_rules.md §3.6).
void AquariumService::on_replace_water(const msg::AquaReplaceWaterReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  Tank* t = c ? c->aquarium.find(m.f0) : nullptr;
  msg::AquaReplaceWaterReply r;
  const std::int32_t price = rules_.aquarium.water_change_price;
  if (!c) {
    r.f0 = kFailed;
  } else if (!t) {
    r.f0 = kInvalidKey;
  } else if (c->gold < price) {
    r.f0 = kFailed;
  } else {
    age_tank(*t, rules_.aquarium, now());
    t->water = 0.0;
    c->gold -= price;
    r.f0 = kOk;
  }
  host_.send(r);
  wlogf("AquaReplaceWater {}: status {}", m.f0, r.f0);
  if (r.f0 != kOk) return;
  host_.save();
  send_gold(*c);
}

// AquaUpgradeReq {key} -> AquaUpgradeReply: the next tank of the chain for its price
// (ITEM v70), then AquaListNotify with the new tank item and UpdateGoldNotify (A-L1B-04).
void AquariumService::on_upgrade(const msg::AquaUpgradeReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  Tank* t = c ? c->aquarium.find(m.f0) : nullptr;
  msg::AquaUpgradeReply r;
  std::uint32_t price = 0;
  std::uint32_t next = 0;
  if (!c) {
    r.f0 = kFailed;
  } else if (!t) {
    r.f0 = kInvalidKey;
  } else {
    const std::int64_t nx = next_tank(rules_.aquarium, t->tank_item);
    if (nx < 0) {
      r.f0 = kUpInvalidAqua;
    } else if (nx == 0) {
      r.f0 = kUpLimit;
    } else {
      next = static_cast<std::uint32_t>(nx);
      price = item_price(next, 0);
      if (data_ && !item_info(data_->items.items, next)) {
        r.f0 = kUpInvalidAqua;  // a chain entry ITEM.FOB does not know
      } else if (price > static_cast<std::uint32_t>(std::max(c->gold, 0))) {
        r.f0 = kUpNoMoney;
      } else {
        c->gold -= static_cast<std::int32_t>(price);
        t->tank_item = next;
        r.f0 = kOk;
      }
    }
  }
  host_.send(r);
  wlogf("AquaUpgrade {}: status {}{}", m.f0, r.f0, r.f0 == kOk ? std::format(" -> tank {:06x}, {} ping", next, price) : "");
  if (r.f0 != kOk) return;
  host_.save();
  send_list();
  send_gold(*c);
}

void AquariumService::on_ranking_list() { send_rankings(); }

// AquaViewReq {key, s1, s2} -> AquaViewReply. Key 0 looks the aquarium up by name:
// a character name (its first aquarium) or an aquarium name (A-L1B-11).
void AquariumService::on_view(const msg::AquaViewReq& m) {
  Found f;
  if (m.f0 != 0) {
    f = find_any(m.f0);
  } else {
    const std::vector<CharacterRecord*> chars = all_characters();
    for (const std::string* name : {&m.f1, &m.f2}) {
      if (name->empty() || f.tank) continue;
      for (CharacterRecord* c : chars) {
        if (c->aquarium.tanks.empty()) continue;
        if (same_name(c->name, *name)) {
          f = {c, const_cast<Tank*>(client_order(c->aquarium).front())};
          break;
        }
        for (Tank& t : c->aquarium.tanks) {
          if (same_name(t.name, *name)) {
            f = {c, &t};
            break;
          }
        }
        if (f.tank) break;
      }
    }
  }
  msg::AquaViewReply r;
  if (!host_.character || !host_.character()) {
    r.f0 = kFailed;
  } else if (!f.tank) {
    r.f0 = kInvalidKey;  // box 0x62 "Aquarium can not be found."
  } else {
    const bool aged = age_tank(*f.tank, rules_.aquarium, now());
    r.f0 = kOk;
    r.f1 = f.tank->key;
    r.f2 = static_cast<std::int32_t>(f.tank->tank_item);
    r.f3 = f.tank->recommends;
    for (const auto& fish : f.tank->fish) {
      if (!fish) continue;
      msg::AquaViewReply::EntriesEntry e;
      e.f0 = fish->fish_id;
      e.f1 = fish->length_cm;
      e.f2 = static_cast<float>(fish->freshness);
      r.entries.push_back(e);
    }
    if (aged) host_.save();
  }
  host_.send(r);
  wlogf("AquaView {} '{}': status {}{}", m.f0, text::cp949_to_utf8(m.f1), r.f0,
        r.f0 == kOk ? std::format(" -> {} ({} fish)", r.f1, r.entries.size()) : "");
}

// AquaRecommendReq {key} -> AquaRecommendReply: one recommendation per character per
// aquarium per day; your own aquarium = 0 (A-L1B-09).
void AquariumService::on_recommend(const msg::AquaRecommendReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  const Found f = find_any(m.f0);
  msg::AquaRecommendReply r;
  const std::time_t t = now();
  const std::int64_t day = aqua_day(t);
  if (!c) {
    r.f0 = kFailed;
  } else if (!f.tank) {
    r.f0 = kInvalidKey;
  } else if (f.owner == c) {
    r.f0 = kFailed;
  } else {
    auto it = std::find_if(c->aquarium.recommended.begin(), c->aquarium.recommended.end(),
                           [&](const AquaRecommendGiven& g) { return g.key == m.f0; });
    if (it != c->aquarium.recommended.end() && it->day == day) {
      r.f0 = kRecommendAlready;
    } else {
      if (it == c->aquarium.recommended.end()) {
        c->aquarium.recommended.push_back({m.f0, day});
      } else {
        it->day = day;
      }
      const std::int64_t week = aqua_week(t);
      if (f.tank->week != week) {
        f.tank->week = week;
        f.tank->week_recommends = 0;
      }
      ++f.tank->week_recommends;
      ++f.tank->recommends;
      r.f0 = kOk;
    }
  }
  host_.send(r);
  wlogf("AquaRecommend {}: status {}", m.f0, r.f0);
  if (r.f0 == kOk) host_.save();
}

// AquaRegistFavoriteReq {op, key} -> AquaRegistFavoriteReply + FavoriteAquaListNotify
// after every change. Adding an existing favourite and deleting a missing one answer 1 (the
// client stays waiting on every other status; A-L1B-09).
void AquariumService::on_regist_favourite(const msg::AquaRegistFavoriteReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  msg::AquaRegistFavoriteReply r;
  bool changed = false;
  if (!c || m.f0 > 1) {
    r.f0 = kFailed;
  } else {
    auto& fav = c->aquarium.favourites;
    const auto it = std::find(fav.begin(), fav.end(), m.f1);
    if (m.f0 == 1) {
      if (it != fav.end()) {
        r.f0 = kOk;
      } else if (!find_any(m.f1).tank) {
        r.f0 = kInvalidKey;
      } else if (static_cast<int>(fav.size()) >= rules_.aquarium.favourites_max) {
        r.f0 = kFavouriteFull;
      } else {
        fav.push_back(m.f1);
        changed = true;
        r.f0 = kOk;
      }
    } else {
      if (it != fav.end()) {
        fav.erase(it);
        changed = true;
      }
      r.f0 = kOk;
    }
  }
  host_.send(r);
  wlogf("AquaRegistFavorite op {} {}: status {}", m.f0, m.f1, r.f0);
  if (r.f0 != kOk) return;
  if (changed) host_.save();
  send_favourites();
}

// ItemMoveReq between the keep-net (3) and the aquarium (10). The client's two callers send
// {10, free aquarium slot, 3, keep-net slot} (exhibit) and {3, free keep-net
// slot, 10, aquarium slot} (take back a living fish); its reply handler copies the fish
// of the second place into the first and empties the second. So the fish at
// (c2, s2) moves to (c1, s1), which must be empty. Moves go into the selected aquarium.
bool AquariumService::on_item_move(const msg::ItemMoveReq& m) {
  const bool keep_to_aqua = m.from_container == kAquaFish && m.to_container == kKeepNet;
  const bool aqua_to_keep = m.from_container == kKeepNet && m.to_container == kAquaFish;
  if (!keep_to_aqua && !aqua_to_keep) return false;
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  Tank* t = selected_tank();
  msg::ItemMoveReply reply;
  reply.f0 = kFailed;
  reply.f1 = static_cast<std::uint8_t>(m.from_container);
  reply.f2 = static_cast<std::uint8_t>(m.from_slot);
  reply.f12 = static_cast<std::uint8_t>(m.to_container);
  reply.f13 = static_cast<std::uint8_t>(m.to_slot);
  const int keep_cap = std::clamp<int>(rules_.keep_net, 0, kKeepNetRecords);
  const int aqua_cap = fish_capacity();
  std::string why;
  if (!c || !t) {
    why = "no character or aquarium";
  } else {
    age_tank(*t, rules_.aquarium, now());
    auto& net = c->inventory.keep_net();
    const int ks = keep_to_aqua ? m.to_slot : m.from_slot;
    const int as = keep_to_aqua ? m.from_slot : m.to_slot;
    if (ks < 0 || ks >= keep_cap || ks >= static_cast<int>(net.size())) {
      why = "keep-net slot out of range";
    } else if (as < 0 || as >= aqua_cap) {
      why = "aquarium slot out of range";
    } else if (keep_to_aqua) {
      auto& src = net[static_cast<std::size_t>(ks)];
      auto& dst = t->fish[static_cast<std::size_t>(as)];
      const std::uint32_t max_len = tank_max_length(*t);
      if (!src) {
        why = "no fish in the keep-net slot";
      } else if (dst) {
        why = "aquarium slot taken";
      } else if (max_len > 0 && src->length_cm > static_cast<float>(max_len)) {
        // the original refuses it before sending: "Fish greater than %d Cm can not be put in this
        // aquarium" with the tank's stat (A-L1B-12)
        why = std::format("{:.2f} cm is longer than the tank's {} cm", src->length_cm, max_len);
      } else {
        AquaFish f;
        f.uid = src->uid;
        f.fish_id = src->fish_id;
        f.length_cm = src->length_cm;
        f.caught_time = src->caught_time;
        f.caught_map = src->caught_map;
        f.freshness = rules_.aquarium.freshness_max;
        f.food = rules_.aquarium.food_start;
        f.exhibited = static_cast<std::uint32_t>(now());
        dst = f;
        src.reset();
        reply.f0 = kOk;
        reply.f3 = static_cast<std::int32_t>(f.uid);
        reply.f4 = static_cast<std::int32_t>(f.fish_id);
        reply.f5 = 1;
      }
    } else {
      auto& src = t->fish[static_cast<std::size_t>(as)];
      auto& dst = net[static_cast<std::size_t>(ks)];
      if (!src) {
        why = "no fish in the aquarium slot";
      } else if (!src->alive()) {
        why = "the fish is dead";  // the client only offers living fish (> 0)
      } else if (dst) {
        why = "keep-net slot taken";
      } else {
        FishInstance f;
        f.uid = src->uid;
        f.fish_id = src->fish_id;
        f.length_cm = src->length_cm;
        f.caught_time = src->caught_time;
        f.caught_map = src->caught_map;
        dst = f;
        src.reset();
        reply.f0 = kOk;
        reply.f3 = static_cast<std::int32_t>(f.uid);
        reply.f4 = static_cast<std::int32_t>(f.fish_id);
        reply.f5 = 1;
      }
    }
  }
  host_.send(reply);  // always answered: it frees the client's limiter slot 0
  wlogf("ItemMove {}/{} <- {}/{} (aquarium {}): {}", m.from_container, m.from_slot, m.to_container, m.to_slot,
        t ? t->key : 0u, reply.f0 == kOk ? std::string("fish moved") : "refused, " + why);
  if (reply.f0 != kOk) return true;
  host_.save();
  send_status(*t);  // the aquarium values of the moved fish (A-L1B-05)
  return true;
}

// ItemBuyReq {AQUASHOP record, 1, name} (the third field is the
// name typed in the shop, 1..10 bytes, not one of the player's aquarium names). A Waterweed tank
// becomes a new aquarium: AquaAddNotify ("Purchase completed."), AquaListNotify and
// UpdateGoldNotify; a refusal is an ItemBuyReply status (A-L1B-04).
bool AquariumService::on_item_buy(const msg::ItemBuyReq& m) {
  if (!data_) return false;
  const auto key = static_cast<std::uint32_t>(m.shop_item_key);
  const data::ShopFile* shop = nullptr;
  for (const data::ShopFile& f : data_->shops) {
    if (f.zone == kAquaShopZone) shop = &f;
  }
  if (!shop) return false;
  const bool sold = std::any_of(shop->records.begin(), shop->records.end(),
                                [&](const data::ShopRecord& r) { return r.item_key == key; });
  if (!sold) return false;
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  const auto info = item_info(data_->items.items, key);
  int status = kAquaBuyFailed;
  const std::string& name = m.text_empty;
  bool name_taken = false;
  if (c) {
    for (const Tank& t : c->aquarium.tanks) name_taken = name_taken || same_name(t.name, name);
  }
  if (!c || m.qty != 1 || name.empty() || static_cast<int>(name.size()) > rules_.aquarium.name_max_bytes ||
      name_taken) {
    status = kAquaBuyFailed;  // the shop checks these before sending (boxes 6 and 7)
  } else if (!info || key_category(key) != 14) {
    status = kAquaBuyBadItem;
  } else if (static_cast<int>(c->aquarium.tanks.size()) >= rules_.aquarium.max_aquariums) {
    status = kAquaBuyFull;
  } else if (info->buy > static_cast<std::uint32_t>(std::max(c->gold, 0))) {
    status = kAquaBuyNoMoney;
  } else {
    ensure_starter(*c);
    Tank t;
    t.key = (c->char_id << 8) | (c->aquarium.next_number++ & 0xFF);
    t.tank_item = key;
    t.name = name;
    t.created = static_cast<std::uint32_t>(now());
    t.updated = t.created;
    c->gold -= static_cast<std::int32_t>(info->buy);
    c->aquarium.tanks.push_back(t);
    host_.save();
    msg::AquaAddNotify a;
    a.f0 = t.key;
    a.f1 = static_cast<std::int32_t>(t.tank_item);
    a.f2 = t.name;
    host_.send(a);
    send_list();
    send_gold(*c);
    wlogf("AquaShop buy {:06x} '{}': aquarium {} for {} ping", key, text::cp949_to_utf8(name), t.key, info->buy);
    return true;
  }
  msg::ItemBuyReply r;
  r.status = static_cast<std::uint8_t>(status);
  host_.send(r);
  wlogf("AquaShop buy {:06x} '{}': status {}", key, text::cp949_to_utf8(name), status);
  return true;
}

// ---------------------------------------------------------------- state

json AquariumService::state_json() const {
  json j;
  j["selected"] = selected_;
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (!c) {
    j["tanks"] = json::array();
    return j;
  }
  json tanks = json::array();
  for (const Tank& t : c->aquarium.tanks) {
    json fish = json::array();
    for (std::size_t s = 0; s < t.fish.size(); ++s) {
      const auto& f = t.fish[s];
      if (!f) continue;
      fish.push_back({{"slot", s},
                      {"fish_id", f->fish_id},
                      {"length_cm", f->length_cm},
                      {"freshness", f->freshness},
                      {"food", f->food},
                      {"alive", f->alive()}});
    }
    tanks.push_back({{"key", t.key},
                     {"tank_item", t.tank_item},
                     {"name", text::cp949_to_utf8(t.name)},
                     {"water", t.water},
                     {"recommends", t.recommends},
                     {"count", t.fish_count()},
                     {"fish", fish}});
  }
  j["tanks"] = tanks;
  j["count"] = c->aquarium.tanks.size();
  j["favourites"] = c->aquarium.favourites;
  return j;
}

}  // namespace fc::world
