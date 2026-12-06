// WorldService, phase W3: the item requests (move, buy, sell, sell all fish), the item pushes
// (ItemListNotify, FishListNotify, UpdateGoldNotify, ChangeDurabilityNotify), the starter kit
// and the server half of the cast pre-checks. The rules themselves are in world/shop.* and
// world/inventory.*; docs/server_rules.md §5 documents them.
#include <algorithm>
#include <format>

#include "engine/core/log.h"
#include "engine/core/text.h"
#include "fl_data/game_data.h"
#include "fl_network/generated/messages.h"
#include "world/catch_map.h"
#include "world/world_service.h"

namespace fc::world {

namespace msg = fc::net::msg;

namespace {

void wlog(std::string_view text) { fc::log::line(std::string("[world] ") + std::string(text)); }

template <class... Args>
void wlogf(std::format_string<Args...> fmt, Args&&... args) {
  wlog(std::format(fmt, std::forward<Args>(args)...));
}

// The wire record of ItemListNotify / AddItemListNotify (deserializer): serial, key,
// count, param_c, the four u16 stats (ITEM v4c, v50, v54, v58 in this order, A-W3-09),
// durability, container, slot.
msg::ItemListNotify::ItemsEntry list_record(const ItemLocation& loc, const ItemInstance& it) {
  msg::ItemListNotify::ItemsEntry e;
  e.serial = static_cast<std::int32_t>(it.uid);
  e.item_key = static_cast<std::int32_t>(it.key);
  e.count_or_flag = it.count;
  e.param_c = it.param_c;
  e.stat_a = it.stats[0];
  e.stat_b = it.stats[1];
  e.stat_c = it.stats[2];
  e.stat_d = it.stats[3];
  e.durability = it.durability;
  e.container = static_cast<std::uint8_t>(loc.container);
  e.slot = static_cast<std::uint8_t>(loc.slot);
  return e;
}

}  // namespace

// ---------------------------------------------------------------- registration

void WorldService::register_item_handlers() {
  using net::Connection;
  auto game = [this](Connection& c) {
    if (&c == &game_conn_) return true;
    wlog("request on the wrong connection ignored");
    return false;
  };
  packets_.replace_handler<msg::ItemMoveReq>([this, game](Connection& c, msg::ItemMoveReq& m) {
    if (game(c)) on_item_move_req(m);
  });
  packets_.replace_handler<msg::ItemBuyReq>([this, game](Connection& c, msg::ItemBuyReq& m) {
    if (game(c)) on_item_buy_req(m);
  });
  packets_.replace_handler<msg::ItemSellReq>([this, game](Connection& c, msg::ItemSellReq& m) {
    if (game(c)) on_item_sell_req(m);
  });
  packets_.replace_handler<msg::SellAllFishReq>([this, game](Connection& c, msg::SellAllFishReq&) {
    if (game(c)) on_sell_all_fish_req();
  });
  // PLACEHOLDER until W4: only the item side of a cast (W4 replaces this registration with the
  // full ThrowCork rule and calls check_cast()).
  packets_.replace_handler<msg::ThrowCorkReq>([this, game](Connection& c, msg::ThrowCorkReq& m) {
    if (game(c)) on_throw_cork_req(m);
  });
}

// ---------------------------------------------------------------- helpers

std::uint32_t WorldService::next_item_uid() { return profile_.next_item_uid++; }

ShopContext WorldService::shop_context() {
  ShopContext ctx;
  ctx.data = config_.data;
  ctx.rules = &config_.rules;
  ctx.map_index = session_.in_zone ? session_.map_index : -1;
  ctx.next_uid = [this] { return next_item_uid(); };
  ctx.ping_bonus = cash_->ping_bonus();  // L5: +20% fish price
  ctx.bonus_fraction = config_.rules.cash.bonus_fraction;
  return ctx;
}

Inventory* WorldService::active_inventory() {
  CharacterRecord* c = selected();
  return c ? &c->inventory : nullptr;
}

// ASSUMPTION A-W3-01: a new character wears a level-1 rod of its avatar, 20 baits, a float and
// a hook (data/world_rules.json items.starter_kit) and keeps the starting 1000 ping (A-W2-09).
void WorldService::give_starter_kit(CharacterRecord& c) {
  c.inventory = Inventory{};
  c.has_inventory = true;
  for (const StarterItem& s : config_.rules.starter_kit) {
    std::uint32_t key = s.key;
    if (s.avatar_byte) key = (key & 0xFF00FFu) | (static_cast<std::uint32_t>(c.slot & 0xFF) << 8);
    ItemInstance it;
    std::optional<ItemInfo> info;
    if (config_.data) info = item_info(config_.data->items.items, key);
    if (info) {
      it = make_item(*info, next_item_uid(), s.count);
    } else {
      if (config_.data) wlogf("starter kit: ITEM {:06x} not in ITEM.FOB, given without its stats", key);
      it.uid = next_item_uid();
      it.key = key;
      it.count = static_cast<std::uint8_t>(s.count);
    }
    if (s.equip_slot >= kEquipFirst && s.equip_slot <= kEquipLast) {
      c.inventory.equipment(s.equip_slot) = it;
      continue;
    }
    const int bag = home_container(key_category(key));
    const int slot = c.inventory.free_slot(bag, container_capacity(config_.rules, bag));
    if (slot >= 0) *c.inventory.at(bag, slot) = it;
  }
  wlogf("starter kit for '{}': {} item(s)", text::cp949_to_utf8(c.name), c.inventory.all_items().size());
}

void WorldService::send_item_list(const CharacterRecord& c, bool equipment_only) {
  msg::ItemListNotify items;
  items.char_slot = static_cast<std::uint8_t>(c.slot);
  for (const auto& [loc, it] : c.inventory.all_items()) {
    if (equipment_only && loc.container != kEquipment) continue;
    items.items.push_back(list_record(loc, it));
  }
  send(game_conn_, items);
}

void WorldService::send_fish_list(const CharacterRecord& c) {
  msg::FishListNotify l;  // category 3 -> keep-net
  const auto& net = c.inventory.keep_net();
  for (std::size_t s = 0; s < net.size(); ++s) {
    if (!net[s]) continue;
    msg::FishListNotify::FishEntry e;
    e.uid = net[s]->uid;
    e.fish_id = net[s]->fish_id;
    e.length_cm = net[s]->length_cm;
    e.caught_time = net[s]->caught_time;
    e.value = catch_map_wire(net[s]->caught_map);  // L11: the place caught (A-L11-01)
    e.category = kKeepNet;
    e.slot = static_cast<std::uint8_t>(s);
    l.fish.push_back(e);
  }
  send(game_conn_, l);
}

void WorldService::send_gold(const CharacterRecord& c) {
  msg::UpdateGoldNotify gold;
  gold.gold = c.gold;
  gold.second_currency = cash_balance();  // L5: the account's offline cash
  send(game_conn_, gold);
}

// ---------------------------------------------------------------- requests

// ItemBuyReq {key, qty, ""} -> ItemBuyReply. The generated field names of ItemBuyReply are
// shifted (messages.json named them before the handler was read); by the handler the
// wire order is: status, container, slot, uid, item key
// count. docs/protocol.md "W3 notes".
void WorldService::on_item_buy_req(const net::Message& base) {
  const auto& m = static_cast<const msg::ItemBuyReq&>(base);
  CharacterRecord* c = selected();
  BuyResult r;
  if (c && session_.in_zone) r = buy_item(*c, shop_context(), static_cast<std::uint32_t>(m.shop_item_key), m.qty);
  msg::ItemBuyReply reply;
  reply.status = static_cast<std::uint8_t>(r.status);
  if (r.status == kBuyOk) {
    reply.new_item_uid = static_cast<std::uint8_t>(r.where.container);  // container
    reply.item_key = static_cast<std::uint8_t>(r.where.slot);
    reply.qty = static_cast<std::int32_t>(r.item.uid);
    reply.container = static_cast<std::int32_t>(r.item.key);            // item key
    reply.slot = r.item.count;
  }
  send(game_conn_, reply);
  wlogf("ItemBuy {:06x} x{}: status {}{}", static_cast<std::uint32_t>(m.shop_item_key), m.qty, r.status,
        r.status == kBuyOk ? std::format(" -> {}/{}, {} ping", r.where.container, r.where.slot, r.price) : "");
  if (r.status != kBuyOk) return;
  save();
  send_gold(*c);  // the reply carries no gold
}

// ItemSellReq {container, slot, uid, qty} -> ItemSellReply {status, container, slot, gold, cash}.
void WorldService::on_item_sell_req(const net::Message& base) {
  const auto& m = static_cast<const msg::ItemSellReq&>(base);
  CharacterRecord* c = selected();
  SellResult r;
  if (c && session_.in_zone) r = sell_item(*c, shop_context(), m.container, m.slot, static_cast<std::uint32_t>(m.item_uid));
  msg::ItemSellReply reply;
  reply.status = static_cast<std::uint8_t>(r.status);
  reply.container_kind = m.container;
  reply.slot_or_qty = m.slot;
  reply.gold = c ? c->gold : 0;
  reply.second_currency = cash_balance();  // L5
  send(game_conn_, reply);
  wlogf("ItemSell {}/{} uid {}: status {}, +{} ping", m.container, m.slot, m.item_uid, r.status, r.paid);
  if (r.status == kSellOk) save();
}

// RepaireItemReq {item key, container, slot} (the rod, 5/8) -> RepaireItemReply
// {status, item serial} (FIX2; client matches the serial against equipment slots 8..12
// and sets that item's durability to ITEM). Status 2 when there is nothing to repair (no
// such item, no max durability, already full), 4 when the price (repair_price) is more than the
// character's ping; on 1 the ping is taken and UpdateGoldNotify follows (A-FIX2-05).
void WorldService::on_repair_item_req(const net::Message& base) {
  const auto& m = static_cast<const msg::RepaireItemReq&>(base);
  CharacterRecord* c = selected();
  msg::RepaireItemReply reply;
  reply.status = kRepairNotNeeded;
  std::int32_t price = 0;
  std::optional<ItemInstance>* item = nullptr;
  if (c && session_.in_zone && m.container == kEquipment && m.slot >= kEquipRod && m.slot <= 12) {
    item = &c->inventory.equipment(m.slot);
  }
  std::optional<ItemInfo> info;
  if (item && *item && (*item)->key == static_cast<std::uint32_t>(m.item_uid) && config_.data) {
    info = item_info(config_.data->items.items, (*item)->key);
  }
  if (info && info->durability > 0 && (*item)->durability < info->durability) {
    price = repair_price(info->durability, (*item)->durability, info->buy);
    if (price > c->gold) {
      reply.status = kRepairNoMoney;
    } else {
      c->gold -= price;
      (*item)->durability = info->durability;
      reply.status = kRepairOk;
      reply.gold = static_cast<std::int32_t>((*item)->uid);  // field 2 is the item serial
    }
  }
  send(game_conn_, reply);
  wlogf("RepairItem {:06x} {}/{}: status {}{}", static_cast<std::uint32_t>(m.item_uid), m.container, m.slot,
        reply.status, reply.status == kRepairOk ? std::format(", {} ping, durability {}", price, info->durability) : "");
  if (reply.status != kRepairOk) return;
  save();
  send_gold(*c);
}

// SellAllFishReq {} -> SellAllFishReply {1, count, gold, cash} (empties the keep-net).
void WorldService::on_sell_all_fish_req() {
  CharacterRecord* c = selected();
  msg::SellAllFishReply reply;
  if (!c || !session_.in_zone) {
    reply.status = 0;  // "SELL_ALLFISH FAIL" (the client still clears `count` slots: 0 here)
    send(game_conn_, reply);
    return;
  }
  const SellAllResult r = sell_all_fish(*c, shop_context());
  reply.status = static_cast<std::uint8_t>(r.status);
  reply.fish_count = static_cast<std::uint8_t>(r.count);
  reply.gold = c->gold;
  reply.second_currency = cash_balance();  // L5
  send(game_conn_, reply);
  wlogf("SellAllFish: {} fish, +{} ping", r.count, r.paid);
  save();
}

// ItemMoveReq {c1, s1, c2, s2} -> ItemMoveReply {status, record at (c1, s1), record at (c2, s2)}.
// Always answered: the reply frees the client's send-limiter slot 0.
void WorldService::on_item_move_req(const net::Message& base) {
  const auto& m = static_cast<const msg::ItemMoveReq&>(base);
  CharacterRecord* c = selected();
  MoveResult r;
  r.a = {m.from_container, m.from_slot};
  r.b = {m.to_container, m.to_slot};
  if (c && session_.in_zone) r = move_item(*c, shop_context(), m.from_container, m.from_slot, m.to_container, m.to_slot);
  msg::ItemMoveReply reply;  // field offsets: messages.json / deserializer
  reply.f0 = static_cast<std::uint8_t>(r.status);
  reply.f1 = static_cast<std::uint8_t>(r.a.container);
  reply.f2 = static_cast<std::uint8_t>(r.a.slot);
  if (r.at_a) {
    reply.f3 = static_cast<std::int32_t>(r.at_a->uid);
    reply.f4 = static_cast<std::int32_t>(r.at_a->key);
    reply.f5 = r.at_a->count;
    reply.f6 = r.at_a->param_c;
    reply.f7 = r.at_a->stats[0];
    reply.f8 = r.at_a->stats[1];
    reply.f9 = r.at_a->stats[2];
    reply.f10 = r.at_a->stats[3];
    reply.f11 = r.at_a->durability;
  }
  reply.f12 = static_cast<std::uint8_t>(r.b.container);
  reply.f13 = static_cast<std::uint8_t>(r.b.slot);
  if (r.at_b) {
    reply.f14 = static_cast<std::int32_t>(r.at_b->uid);
    reply.f15 = static_cast<std::int32_t>(r.at_b->key);
    reply.f16 = r.at_b->count;
    reply.f17 = r.at_b->param_c;
    reply.f18 = r.at_b->stats[0];
    reply.f19 = r.at_b->stats[1];
    reply.f20 = r.at_b->stats[2];
    reply.f21 = r.at_b->stats[3];
    reply.f22 = r.at_b->durability;
  }
  send(game_conn_, reply);
  wlogf("ItemMove {}/{} <-> {}/{}: status {}{}", m.from_container, m.from_slot, m.to_container, m.to_slot, r.status,
        r.refusal_text ? std::format(" (client text 0x{:X})", r.refusal_text) : "");
  if (r.status == kMoveOk) save();
}

// ---------------------------------------------------------------- cast and durability

int WorldService::check_cast() const {
  const CharacterRecord* c = selected();
  if (!c) return 0x77;
  const Inventory& inv = c->inventory;
  // order: slots 10, 11, 12 occupied, then the rod's durability >= 1.
  const auto& bait = inv.equipment(kEquipBait);
  if (!bait || bait->count < 1) return 0x16;
  if (!inv.equipment(kEquipFloat)) return 0x17;
  if (!inv.equipment(kEquipHook)) return 0x18;
  const auto& rod = inv.equipment(kEquipRod);
  if (!rod) return 0x77;  // "Fishing rod not equipped." (the client checks the rod model)
  if (rod->durability < 1) return 0xFB;
  if (inv.keep_net_count() >= config_.rules.keep_net) return 0x1E;  // GAMEIN 0x1E, A-W3-08
  return 0;
}

void WorldService::on_throw_cork_req(const net::Message& base) {
  const auto& m = static_cast<const msg::ThrowCorkReq&>(base);
  const int why = session_.in_zone ? check_cast() : 0x77;
  msg::ThrowCorkReply r;  // 1 = the cork lands; anything else does nothing
  r.status = why == 0 ? 1 : 0;
  send(game_conn_, r);
  wlogf("ThrowCork ({:.2f}, {:.2f}, {:.2f}): {}", m.cast_x, m.cast_z, m.power,
        why == 0 ? std::string("accepted (bite rules: W4)") : std::format("refused, GAMEIN 0x{:X}", why));
}

bool WorldService::wear_rod(int amount) {
  CharacterRecord* c = selected();
  if (!c) return false;
  auto& rod = c->inventory.equipment(kEquipRod);
  if (!rod) return false;
  const std::int64_t d = std::max<std::int64_t>(0, static_cast<std::int64_t>(rod->durability) - std::max(amount, 0));
  rod->durability = static_cast<std::uint32_t>(d);
  msg::ChangeDurabilityNotify n;  // equipment slot's durability; 0 -> box 0xFB
  n.container = kEquipment;
  n.slot = kEquipRod;
  n.durability = rod->durability;
  send(game_conn_, n);
  wlogf("rod durability {}", rod->durability);
  save();
  return true;
}

int WorldService::add_fish_to_keep_net(std::uint32_t fish_id, float length_cm, std::uint32_t caught_time,
                                       std::int32_t caught_map) {
  CharacterRecord* c = selected();
  if (!c) return -1;
  FishInstance f;
  f.uid = next_item_uid();
  f.fish_id = fish_id;
  f.length_cm = length_cm;
  f.caught_time = caught_time;
  f.caught_map = caught_map;  // L11 (A-L11-01)
  const int slot = c->inventory.add_fish(f, config_.rules.keep_net);
  if (slot >= 0) save();
  return slot;
}

}  // namespace fc::world
