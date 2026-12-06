#include "world/cash_rules.h"

#include <algorithm>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace fc::world {

using nlohmann::json;

namespace {

template <class T>
void get(const json& j, const char* key, T& out) {
  if (j.contains(key)) out = j.at(key).get<T>();
}

// "110014" -> 0x110014 (ITEM key bytes as 6 hex digits, like items.starter_kit); null -> 0.
std::uint32_t hex_key(const json& j, const char* what) {
  if (j.is_null()) return 0;
  const std::string s = j.get<std::string>();
  if (s.size() != 6) throw std::runtime_error(std::string(what) + ": ITEM keys are 6 hex digits");
  return static_cast<std::uint32_t>(std::stoul(s, nullptr, 16));
}

}  // namespace

const ItemUseRule* CashRules::use_rule(std::uint32_t key) const {
  for (const auto& r : item_use) {
    if (r.key == key) return &r;
  }
  return nullptr;
}

const CharacterUnlock* CashRules::unlock_of(int avatar) const {
  for (const auto& u : unlocks) {
    if (u.avatar == avatar) return &u;
  }
  return nullptr;
}

bool CashRules::is_lucky_box(std::uint32_t key) const {
  return std::find(lucky_box_keys.begin(), lucky_box_keys.end(), key) != lucky_box_keys.end();
}

bool parse_cash_rules(const json& j, CashRules& out, std::string& error) {
  CashRules r;
  try {
    get(j, "enabled", r.enabled);
    get(j, "start_balance", r.start_balance);
    get(j, "charge_amount", r.charge_amount);
    get(j, "max_balance", r.max_balance);
    get(j, "hp_item_cooldown_s", r.hp_item_cooldown_s);
    get(j, "bonus_fraction", r.bonus_fraction);
    get(j, "rentals_expire", r.rentals_expire);
    if (r.start_balance < 0 || r.charge_amount < 0 || r.max_balance < r.start_balance ||
        r.max_balance > 2147483647) {
      error = "cash_shop: balances must be 0 <= start_balance <= max_balance <= 2^31-1 (the wire is i32)";
      return false;
    }
    for (const json& u : j.value("character_unlocks", json::array())) {
      CharacterUnlock cu;
      get(u, "avatar", cu.avatar);
      if (u.contains("item")) cu.item_key = hex_key(u.at("item"), "character_unlocks.item");
      get(u, "price", cu.price);
      if (cu.avatar < 1 || cu.avatar > 4 || cu.price < 0) {
        error = "cash_shop: character_unlocks need avatar 1..4 and price >= 0";
        return false;
      }
      r.unlocks.push_back(cu);
    }
    for (const json& u : j.value("item_use", json::array())) {
      ItemUseRule ur;
      ur.key = hex_key(u.at("key"), "item_use.key");
      get(u, "kind", ur.kind);
      get(u, "amount", ur.amount);
      get(u, "duration_s", ur.duration_s);
      get(u, "days", ur.days);
      if (ur.kind < kUseStrength || ur.kind > kUseShoestring) {
        error = "cash_shop: item_use kind must be 1..9 (the ItemUseReply switch of 0x4786A0)";
        return false;
      }
      if ((is_stat_kind(ur.kind) && (ur.amount <= 0 || ur.duration_s <= 0)) || (ur.kind == kUseHp && ur.amount <= 0)) {
        error = "cash_shop: stat items need amount and duration_s, HP items an amount";
        return false;
      }
      r.item_use.push_back(ur);
    }
    for (const json& k : j.value("lucky_box_items", json::array())) r.lucky_box_keys.push_back(hex_key(k, "lucky_box_items"));
    for (const json& u : j.value("lucky_box", json::array())) {
      LuckyReward lr;
      lr.key = hex_key(u.at("key"), "lucky_box.key");
      get(u, "count", lr.count);
      get(u, "weight", lr.weight);
      get(u, "days", lr.days);
      get(u, "rare", lr.rare);
      if (lr.count < 1 || lr.count > 255 || lr.weight < 1 || lr.days < 0) {
        error = "cash_shop: lucky_box prizes need count 1..255, weight >= 1, days >= 0";
        return false;
      }
      r.lucky_box.push_back(lr);
    }
  } catch (const std::exception& e) {
    error = std::string("cash_shop: ") + e.what();
    return false;
  }
  out = std::move(r);
  return true;
}

// ---------------------------------------------------------------- state

bool CashAccount::unlocked(int avatar) const {
  return std::find(unlocked_avatars.begin(), unlocked_avatars.end(), avatar) != unlocked_avatars.end();
}

json CashAccount::to_json() const {
  return json{{"_note", "offline cash: a free local balance, not real money (docs/cash_shop_rules.md)"},
              {"balance", balance},
              {"unlocked_avatars", unlocked_avatars}};
}

CashAccount CashAccount::from_json(const json& j) {
  CashAccount a;
  a.initialized = true;
  a.balance = j.value("balance", std::int64_t{0});
  a.unlocked_avatars = j.value("unlocked_avatars", std::vector<int>{});
  return a;
}

const ActiveEffect* CharacterEffects::find(int kind) const {
  for (const auto& e : effects) {
    if (e.kind == kind) return &e;
  }
  return nullptr;
}

ActiveEffect* CharacterEffects::find(int kind) {
  return const_cast<ActiveEffect*>(static_cast<const CharacterEffects*>(this)->find(kind));
}

bool CharacterEffects::active(int kind, std::time_t now) const {
  const ActiveEffect* e = find(kind);
  return e && static_cast<std::time_t>(e->expires) > now;
}

json CharacterEffects::to_json() const {
  json list = json::array();
  for (const auto& e : effects) list.push_back(json{{"kind", e.kind}, {"expires", e.expires}, {"amount", e.amount}});
  return json{{"list", list}, {"hp_item_ready", hp_item_ready}};
}

CharacterEffects CharacterEffects::from_json(const json& j) {
  CharacterEffects c;
  for (const json& e : j.value("list", json::array())) {
    ActiveEffect a;
    a.kind = e.value("kind", 0);
    a.expires = e.value("expires", 0u);
    a.amount = e.value("amount", 0);
    if (a.kind >= kUseStrength && a.kind <= kUseShoestring) c.effects.push_back(a);
  }
  c.hp_item_ready = j.value("hp_item_ready", 0u);
  return c;
}

}  // namespace fc::world
