#include "world/cash_shop.h"

#include <algorithm>

#include "fl_data/game_data.h"

namespace fc::world {

const data::CashShopRecord* find_cash_record(const data::GameData& data, int avatar, std::uint32_t key, int column) {
  const int zone = avatar - 1;  // EORI / SOMI / KINYO / SENA, the avatar's own file
  if (zone < 0 || zone > 3) return nullptr;
  for (const auto& r : data.cash_shops[static_cast<std::size_t>(zone)].records) {
    if (r.v20 == key && static_cast<int>(r.column & 0xFF) == column) return &r;
  }
  return nullptr;
}

std::uint32_t rental_expiry(std::time_t now, int days) {
  if (days <= 0) return 0;
  return static_cast<std::uint32_t>(now + static_cast<std::time_t>(days) * 86400);
}

std::optional<ItemLocation> find_place(const Inventory& inv, const WorldRules& rules, const ItemInfo& info, int count,
                                       std::uint32_t expiry, std::optional<ItemLocation> skip) {
  const int bag = home_container(info.category);
  const int cap = container_capacity(rules, bag);
  // Stacking like the NPC shop (A-W3-05): stackable items (ITEM > 1) up to items.stack_max
  // units per record; a rental never stacks (its expiry is per record).
  const bool stackable = info.stack > 1 && expiry == 0;
  const int max_stack = std::min(stackable ? rules.stack_max : 1, 255);
  if (count < 1 || count > max_stack) return std::nullopt;
  auto skipped = [&](int s) { return skip && skip->container == bag && skip->slot == s; };
  if (stackable) {
    for (int s = 0; s < cap; ++s) {
      if (skipped(s)) continue;
      const auto* p = inv.at(bag, s);
      if (p && *p && (*p)->key == info.key && (*p)->param_c == 0 && (*p)->count + count <= max_stack)
        return ItemLocation{bag, s};
    }
  }
  for (int s = 0; s < cap; ++s) {
    const auto* p = inv.at(bag, s);
    if (p && (!*p || skipped(s))) return ItemLocation{bag, s};
  }
  return std::nullopt;
}

ItemInstance put_item(Inventory& inv, const ItemLocation& at, const ItemInfo& info, int count, std::uint32_t expiry,
                      const UidSource& next_uid) {
  auto& dst = *inv.at(at.container, at.slot);
  if (dst && dst->key == info.key && dst->param_c == 0 && expiry == 0) {
    dst->count = static_cast<std::uint8_t>(dst->count + count);  // onto the same uid
  } else {
    dst = make_item(info, next_uid ? next_uid() : 0, count);  // rods: ITEM durability
    dst->param_c = expiry;
  }
  return *dst;
}

CashBuyResult cash_buy(CharacterRecord& c, CashAccount& acct, const CashShopContext& ctx, std::uint32_t key, int column) {
  CashBuyResult r;
  if (!ctx.data || !ctx.rules || !ctx.rules->cash.enabled) return r;
  const data::CashShopRecord* rec = find_cash_record(*ctx.data, c.slot, key, column);
  const auto info = item_info(ctx.data->items.items, key);
  if (!rec || !info) return r;  // 0: not sold to this avatar (silent, case 0)
  // An item made for another avatar cannot be worn; the KINYO/SENA files list some.
  if (info->avatar != 0 && info->avatar != c.slot) return r;
  const std::int64_t price = rec->v18;  // (the price compares with the cash)
  const int qty = std::max<int>(1, rec->b24);  // (1, 20, 50, 100)
  const int days = static_cast<int>(rec->v10);  // (7, 30; 0 = permanent)
  if (price <= 0) return r;
  if (acct.balance < price) {
    r.status = kCashBuyNoCash;
    return r;
  }
  const std::uint32_t expiry = rental_expiry(ctx.now, days);
  const auto at = find_place(c.inventory, *ctx.rules, *info, qty, expiry);
  if (!at) {
    r.status = kCashBuyBagFull;
    return r;
  }
  r.item = put_item(c.inventory, *at, *info, qty, expiry, ctx.next_uid);
  r.where = *at;
  r.price = price;
  add_cash(acct, ctx.rules->cash, -price);
  r.status = kCashBuyOk;
  return r;
}

bool avatar_creatable(const CashRules& rules, const CashAccount& acct, int avatar) {
  if (!rules.enabled) return true;
  return rules.unlock_of(avatar) == nullptr || acct.unlocked(avatar);
}

std::int64_t unlock_price(const CashRules& rules, const CashAccount& acct, int avatar) {
  const CharacterUnlock* u = rules.unlock_of(avatar);
  if (!u || acct.unlocked(avatar)) return 0;
  return u->price;
}

std::int64_t add_cash(CashAccount& acct, const CashRules& rules, std::int64_t amount) {
  acct.balance = std::clamp<std::int64_t>(acct.balance + amount, 0, rules.max_balance);
  return acct.balance;
}

const LuckyReward* pick_lucky_reward(const CashRules& rules, double u01) {
  std::int64_t total = 0;
  for (const auto& p : rules.lucky_box) total += p.weight;
  if (total <= 0) return nullptr;
  auto x = static_cast<std::int64_t>(u01 * static_cast<double>(total));
  for (const auto& p : rules.lucky_box) {
    if (x < p.weight) return &p;
    x -= p.weight;
  }
  return &rules.lucky_box.back();
}

}  // namespace fc::world
