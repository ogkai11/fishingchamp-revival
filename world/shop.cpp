#include "world/shop.h"

#include <algorithm>
#include <limits>

#include "fl_data/game_data.h"

namespace fc::world {

namespace {

std::optional<ItemInfo> info_of(const ShopContext& ctx, std::uint32_t key) {
  if (!ctx.data) return std::nullopt;
  return item_info(ctx.data->items.items, key);
}

bool fits_container(const ShopContext& ctx, const ItemInstance& it, int container) {
  const auto info = info_of(ctx, it.key);
  if (!info) return false;
  // L3: a bag also takes what the temporary inventory's "take" puts there (A-L3-10).
  return home_container(info->category) == container || temp_take_container(info->category) == container;
}

void credit(CharacterRecord& c, std::uint64_t amount) {
  const std::int64_t v = static_cast<std::int64_t>(c.gold) + static_cast<std::int64_t>(amount);
  c.gold = static_cast<std::int32_t>(std::min<std::int64_t>(v, std::numeric_limits<std::int32_t>::max()));
}

}  // namespace

std::uint32_t fish_sale_price(const ShopContext& ctx, std::uint32_t value) {
  if (!ctx.ping_bonus) return value;
  const float bonus = static_cast<float>(static_cast<std::int32_t>(value)) * ctx.bonus_fraction;  // single precision
  return value + static_cast<std::uint32_t>(static_cast<std::int32_t>(bonus));                   // _ftol truncates
}

std::uint32_t keep_net_fish_price(const ShopContext& ctx, const FishInstance& f) {
  if (!ctx.data || !ctx.rules) return 0;
  const data::FishRecord* rec = ctx.data->items.fish.find(static_cast<std::uint16_t>(f.fish_id));
  if (!rec) return 0;
  return fish_sale_price(ctx, catch_value(ctx.rules->fishing, rec->fl5108(), rec->fl5105(), f.length_cm));
}

std::int32_t repair_price(std::int64_t max_durability, std::int64_t durability, std::uint32_t price) {
  // (unsigned price) * 0.01f / (x87: double here)
  if (max_durability == 0) return 1;  // 0 / 0 or x / 0 -> NaN / inf: C0 -> 1
  const double per = static_cast<double>(price) * static_cast<double>(0.01f) / static_cast<double>(max_durability);
  const double v = per * static_cast<double>(max_durability - durability);
  if (!(v >= 0.0)) return 1;
  return static_cast<std::int32_t>(v);  // _ftol truncates
}

int container_capacity(const WorldRules& rules, int container) {
  switch (container) {
    case kBag1: return rules.bag1;
    case kBag2: return rules.bag2;
    case kBag4: return rules.bag4;
    case kKeepNet: return rules.keep_net;
    case kEquipment: return kEquipRecords;
    case kQuickSlots: return kQuickRecords;
    case kCashBag: return kCashRecords;
    case kTempInven: return kTempRecords;  // L3 (moves out of it only)
    default: return 0;
  }
}

ItemInstance make_item(const ItemInfo& info, std::uint32_t uid, int count) {
  ItemInstance it;
  it.uid = uid;
  it.key = info.key;
  it.count = static_cast<std::uint8_t>(std::clamp(count, 1, 255));
  // a bought item gets durability ITEM only when its category is 8 (rod).
  it.durability = info.category == kEquipRod ? info.durability : 0;
  it.stats = info.stats;
  return it;
}

const data::ShopRecord* find_shop_record(const data::GameData& data, int avatar_slot, int map_index,
                                         std::uint32_t key) {
  // zone = avatar slot - 1 -> EORI / SOMI / KINYO / SENA (kShopZones[0..3]).
  const int zone = avatar_slot - 1;
  if (zone < 0 || zone > 3) return nullptr;
  for (const data::ShopRecord& r : data.shops[static_cast<std::size_t>(zone)].records) {
    // keeps only the records whose +4 low byte is the current map index.
    if ((r.map_index & 0xFF) == static_cast<std::uint32_t>(map_index) && r.item_key == key) return &r;
  }
  return nullptr;
}

// ItemBuyReq {key = shop record, qty} (senders: qty is the
// shop record's byte (1 in every shipped record) or a typed count 1..250).
BuyResult buy_item(CharacterRecord& c, const ShopContext& ctx, std::uint32_t key, int qty) {
  BuyResult r;
  if (!ctx.data || !ctx.rules || ctx.map_index < 0) return r;  // 0: not in a zone
  const auto info = info_of(ctx, key);
  if (!info || !find_shop_record(*ctx.data, c.slot, ctx.map_index, key)) {
    r.status = kBuyBadItem;  // 2 BAD_ITEMID: not sold here (A-W3-02)
    return r;
  }
  if (info->avatar != 0 && info->avatar != c.slot) {
    r.status = kBuyNotAvatar;  // 4 NOT_AVATAR
    return r;
  }
  if (info->is_cash) return r;  // 0: cash items belong to the cash shop (phase L5), A-W3-02
  const bool stackable = info->stack > 1;
  const int max_stack = std::min(info->stack > 1 ? ctx.rules->stack_max : 1, 255);
  if (qty < 1 || qty > ctx.rules->buy_qty_max || (!stackable && qty != 1)) return r;  // 0
  if (info->level > c.level) {
    r.status = kBuyLevelTooLow;  // 6: ITEM (the level the client checks before wearing)
    return r;
  }
  const std::uint64_t price = static_cast<std::uint64_t>(info->buy) * static_cast<std::uint64_t>(qty);
  if (price > static_cast<std::uint64_t>(std::max(c.gold, 0))) {
    r.status = kBuyNoMoney;  // 3: price = ITEM x qty, as the shop UI shows it
    return r;
  }
  const int container = home_container(info->category);
  const int cap = container_capacity(*ctx.rules, container);
  Inventory& inv = c.inventory;
  int slot = stackable ? inv.stack_slot(container, cap, key, qty, max_stack) : -1;
  if (slot < 0) slot = inv.free_slot(container, cap);
  if (slot < 0 || qty > max_stack) {
    r.status = kBuyInventoryFull;  // 5
    return r;
  }
  auto& dst = *inv.at(container, slot);
  if (dst) {
    dst->count = static_cast<std::uint8_t>(dst->count + qty);  // stacked onto the same uid
  } else {
    dst = make_item(*info, ctx.next_uid(), qty);
  }
  c.gold -= static_cast<std::int32_t>(price);
  r.status = kBuyOk;
  r.where = {container, slot};
  r.item = *dst;
  r.price = static_cast<std::uint32_t>(price);
  return r;
}

// ItemSellReq {container, slot, uid, qty}: the client clears the whole slot on status 1
// (writes an empty record), so the whole stack is sold (A-W3-06).
SellResult sell_item(CharacterRecord& c, const ShopContext& ctx, int container, int slot, std::uint32_t uid) {
  SellResult r;
  r.where = {container, slot};
  if (!ctx.data || !ctx.rules) return r;
  Inventory& inv = c.inventory;
  if (container == kKeepNet) {  // one fish from the keep-net
    if (slot < 0 || slot >= static_cast<int>(inv.keep_net().size())) return r;
    auto& f = inv.keep_net()[static_cast<std::size_t>(slot)];
    if (!f || f->uid != uid) return r;
    r.paid = keep_net_fish_price(ctx, *f);  // L11: priced now; L5: +20% with the ping bonus
    f.reset();
    credit(c, r.paid);
    r.status = kSellOk;
    return r;
  }
  if (container != kBag1 && container != kBag2 && container != kBag4 && container != kCashBag) {
    r.status = kSellRefused;  // equipment and quick slots: unequip first (A-W3-06)
    return r;
  }
  auto* p = inv.at(container, slot);
  if (!p || !*p || (*p)->uid != uid) return r;
  const auto info = info_of(ctx, (*p)->key);
  if (!info || info->is_cash || info->sell == 0) {
    r.status = kSellRefused;  // "This item can not be sold." (GAMEIN 0x13)
    return r;
  }
  r.paid = info->sell * static_cast<std::uint32_t>((*p)->count);  // ITEM per unit
  p->reset();
  credit(c, r.paid);
  r.status = kSellOk;
  return r;
}

// SellAllFishReq: every keep-net fish at its sell price, computed now from FISH.FOB and its length
// (L11, A-L11-01; before L11 the price was stored in the record).
SellAllResult sell_all_fish(CharacterRecord& c, const ShopContext& ctx) {
  SellAllResult r;
  std::uint64_t sum = 0;
  for (auto& f : c.inventory.keep_net()) {
    if (!f) continue;
    sum += keep_net_fish_price(ctx, *f);  // L11: priced now; L5: +20% with the ping bonus
    ++r.count;
    f.reset();
  }
  r.paid = static_cast<std::uint32_t>(std::min<std::uint64_t>(sum, std::numeric_limits<std::int32_t>::max()));
  credit(c, sum);
  return r;
}

// ItemMoveReq {c1, s1, c2, s2}: the two places swap their content (the client sends both
// orders, e.g. (5, slot, 7, 0) and (7, 0, 6, slot), and the reply
// carries both records). Every item must fit the place it lands in (A-W3-03).
MoveResult move_item(CharacterRecord& c, const ShopContext& ctx, int c1, int s1, int c2, int s2) {
  MoveResult r;
  r.a = {c1, s1};
  r.b = {c2, s2};
  if (!ctx.rules) return r;
  Inventory& inv = c.inventory;
  auto* pa = inv.at(c1, s1);
  auto* pb = inv.at(c2, s2);
  if (!pa || !pb || pa == pb) return r;
  if (s1 >= container_capacity(*ctx.rules, c1) || s2 >= container_capacity(*ctx.rules, c2)) return r;
  if (!*pa && !*pb) return r;
  // Does `it` fit the place (container, slot)?
  auto fits = [&](const std::optional<ItemInstance>& it, int container, int slot) {
    if (!it) return true;
    const auto info = info_of(ctx, it->key);
    if (!info) return false;
    switch (container) {
      case kEquipment:
        if (const int t = equip_refusal(*info, slot, c.slot, c.level); t != 0) {
          r.refusal_text = t;
          return false;
        }
        return true;
      case kQuickSlots:  // use kinds 0x11/0x12 are refused (GAMEIN 0xE0)
        // (L5, A-L5-01: food/cash items, categories 17 and 20+, now live in bag 4, not in 7)
        if ((info->category != 17 && info->category < 20) || info->use_kind == 0x11 || info->use_kind == 0x12) {
          r.refusal_text = 0xE0;
          return false;
        }
        return true;
      case kCashBag:  // the mouse-cursor item takes anything (swaps (5, s) <-> (7, 0))
        return true;
      case kTempInven:  // L3: nothing is moved INTO the temporary record (only the server fills it)
        return false;
      default:  // bags 1, 2, 4: only the item's own bag (A-W3-04)
        return fits_container(ctx, *it, container);
    }
  };
  if (!fits(*pa, c2, s2) || !fits(*pb, c1, s1)) return r;
  std::swap(*pa, *pb);
  r.status = kMoveOk;
  r.at_a = *pa;
  r.at_b = *pb;
  return r;
}

}  // namespace fc::world
