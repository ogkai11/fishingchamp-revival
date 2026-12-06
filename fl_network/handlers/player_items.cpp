#include "fl_network/handlers/player_items.h"

#include "engine/core/log.h"

namespace fc::net {

ItemData item_from_wire(std::int32_t serial, std::int32_t key, std::uint8_t count, std::uint32_t param_c,
                        std::uint16_t w0, std::uint16_t w1, std::uint16_t w2, std::uint16_t w3,
                        std::uint32_t durability) {
  // [1] key, = (u8)rec[2], [3]
  // rec[0] serial, durability, = (i16)
  // (i16) = (i16) = (i16). ItemMoveReply
  // and AddItemListNotify read their records the same way.
  ItemData d;
  d.item_key = key;
  d.count = count;
  d.param_c = param_c;
  d.serial = serial;
  d.b10 = 0;
  d.durability = static_cast<std::int32_t>(durability);
  d.stat_e = 0;
  d.stat_a = static_cast<std::int16_t>(w0);  // [7]
  d.stat_b = static_cast<std::int16_t>(w2);  // [8]
  d.stat_c = static_cast<std::int16_t>(w1);  // [9]
  d.stat_d = static_cast<std::int16_t>(w3);  // [10]
  return d;
}

void set_bag_item(GameGlobals& g, ClientApp& app, int container, int slot, const ItemData& in) {
  if (container < 0 || container >= static_cast<int>(g.player.bags.size()) || slot < 0 ||
      slot >= PlayerInfo::kBagItems) {
    fc::log::linef("[net] bag item out of range: container {} slot {}", container, slot);
    return;  // the original writes out of bounds here
  }
  ItemData& dst = g.player.bags[static_cast<std::size_t>(container)][static_cast<std::size_t>(slot)];
  if (in.item_key == 0) {
    dst = ItemData{};  // key 0 clears the whole 0x78-byte entry
    return;
  }
  dst.item_key = in.item_key;
  dst.serial = in.serial;
  dst.count = in.count;
  dst.durability = in.durability;
  dst.param_c = in.param_c;
  if (category_uses_wire_stats(in.item_key)) {
    dst.stat_b = in.stat_b;
    dst.stat_d = in.stat_d;
    dst.stat_c = in.stat_c;
    dst.stat_a = in.stat_a;
    dst.stat_e = 0;
    return;
  }
  const ItemStats s = app.item_stats(in.item_key).value_or(ItemStats{});
  dst.stat_b = s.b;
  dst.stat_d = s.d;
  dst.stat_c = s.c;
  dst.stat_a = s.a;
  dst.stat_e = s.e;
}

void set_equipment_item(GameGlobals& g, ClientApp& app, int slot, const ItemData& in, bool wear) {
  if (slot < 0 || slot >= static_cast<int>(g.player.equipment.size())) return;
  ItemData& dst = g.player.equipment[static_cast<std::size_t>(slot)];
  if (in.item_key == 0) {
    dst.count = 0;
    dst.item_key = 0;
    dst.serial = 0;
    dst.stat_b = 0;
    dst.stat_d = 0;
    dst.stat_e = 0;
    dst.stat_c = 0;
    dst.stat_a = 0;
    dst.durability = 0;
    if (wear) app.wear_item(0, slot);  // take the part off
    return;
  }
  dst.item_key = in.item_key;
  dst.serial = in.serial;
  dst.count = in.count;
  dst.param_c = in.param_c;
  if (!category_uses_wire_stats(in.item_key)) {
    const ItemStats s = app.item_stats(in.item_key).value_or(ItemStats{});
    dst.stat_b = s.b;
    dst.stat_d = s.d;
    dst.stat_c = s.c;
    dst.stat_a = s.a;
    dst.stat_e = s.e;
    dst.durability = in.durability;
  } else {
    dst.stat_b = in.stat_b;
    dst.stat_d = in.stat_d;
    dst.stat_c = in.stat_c;
    dst.stat_a = in.stat_a;
    dst.stat_e = 0;
    // durability is not written for categories 1..6 (it keeps the cleared 0)
  }
  if (wear) app.wear_item(in.item_key, slot);
}

void set_quick_slot(GameGlobals& g, int slot, const ItemData& in) {
  if (slot < 0 || slot >= static_cast<int>(g.player.quick_slots.size())) return;
  ItemData& dst = g.player.quick_slots[static_cast<std::size_t>(slot)];  // slot * 0x78
  if (in.item_key == 0) {
    dst = ItemData{};
    return;
  }
  dst = in;
}

void set_cash_item(GameGlobals& g, int slot, const ItemData& in) {
  if (slot < 0 || slot >= CashBag::kItems) return;
  g.cash_bag.items[static_cast<std::size_t>(slot)] = in.item_key == 0 ? ItemData{} : in;
}

void set_fish(std::array<FishEntry, PlayerInfo::kBagItems>& list, int slot, const std::string& date,
              std::uint32_t value, float length, std::int32_t fish_id, std::uint32_t time) {
  if (slot < 0 || slot >= PlayerInfo::kBagItems) return;
  FishEntry& e = list[static_cast<std::size_t>(slot)];
  if (fish_id == -1) {
    e = FishEntry{};
    return;
  }
  e.fish_id = fish_id;
  e.length_cm = length;
  e.value = value;
  e.caught_time = time;
  e.date = date;
}

void set_bag_capacity(GameGlobals& g, ClientApp& app, int container, std::uint8_t cap) {
  g.player.bag_capacity[static_cast<std::size_t>(container)] = cap;  // c * 0x1774
  const int rows = (static_cast<int>(cap) - 1) / 4 - 2;
  if (container == 1) {
    app.ui_broadcast(0x2082113, 5, rows, 0);
    return;
  }
  if (container == 2) {
    app.ui_broadcast(0x2082108, 5, rows, 0);
  } else if (container != 4) {
    return;
  }
  app.ui_broadcast(0x2082145, 5, rows, 0);
}

void set_equipment_durability(GameGlobals& g, int slot, std::int32_t durability) {
  if (slot < 0 || slot >= static_cast<int>(g.player.equipment.size())) return;  // (slot & 0xFF) * 0x78
  g.player.equipment[static_cast<std::size_t>(slot)].durability = durability;
}

}  // namespace fc::net
