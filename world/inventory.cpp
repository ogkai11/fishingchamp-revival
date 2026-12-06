#include "world/inventory.h"

#include <cstdint>

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include "fl_data/item_manager.h"
#include "world/catch_map.h"

namespace fc::world {

using nlohmann::json;

// ---------------------------------------------------------------- records

json ItemInstance::to_json() const {
  return json{{"uid", uid},           {"key", key},       {"count", count},
              {"param_c", param_c},   {"durability", durability},
              {"stats", stats}};
}

ItemInstance ItemInstance::from_json(const json& j) {
  ItemInstance i;
  i.uid = j.at("uid").get<std::uint32_t>();
  i.key = j.at("key").get<std::uint32_t>();
  i.count = j.value("count", std::uint8_t{1});
  i.param_c = j.value("param_c", 0u);
  i.durability = j.value("durability", 0u);
  if (j.contains("stats")) i.stats = j.at("stats").get<std::array<std::uint16_t, 4>>();
  return i;
}

json FishInstance::to_json() const {
  return json{{"uid", uid},
              {"fish_id", fish_id},
              {"length_cm", length_cm},
              {"caught_time", caught_time},
              {"map", caught_map}};
}

FishInstance FishInstance::from_json(const json& j) {
  FishInstance f;
  f.uid = j.at("uid").get<std::uint32_t>();
  f.fish_id = j.at("fish_id").get<std::uint32_t>();
  f.length_cm = j.value("length_cm", 0.0f);
  f.caught_time = j.value("caught_time", 0u);
  f.caught_map = catch_map_from_json(j);  // L11: a pre-L11 "value" was the price (A-L11-01)
  return f;
}

// ---------------------------------------------------------------- Inventory

Inventory::Inventory() : keep_net_(kKeepNetRecords) {}

int Inventory::records_of(int container) {
  switch (container) {
    case kBag1:
    case kBag2:
    case kBag4: return kBagRecords;
    case kEquipment: return kEquipRecords;
    case kQuickSlots: return kQuickRecords;
    case kCashBag: return kCashRecords;
    case kTempInven: return kTempRecords;  // L3
    default: return 0;
  }
}

const std::optional<ItemInstance>* Inventory::at(int container, int slot) const {
  if (slot < 0 || slot >= records_of(container)) return nullptr;
  const auto s = static_cast<std::size_t>(slot);
  switch (container) {
    case kBag1: return &bag1_[s];
    case kBag2: return &bag2_[s];
    case kBag4: return &bag4_[s];
    case kEquipment: return &equip_[s];
    case kQuickSlots: return &quick_[s];
    case kCashBag: return &cash_[s];
    case kTempInven: return &temp_[s];  // L3
    default: return nullptr;
  }
}

std::optional<ItemInstance>* Inventory::at(int container, int slot) {
  return const_cast<std::optional<ItemInstance>*>(static_cast<const Inventory*>(this)->at(container, slot));
}

int Inventory::free_slot(int container, int capacity) const {
  const int n = std::min(capacity, records_of(container));
  for (int s = 0; s < n; ++s) {
    if (!*at(container, s)) return s;
  }
  return -1;
}

int Inventory::stack_slot(int container, int capacity, std::uint32_t key, int add, int max_stack) const {
  const int n = std::min(capacity, records_of(container));
  for (int s = 0; s < n; ++s) {
    const auto& it = *at(container, s);
    if (it && it->key == key && static_cast<int>(it->count) + add <= max_stack) return s;
  }
  return -1;
}

int Inventory::keep_net_count() const {
  int n = 0;
  for (const auto& f : keep_net_) n += f ? 1 : 0;
  return n;
}

int Inventory::add_fish(const FishInstance& f, int capacity) {
  const int n = std::min(capacity, static_cast<int>(keep_net_.size()));
  for (int s = 0; s < n; ++s) {
    if (!keep_net_[static_cast<std::size_t>(s)]) {
      keep_net_[static_cast<std::size_t>(s)] = f;
      return s;
    }
  }
  return -1;
}

std::vector<std::pair<ItemLocation, ItemInstance>> Inventory::all_items() const {
  std::vector<std::pair<ItemLocation, ItemInstance>> out;
  for (const int c : {kBag1, kBag2, kBag4, kEquipment, kQuickSlots, kCashBag}) {
    for (int s = 0; s < records_of(c); ++s) {
      if (const auto& it = *at(c, s)) out.push_back({ItemLocation{c, s}, *it});
    }
  }
  return out;
}

json Inventory::to_json() const {
  json items = json::array();
  for (const auto& [loc, it] : all_items()) {
    json j = it.to_json();
    j["container"] = loc.container;
    j["slot"] = loc.slot;
    items.push_back(std::move(j));
  }
  json fish = json::array();
  for (std::size_t s = 0; s < keep_net_.size(); ++s) {
    if (!keep_net_[s]) continue;
    json j = keep_net_[s]->to_json();
    j["slot"] = s;
    fish.push_back(std::move(j));
  }
  json j{{"items", items}, {"keepnet", json{{"count", keep_net_count()}, {"fish", fish}}}};
  if (temp_[0]) j["temp"] = temp_[0]->to_json();  // L3: the pending reward (container 8)
  return j;
}

Inventory Inventory::from_json(const json& j) {
  Inventory inv;
  for (const json& ij : j.value("items", json::array())) {
    const int c = ij.at("container").get<int>();
    const int s = ij.at("slot").get<int>();
    auto* dst = inv.at(c, s);
    if (dst == nullptr) throw std::runtime_error("item at an invalid place " + std::to_string(c) + "/" + std::to_string(s));
    if (*dst) throw std::runtime_error("two items at " + std::to_string(c) + "/" + std::to_string(s));
    *dst = ItemInstance::from_json(ij);
  }
  if (j.contains("keepnet")) {
    for (const json& fj : j.at("keepnet").value("fish", json::array())) {
      const int s = fj.at("slot").get<int>();
      if (s < 0 || s >= kKeepNetRecords) throw std::runtime_error("keep-net slot out of range");
      inv.keep_net_[static_cast<std::size_t>(s)] = FishInstance::from_json(fj);
    }
  }
  if (j.contains("temp") && !j.at("temp").is_null()) inv.temp_[0] = ItemInstance::from_json(j.at("temp"));  // L3
  return inv;
}

// ---------------------------------------------------------------- ITEM.FOB view

ItemInfo item_info(const data::ItemRecord& r) {
  ItemInfo i;
  i.key = r.code;
  i.category = r.key[0];
  i.avatar = r.key[1];
  i.level = r.kind;           // A2 named it "kind" before its use was known
  i.buy = r.v70;
  i.sell = r.v74;
  i.cash_price = r.v6c;
  i.is_cash = r.b68 != 0;
  i.durability = r.v64;
  i.stack = r.w60;
  i.use_kind = r.v78;
  i.stats = {static_cast<std::uint16_t>(r.v4c), static_cast<std::uint16_t>(r.v50),
             static_cast<std::uint16_t>(r.v54), static_cast<std::uint16_t>(r.v58)};
  i.name = r.name;
  return i;
}

std::optional<ItemInfo> item_info(const data::ItemTable& items, std::uint32_t key) {
  if (key == 0) return std::nullopt;
  const int idx = items.find_by_code(key);
  if (idx < 0) return std::nullopt;
  return item_info(items.records[static_cast<std::size_t>(idx)]);
}

// ---------------------------------------------------------------- rules

int home_container(int category) {
  // ASSUMPTION A-W3-04: GameInUI.mpd has three bag windows ("inven cloth back", "inven equip
  // back", "inven somo back"); the container-2 window refuses to move a rod while fishing
  // (GAMEIN 0x19), so container 2 holds the fishing gear.
  if (category >= 1 && category <= 7) return kBag1;   // hair, clothes, glasses, bags
  if (category >= 8 && category <= 13) return kBag2;  // rod, net, bait, float, hook, light
  // L5 correction (A-L5-01): food and cash items (17, 20+) live in bag 4, the consumables
  // ("somo") window: it uses them with ItemUseReq(key, 4, slot), the lucky box is
  // always opened from container 4 and CashItemBuyReply only fills bags 1/2/4
  // Container 7 is the mouse-cursor item (FlCMouseItem 0x2080011), not a bag.
  return kBag4;  // aquarium (14), fish food (16), food (17), cash items (20+), others
}

int temp_take_container(int category) {
  // >> 16; < 8 -> 1; < 0x0E -> 2; == 0x11 -> 4.
  if (category < 8) return category > 0 ? kBag1 : 0;
  if (category < 0x0E) return kBag2;
  if (category == 0x11) return kBag4;
  return 0;
}

int equip_refusal(const ItemInfo& item, int slot, int avatar_slot, int level) {
  // the client sends the move only when the item's category
  // equals the equipment slot; then: level <= character level else GAMEIN 0x20,
  // avatar byte 0 or the selected avatar else GAMEIN 0x55.
  if (slot < kEquipFirst || slot > kEquipLast || item.category != slot) return 0xE0;
  if (item.level > level) return 0x20;
  if (item.avatar != 0 && item.avatar != avatar_slot) return 0x55;
  return 0;
}

std::uint32_t fish_catch_exp(float f5105, float f5107, float length_cm, bool bonus) {
  // (truncation). W4 (A-W4-03): the x87
  // runs in Direct3D's 24-bit mode here - CreateDevice passes behaviour flags
  // 0x20/0x40/0x50/0x80 without D3DCREATE_FPU_PRESERVE - so each product is rounded to float.
  // (On 110,000 simulated catches float and double give the same numbers; world.fishing_sim.)
  constexpr float k01 = 0.1f;
  constexpr float k02 = 0.2f;
  auto ftol = [](float d) -> std::int32_t {
    if (!(d > -2147483648.0f && d < 2147483648.0f)) return INT32_MIN;  // MSVC "integer indefinite"
    return static_cast<std::int32_t>(d);
  };
  volatile float x = length_cm * k01;
  x = x * f5107;
  x = x * f5105;
  std::int32_t v = ftol(x);
  if (bonus) {
    volatile float b = static_cast<float>(v) * k02;
    v += ftol(b);
  }
  return v < 0 ? 0u : static_cast<std::uint32_t>(v);
}

std::uint32_t fish_catch_exp(const data::FishRecord& fish, float length_cm, bool bonus) {
  return fish_catch_exp(fish.fl5105(), fish.fl5107(), length_cm, bonus);
}

std::uint32_t fish_sell_price(float f5108, float f5105, float length_cm, bool bonus) {
  // record float; (0.2f); Single precision like
  // (Direct3D's 24-bit x87 mode, A-W4-03).
  constexpr float k02 = 0.2f;
  auto ftol = [](float d) -> std::int32_t {
    if (!(d > -2147483648.0f && d < 2147483648.0f)) return INT32_MIN;
    return static_cast<std::int32_t>(d);
  };
  volatile float x = f5108 * f5105;
  x = x * length_cm;
  x = x * k02;
  std::int32_t v = ftol(x);
  if (bonus) {
    volatile float b = static_cast<float>(v) * k02;
    v += ftol(b);
  }
  return v < 0 ? 0u : static_cast<std::uint32_t>(v);
}

}  // namespace fc::world
