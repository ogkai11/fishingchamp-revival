// NPC shop rules of the offline world (phase W3): buy, sell one item, sell the whole keep-net,
// and item moves between bags, equipment and quick slots. Pure functions over a character and
// the original tables, so tests can drive them without links; WorldService (world_items.cpp)
// turns the results into the original replies.
//
//   ItemBuyReq {key, qty, ""} -> ItemBuyReply status 0..6 (handler) + UpdateGold
//   ItemSellReq {container, slot, uid, q} -> ItemSellReply {status, container, slot, gold, cash}
//   SellAllFishReq {}                     -> SellAllFishReply {status, count, gold, cash}
//   ItemMoveReq {c1, s1, c2, s2}          -> ItemMoveReply {status, record at 1, record at 2}
//
// docs/server_rules.md §5 lists the rules with their evidence; assumptions are A-W3-xx.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>

#include "world/inventory.h"
#include "world/profile.h"
#include "world/rules.h"

namespace fc::data {
struct GameData;
struct ShopRecord;
}  // namespace fc::data

namespace fc::world {

// ItemBuyReply statuses (1 -> GAMEIN 0xDF, 3 -> 0x0A, 5 -> 0x0C, 6 -> 0x44,
// 0/2/4 -> log lines "FAILED" / "BAD_ITEMID" / "NOT_AVATAR").
enum BuyStatus : int {
  kBuyFailed = 0,
  kBuyOk = 1,
  kBuyBadItem = 2,
  kBuyNoMoney = 3,
  kBuyNotAvatar = 4,
  kBuyInventoryFull = 5,
  kBuyLevelTooLow = 6,
};

// ItemSellReply statuses (1 ok, 4 -> GAMEIN 0x13 "This item can not be sold";
// anything else changes nothing).
enum SellStatus : int { kSellFailed = 0, kSellOk = 1, kSellRefused = 4 };

// ItemMoveReply statuses (1 ok; 2 -> GAMEIN 0x19 "can not exchange items while
// fishing"; 3/4 -> 0x5A; 5 -> 0x59; 0 -> three error log lines).
enum MoveStatus : int { kMoveFailed = 0, kMoveOk = 1, kMoveWhileFishing = 2 };

// Hands out item and fish uids (ProfileData::next_item_uid).
using UidSource = std::function<std::uint32_t()>;

struct ShopContext {
  const data::GameData* data = nullptr;  // ITEM.FOB, FISH.FOB, the four avatar shop files
  const WorldRules* rules = nullptr;
  int map_index = -1;                    // the map the character stands in (shop rows)
  UidSource next_uid;
  // L5: the +20% fish price of PingPower (the sell UI adds ftol(v * 0.2f)).
  bool ping_bonus = false;
  float bonus_fraction = 0.2f;
};

// A keep-net fish's sale price: the stored value, + ftol(value * 0.2f) with the ping bonus
std::uint32_t fish_sale_price(const ShopContext& ctx, std::uint32_t value);
// L11 (A-L11-01): the value of a keep-net fish, computed at sale time from FISH.FOB and its
// length (catch_value: x sell_value_multiplier), then fish_sale_price. Before L11 the
// world stored that number in the record; the record's field is now the map of the catch.
std::uint32_t keep_net_fish_price(const ShopContext& ctx, const FishInstance& f);

struct BuyResult {
  int status = kBuyFailed;
  ItemLocation where;            // the slot that changed (status 1)
  ItemInstance item;             // its new content (count = the whole stack)
  std::uint32_t price = 0;       // ping taken
};

struct SellResult {
  int status = kSellFailed;
  ItemLocation where;
  std::uint32_t paid = 0;
};

struct SellAllResult {
  int status = 1;
  int count = 0;                 // fish sold
  std::uint32_t paid = 0;
};

struct MoveResult {
  int status = kMoveFailed;
  int refusal_text = 0;          // GAMEIN id of the client-side check that would refuse it
  ItemLocation a, b;             // the two places of the request
  std::optional<ItemInstance> at_a, at_b;  // their content after the move
};

// The shop record of `key` in the avatar's shop file at `map_index` (record +4 = map index,
// A2), or nullptr.
const data::ShopRecord* find_shop_record(const data::GameData& data, int avatar_slot, int map_index,
                                         std::uint32_t key);

BuyResult buy_item(CharacterRecord& c, const ShopContext& ctx, std::uint32_t key, int qty);
SellResult sell_item(CharacterRecord& c, const ShopContext& ctx, int container, int slot, std::uint32_t uid);
SellAllResult sell_all_fish(CharacterRecord& c, const ShopContext& ctx);
MoveResult move_item(CharacterRecord& c, const ShopContext& ctx, int c1, int s1, int c2, int s2);

// FIX2: the repair price of an item (the price FlCDurability shows; the world
// charges the same, A-FIX2-05): (max - durability) * (price * 0.01f / max) on the x87 stack, 1
// when that is below 0 or not a number (max 0), else truncated (_ftol). `price` = ITEM.
std::int32_t repair_price(std::int64_t max_durability, std::int64_t durability, std::uint32_t price);

// RepaireItemReply statuses (1 -> durability = ITEM, GAMEIN 0xD9 "Repair
// complete."; 2, 3 -> 0xD7 "Item does not need repairs."; 4 -> 0xD8 "Not enough Ping.").
enum RepairStatus : int { kRepairOk = 1, kRepairNotNeeded = 2, kRepairNoMoney = 4 };

// Capacity of a container for this character (bags from the InvenSize rules, A-W2-10).
int container_capacity(const WorldRules& rules, int container);

// A new item instance of an ITEM record (durability = ITEM for rods, like).
ItemInstance make_item(const ItemInfo& info, std::uint32_t uid, int count);

}  // namespace fc::world
