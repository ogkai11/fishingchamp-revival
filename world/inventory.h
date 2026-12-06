// A character's items on the server side (phase W3): bags, equipment, quick slots, cash bag and
// the keep-net, plus the item rules the world applies to them (docs/server_rules.md §5).
//
// Containers are the record "container" byte of the item messages (R03 §6.5, handler):
//   1, 2, 4  bags (cloth / fishing gear / other, A-W3-04); 50 records each, capacity from
//            InvenSizeNotify (A-W2-10)
//   3 keep-net (fish, FishListNotify category 3)
//   5        equipment, slots 1..13; slot = ITEM category (key byte 0), see kEquip* below
//   6 quick slots F1/F2
//   7 cash / event bag
//   8 temporary inventory: one pending reward (L3, world/cook_host.h)
//   10       aquarium fish (aquarium phase L1; not stored yet)
//
// Item keys are ITEM.FOB codes: (key[0] << 16) | (key[1] << 8) | key[2] = (category, avatar or 0,
// number) - ItemRecord::code. key[1] is the avatar the item is made for (0 = everyone): the
// client refuses to wear an item of another avatar (GAMEIN 0x55).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace fc::data {
struct ItemTable;
struct ItemRecord;
struct FishRecord;
}  // namespace fc::data

namespace fc::world {

// ---------------------------------------------------------------- containers and slots
enum Container : int {
  kBag1 = 1,
  kBag2 = 2,
  kKeepNet = 3,
  kBag4 = 4,
  kEquipment = 5,
  kQuickSlots = 6,
  kCashBag = 7,
  kTempInven = 8,  // L3: the pending reward record, see world/cook_host.h
  kAquaFish = 10,
};

// Equipment slots (settled in docs/server_rules.md §5.1):
// the client equips an item only into the slot equal to its ITEM category.
inline constexpr int kEquipHair = 1;   // ... 2 coat, 3 pants, 4 gloves, 5 shoes, 6 glasses, 7 bag
inline constexpr int kEquipRod = 8;    // durability checked before a cast (GAMEIN 0xFB)
inline constexpr int kEquipNet = 9;    // keep-net upgrades (ITEM category 9) [I]
inline constexpr int kEquipBait = 10;  // GAMEIN 0x16 "Bait is not ready"
inline constexpr int kEquipFloat = 11; // -> GAMEIN 0x17 "Float is not ready"
inline constexpr int kEquipHook = 12;  // -> GAMEIN 0x18 "Hook is not ready"
inline constexpr int kEquipLight = 13; // chemilights (ITEM category 13) [I]
inline constexpr int kEquipFirst = 1, kEquipLast = 13;

inline constexpr int kBagRecords = 50;   // 0x1774 / 0x78 bytes per bag
inline constexpr int kEquipRecords = 14; // slots 0..13 (slot 0 unused)
inline constexpr int kQuickRecords = 2;  // F1, F2
inline constexpr int kCashRecords = 50;  // CashBag (A-W3-04)
inline constexpr int kKeepNetRecords = 50;
inline constexpr int kTempRecords = 1;   // L3: the client keeps ONE pending record (0x80 bytes)

// ---------------------------------------------------------------- records
// One item (the 0x78-byte client record of ItemListNotify / ItemMoveReply / ItemBuyReply).
struct ItemInstance {
  std::uint32_t uid = 0;          // serial (client [3]), unique per profile
  std::uint32_t key = 0;          // ITEM code
  std::uint8_t count = 1;         // stack count (client [1], u8)
  std::uint32_t param_c = 0;      // client [2] (always 0 so far)
  std::uint32_t durability = 0;   // client [5]; rods only (ITEM)
  std::array<std::uint16_t, 4> stats{};  // wire u16 x4 = ITEM v4c, v50, v54, v58 (A-W3-09)

  nlohmann::json to_json() const;
  static ItemInstance from_json(const nlohmann::json& j);
};

// One fish in the keep-net (FishListNotify record, category 3).
struct FishInstance {
  std::uint32_t uid = 0;
  std::uint32_t fish_id = 0;      // FISH.FOB row
  float length_cm = 0.0f;
  std::uint32_t caught_time = 0;  // time_t
  // L11 (A-L11-01): the map index where it was caught (FightingFinishReply, keep-net
  // shown as TXTDATA ;MapName); kCatchMapUnknown until a pre-L11 save is migrated. The sell
  // price is computed at sale time (catch_value).
  std::int32_t caught_map = -1;

  nlohmann::json to_json() const;
  static FishInstance from_json(const nlohmann::json& j);
};

struct ItemLocation {
  int container = 0;
  int slot = 0;
  bool operator==(const ItemLocation&) const = default;
};

class Inventory {
 public:
  Inventory();

  // The record at (container, slot), or nullptr for a container/slot that does not exist.
  std::optional<ItemInstance>* at(int container, int slot);
  const std::optional<ItemInstance>* at(int container, int slot) const;
  static int records_of(int container);  // 0 for containers that hold no items

  std::optional<ItemInstance>& equipment(int slot) { return equip_[static_cast<std::size_t>(slot)]; }
  const std::optional<ItemInstance>& equipment(int slot) const { return equip_[static_cast<std::size_t>(slot)]; }

  // First empty slot of a bag below `capacity`, or -1.
  int free_slot(int container, int capacity) const;
  // A slot whose item has `key` and room for `add` more (stack limit `max_stack`), or -1.
  int stack_slot(int container, int capacity, std::uint32_t key, int add, int max_stack) const;

  // Keep-net (container 3).
  std::vector<std::optional<FishInstance>>& keep_net() { return keep_net_; }
  const std::vector<std::optional<FishInstance>>& keep_net() const { return keep_net_; }
  int keep_net_count() const;
  // Puts a fish into the first free keep-net slot below `capacity`; returns the slot or -1 (full).
  int add_fish(const FishInstance& f, int capacity);

  // Every item with its location, in container order 1, 2, 4, 5, 6, 7 (not the temporary
  // record 8: ItemListNotify has no place for it; L3 re-sends it with CollectBaitFinishReply).
  std::vector<std::pair<ItemLocation, ItemInstance>> all_items() const;

  // L3: the temporary inventory (container 8, slot 0).
  std::optional<ItemInstance>& temp() { return temp_[0]; }
  const std::optional<ItemInstance>& temp() const { return temp_[0]; }

  nlohmann::json to_json() const;
  static Inventory from_json(const nlohmann::json& j);

 private:
  std::array<std::optional<ItemInstance>, kBagRecords> bag1_{}, bag2_{}, bag4_{};
  std::array<std::optional<ItemInstance>, kEquipRecords> equip_{};
  std::array<std::optional<ItemInstance>, kQuickRecords> quick_{};
  std::array<std::optional<ItemInstance>, kCashRecords> cash_{};
  std::array<std::optional<ItemInstance>, kTempRecords> temp_{};  // L3
  std::vector<std::optional<FishInstance>> keep_net_;
};

// ---------------------------------------------------------------- ITEM.FOB view
// What the world needs from an ITEM.FOB record (getters named after the client's).
struct ItemInfo {
  std::uint32_t key = 0;     // code (looks items up by it)
  int category = 0;          // key[0]
  int avatar = 0;            // key[1]: 0 = any avatar, else avatar slot 1..4
  int level = 0;             // low byte: level to wear / buy
  std::uint32_t buy = 0;     // ping price (shop UI)
  std::uint32_t sell = 0;    // sell price (sell UI)
  std::uint32_t cash_price = 0;  // shown when is_cash
  bool is_cash = false;      // low byte: cash-shop item
  std::uint32_t durability = 0;  // a bought rod's durability
  int stack = 1;             // (100 for baits)
  std::uint32_t use_kind = 0;    // 0x11/0x12 refused by quick slots
  std::array<std::uint16_t, 4> stats{};  // v4c, v50, v54, v58 (A-W3-09)
  std::string name;
};

std::optional<ItemInfo> item_info(const data::ItemTable& items, std::uint32_t key);
ItemInfo item_info(const data::ItemRecord& r);
inline int key_category(std::uint32_t key) { return static_cast<int>((key >> 16) & 0xFF); }
inline int key_avatar(std::uint32_t key) { return static_cast<int>((key >> 8) & 0xFF); }

// ---------------------------------------------------------------- rules
// The bag an item category lives in (ASSUMPTION A-W3-04).
int home_container(int category);

// L3, (temporary inventory, command 2 "take"): the bag the client moves a pending
// reward into: category < 8 -> 1, < 0x0E -> 2, 0x11 -> 4; 0 for anything else (the original
// leaves its local unset there and sends no sensible move).
int temp_take_container(int category);

// Can an item of this category/avatar/level be worn in equipment slot `slot` by a character of
// `avatar_slot` and `level`? 0 = yes; else the GAMEIN text the client would show
// (0x20 level too low, 0x55 wrong avatar, 0xE0 not equippable)..
int equip_refusal(const ItemInfo& item, int slot, int avatar_slot, int level);

// the number the client prints for a catch, "%s %.2fcm%s You earned %d %s" with
// STRINGDATA 0x3A " is added to net." and 0x3E "experience points" - i.e. the catch's EXP, not
// ping (a catch pays no gold). W4 also uses it as the default keep-net sell value (A-W3-07):
//   exp = ftol(length_cm * 0.1f) (x87 in D3D single-precision mode, A-W4-03)
//   with the +20% flag set: exp += ftol(exp * 0.2f)
std::uint32_t fish_catch_exp(const data::FishRecord& fish, float length_cm, bool bonus);
std::uint32_t fish_catch_exp(float f5105, float f5107, float length_cm, bool bonus);

// the keep-net fish's SELL PRICE the original shop shows ("Sell price:%d Ping",
// STRINGDATA 0x2C, sell panel):
//   price = ftol(* length_cm * 0.2f)
//   with the flag set: price += ftol(price * 0.2f)
// Oracle (2026-11-15, real client): Perch 28.63 cm -> 1,030; Alligator Gar 221.24 -> 2,654 and
// 182.94 -> 2,195; Axolotl 15.33 -> 735. This, not the catch exp, is what a fish sells for
// (A-O1-06, corrects A-W3-07 / A-W4-03's "value = exp").
std::uint32_t fish_sell_price(float f5108, float f5105, float length_cm, bool bonus);

}  // namespace fc::world
