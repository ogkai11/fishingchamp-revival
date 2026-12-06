// Phase L5: the cash-shop rules of the offline world, as pure functions over a character, the
// account's cash and the original tables (like world/shop.h for the NPC shop). The service that
// turns them into the original replies is world/cash_service.*; docs/cash_shop_rules.md lists
// the rules with their evidence.
//
//   CashRefreshReq -> CashRefreshReply {1, cash}
//   CashItemBuyReq {key, column} -> CashItemBuyReply {status, cash, item...}
//   CashRefreshGameClientReq -> CashRefreshGameClientReply {1, cash}
//   CashItemBuyGameClientReq {key, avatar, name} -> CashItemBuyGameClientReply
//   LuckyBoxUsedStartReq / FinishReq -> LuckyBoxUsedStartReply / FinishReply
//
// Where things go (evidence, docs/cash_shop_rules.md §2): a cash-shop purchase lands in the
// item's home bag 1/2/4 - the client's CashItemBuyReply handler adds the record only for
// containers 1, 2 and 4 and logs "Cash Buy Item Fail! Inven- %d" for 5/6/7. Container 7 is the
// mouse-cursor item (FlCMouseItem 0x2080011), not a bag (A-L5-01).
#pragma once

#include <cstdint>
#include <ctime>
#include <functional>
#include <optional>

#include "world/inventory.h"
#include "world/profile.h"
#include "world/rules.h"
#include "world/shop.h"

namespace fc::data {
struct GameData;
struct CashShopRecord;
}  // namespace fc::data

namespace fc::world {

// CashItemBuyReply statuses (byte table): 0 -> nothing, 1 -> the item
// (+ GAMEIN 0xDF " purchased."), 7 -> box GAMEIN 0x0B "Insufficient cash.", 0x11 -> box 0x0C
// "Inventory is full.", anything else -> log "CashItemBuyReply %d Fail!".
enum CashBuyStatus : int { kCashBuyFailed = 0, kCashBuyOk = 1, kCashBuyNoCash = 7, kCashBuyBagFull = 0x11 };

// CashItemBuyGameClientReply: byte +4 status, byte +5 billing result.
//   {1, 1, cash} ok (closes FlCCharKinyoFrame 0x2082604, cash); {1, 7} box 0x0B;
//   {2} box GAMEIN 7 "This name is already in use."; {3} box 6 "Invalid character name.";
//   {1, other} log "BillingErrorCode"; other status -> log only.
enum GameClientBuyStatus : int { kGcBuyFailed = 0, kGcBuyOk = 1, kGcBuyNameTaken = 2, kGcBuyBadName = 3 };
inline constexpr int kBillingOk = 1, kBillingNoCash = 7;

struct CashShopContext {
  const data::GameData* data = nullptr;
  const WorldRules* rules = nullptr;
  std::time_t now = 0;
  UidSource next_uid;
};

struct CashBuyResult {
  int status = kCashBuyFailed;
  ItemLocation where;            // the bag slot that changed
  ItemInstance item;             // its new content (the whole stack)
  std::int64_t price = 0;        // cash taken
};

// The record of the avatar's <ZONE>CASHSHOP.FOB (zone = avatar - 1, like the NPC shop)
// with this ITEM key in grid column `column` (CashItemBuyReq's u8: the buy dialog's
// the option among the row's columns); nullptr when there is none.
const data::CashShopRecord* find_cash_record(const data::GameData& data, int avatar, std::uint32_t key, int column);

// Rental expiry of an item bought for `days` (CASHSHOP; 0 = permanent). The client keeps it
// in item [2] (CashItemBuyReply calls localtime on it).
std::uint32_t rental_expiry(std::time_t now, int days);

// Where a new item of `info` x `count` would go: a stack of the same key (stackable, both
// permanent) with room, else the first free slot of its home bag. `skip` is a slot to treat as
// empty (the lucky box being opened). nullopt = no room.
std::optional<ItemLocation> find_place(const Inventory& inv, const WorldRules& rules, const ItemInfo& info, int count,
                                       std::uint32_t expiry, std::optional<ItemLocation> skip = std::nullopt);
// Puts it there (stacking onto the record or a new uid); returns the record's new content.
ItemInstance put_item(Inventory& inv, const ItemLocation& at, const ItemInfo& info, int count, std::uint32_t expiry,
                      const UidSource& next_uid);

// CashItemBuyReq {key, column}: the record of the avatar's cash shop, its price (CASHSHOP
// the number the shop UI checks against the cash), its quantity and days.
CashBuyResult cash_buy(CharacterRecord& c, CashAccount& acct, const CashShopContext& ctx, std::uint32_t key, int column);

// Character unlocks (A-L5-06): may this avatar be created with a plain CharCreateReq?
bool avatar_creatable(const CashRules& rules, const CashAccount& acct, int avatar);
// Cash an unlock costs now (0 when the account already owns it).
std::int64_t unlock_price(const CashRules& rules, const CashAccount& acct, int avatar);

// Credits (or takes, negative) cash, clamped to 0..max_balance. Returns the new balance.
std::int64_t add_cash(CashAccount& acct, const CashRules& rules, std::int64_t amount);

// Lucky box: the prize for a uniform random number in [0, 1).
const LuckyReward* pick_lucky_reward(const CashRules& rules, double u01);

}  // namespace fc::world
