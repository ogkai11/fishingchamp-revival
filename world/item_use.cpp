#include "world/item_use.h"

#include <algorithm>

#include "fl_data/game_data.h"

namespace fc::world {

int& stat_of(CharacterRecord& c, int kind) {
  switch (kind) {
    case kUseStrength: return c.strength;
    case kUseLuck: return c.luck;
    case kUseFocusPower: return c.focus_power;
    default: return c.focus_rate;
  }
}

ItemUseResult use_item(CharacterRecord& c, const ItemUseContext& ctx, std::uint32_t key, int container, int slot) {
  ItemUseResult r;
  r.where = {container, slot};
  if (!ctx.rules) return r;
  // The client uses items from the bag-4 window (container 4) and the quick slots
  // (container 6) only.
  if (container != kBag4 && container != kQuickSlots) {
    r.reason = "not a bag-4 or quick slot";
    return r;
  }
  auto* p = c.inventory.at(container, slot);
  if (!p || !*p) {
    r.reason = "empty slot";
    return r;
  }
  r.item_found = true;
  r.after = **p;
  if ((*p)->key != key) {
    r.reason = "another item is in that slot";
    return r;
  }
  const CashRules& cr = ctx.rules->cash;
  const ItemUseRule* rule = cr.enabled ? cr.use_rule(key) : nullptr;
  if (!rule) {
    r.reason = "not a usable item";
    return r;
  }
  CharacterEffects& fx = c.effects;
  r.kind = rule->kind;
  switch (rule->kind) {
    case kUseStrength:
    case kUseLuck:
    case kUseFocusPower:
    case kUseFocusRate: {
      // ASSUMPTION A-L5-04: +amount for duration_s; eating again while it lasts only renews it.
      int& stat = stat_of(c, rule->kind);
      ActiveEffect* e = fx.find(rule->kind);
      if (!e) {
        stat += rule->amount;
        fx.effects.push_back(ActiveEffect{rule->kind, 0, rule->amount});
        e = &fx.effects.back();
      }
      e->expires = static_cast<std::uint32_t>(ctx.now + rule->duration_s);
      r.value = stat;               // absolute: store it as is
      r.value2 = rule->duration_s;  // seconds of the bar (100 x value2 * 0.01f)
      break;
    }
    case kUseExpBonus:
    case kUsePingBonus:
    case kUseShoestring: {
      // The client refuses a second one while the first lasts (GAMEIN 0xFD).
      if (fx.active(rule->kind, ctx.now)) {
        r.reason = "already in use";
        return r;
      }
      // Lasts until the item's own rental expiry (the 7/30 days it was bought for), else `days`.
      const std::uint32_t item_expiry = (*p)->param_c;
      const std::uint32_t expiry = item_expiry > static_cast<std::uint32_t>(ctx.now)
                                       ? item_expiry
                                       : static_cast<std::uint32_t>(ctx.now + static_cast<std::time_t>(rule->days) * 86400);
      std::erase_if(fx.effects, [&](const ActiveEffect& e) { return e.kind == rule->kind; });
      fx.effects.push_back(ActiveEffect{rule->kind, expiry, 0});
      r.value = static_cast<std::int32_t>(expiry);
      break;
    }
    case kUseHp: {
      if (static_cast<std::uint32_t>(ctx.now) < fx.hp_item_ready) {
        r.reason = "HP item cooldown";  // the client's own 10 s (GAMEIN 0xFA)
        return r;
      }
      if (c.hp >= c.hp_max) {
        r.reason = "HP already full";   // GAMEIN 0xFC on the client
        return r;
      }
      c.hp = std::min(c.hp + rule->amount, c.hp_max);
      fx.hp_item_ready = static_cast<std::uint32_t>(ctx.now + cr.hp_item_cooldown_s);
      r.value = rule->amount;  // the client picks its text by this amount (switch)
      r.hp_changed = true;
      break;
    }
    case kUseScan:
      if (!ctx.fishing) {
        r.reason = "not fishing";  // GAMEIN 0xE2 "Useable while fishing." on the client
        return r;
      }
      break;
    default:
      r.reason = "unknown kind";
      return r;
  }
  // One unit used (UsedItemNotify carries the new count; 0 -> the slot is cleared).
  (*p)->count = static_cast<std::uint8_t>((*p)->count - 1);
  if ((*p)->count == 0) {
    p->reset();
    r.after.reset();
  } else {
    r.after = **p;
  }
  r.status = 1;
  return r;
}

std::vector<EndedEffect> end_effects(CharacterRecord& c, std::time_t now) {
  std::vector<EndedEffect> out;
  auto& list = c.effects.effects;
  for (auto it = list.begin(); it != list.end();) {
    if (static_cast<std::time_t>(it->expires) > now) {
      ++it;
      continue;
    }
    EndedEffect e;
    e.kind = it->kind;
    if (is_stat_kind(it->kind)) {
      int& stat = stat_of(c, it->kind);
      stat = std::max(0, stat - it->amount);
      e.value = stat;
    } else {
      e.value = static_cast<std::int32_t>(it->expires);
    }
    out.push_back(e);
    it = list.erase(it);
  }
  return out;
}

std::vector<ExpiredItem> expire_rentals(CharacterRecord& c, std::time_t now) {
  std::vector<ExpiredItem> out;
  for (const auto& [loc, it] : c.inventory.all_items()) {
    if (it.param_c == 0 || static_cast<std::time_t>(it.param_c) > now) continue;
    out.push_back(ExpiredItem{loc, it});
    c.inventory.at(loc.container, loc.slot)->reset();
  }
  return out;
}

}  // namespace fc::world
