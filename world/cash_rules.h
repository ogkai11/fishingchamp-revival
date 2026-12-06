// Phase L5: the numbers of the offline cash shop (data/world_rules.json "cash_shop") and the
// cash-shop state kept in profile.json (the account's cash balance and unlocked avatars, a
// character's timed effects).
//
// OFFLINE REPLACEMENT FOR REAL MONEY: the original "cash" was a billing balance bought with real
// money on the publisher's web site (CashChargeInfoReply carried the charge page URL).
// Offline, cash is a free local number: every account starts with `start_balance`, and a
// CashChargeInfoReq adds `charge_amount` for free. Nothing is ever bought, nothing leaves the PC.
// docs/cash_shop_rules.md; assumptions A-L5-xx.
#pragma once

#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

#include <nlohmann/json_fwd.hpp>

namespace fc::world {

// ItemUseReply kinds (switch; ItemUseNotify; ExpiredFunctionNotify
// FunctionListNotify).
enum UseKind : int {
  kUseStrength = 1,    // player, GAMEIN 0xE8 "Your Strength increased by 5."
  kUseLuck = 2,        // GAMEIN 0xE9 (+10)
  kUseFocusPower = 3,  // GAMEIN 0xEA (+100)
  kUseFocusRate = 4,   // GAMEIN 0xEB (+15)
  kUseExpBonus = 5,    // (+20% exp), special icon 0, GAMEIN 0xF8
  kUsePingBonus = 6,   // (+20% fish price), special icon 1, GAMEIN 0xF9
  kUseHp = 7,          // HP +value, 10 s cooldown, GAMEIN 0xEC..0xF6
  kUseScan = 8,        // fish scan panel 0x2082155, GAMEIN 0xF7
  kUseShoestring = 9,  // (no tripping), special icon 2, GAMEIN 0x100
};
inline bool is_stat_kind(int k) { return k >= kUseStrength && k <= kUseFocusRate; }
inline bool is_special_kind(int k) { return k == kUseExpBonus || k == kUsePingBonus || k == kUseShoestring; }

// One usable item: what ItemUseReq does with it (ASSUMPTION A-L5-04: the table; the kinds and
// the client texts are proven).
struct ItemUseRule {
  std::uint32_t key = 0;   // ITEM code
  int kind = 0;            // UseKind
  int amount = 0;          // stat +amount (kinds 1..4) / HP +amount (kind 7)
  int duration_s = 0;      // kinds 1..4: how long the stat bonus lasts (ItemUseReply value2)
  int days = 0;            // kinds 5/6/9: effect length when the item carries no rental expiry
};

// A character an account must unlock with cash before it can be created (ASSUMPTION A-L5-06).
struct CharacterUnlock {
  int avatar = 0;               // 1..4 (CharCreateReq / CashItemBuyGameClientReq avatar byte)
  std::uint32_t item_key = 0;   // the cash item (0x140001 "Kinyo"); 0 = any key (no item exists)
  std::int64_t price = 0;       // cash
};

// One lucky-box prize (ASSUMPTION A-L5-07).
struct LuckyReward {
  std::uint32_t key = 0;
  int count = 1;
  int weight = 1;
  int days = 0;      // rental days of the prize (0 = permanent)
  bool rare = false; // LuckyBoxUsedFinishReply status 2 instead of 1 (both handled alike)
};

struct CashRules {
  bool enabled = true;
  std::int64_t start_balance = 0;   // cash of a new account (free, offline)
  std::int64_t charge_amount = 0;   // free top-up per CashChargeInfoReq (0 = none)
  std::int64_t max_balance = 2000000000;
  std::vector<CharacterUnlock> unlocks;
  std::vector<ItemUseRule> item_use;
  int hp_item_cooldown_s = 10;      // the client's own cooldown
  float bonus_fraction = 0.2f;      // +20%: (exp, fish price)
  bool rentals_expire = true;       // items bought for N days disappear afterwards
  std::vector<LuckyReward> lucky_box;
  std::vector<std::uint32_t> lucky_box_keys;  // ITEM codes opened by LuckyBoxUsedStartReq

  const ItemUseRule* use_rule(std::uint32_t key) const;
  const CharacterUnlock* unlock_of(int avatar) const;
  bool is_lucky_box(std::uint32_t key) const;
};

bool parse_cash_rules(const nlohmann::json& j, CashRules& out, std::string& error);

// ---------------------------------------------------------------- saved state

// The account's cash (profile.json "cash"): ONE balance per account, like the original billing
// balance (the create screen shows it before any character exists).
struct CashAccount {
  bool initialized = false;          // false until the start balance was granted once
  std::int64_t balance = 0;
  std::vector<int> unlocked_avatars; // avatars bought with CashItemBuyGameClientReq

  bool unlocked(int avatar) const;
  nlohmann::json to_json() const;
  static CashAccount from_json(const nlohmann::json& j);
};

// One timed effect of a character (profile.json characters[].effects).
struct ActiveEffect {
  int kind = 0;               // UseKind
  std::uint32_t expires = 0;  // time_t
  int amount = 0;             // kinds 1..4: the stat bonus to take back at the end
};

struct CharacterEffects {
  std::vector<ActiveEffect> effects;
  std::uint32_t hp_item_ready = 0;   // time_t from which the next HP item may be used

  const ActiveEffect* find(int kind) const;
  ActiveEffect* find(int kind);
  bool active(int kind, std::time_t now) const;
  nlohmann::json to_json() const;
  static CharacterEffects from_json(const nlohmann::json& j);
};

}  // namespace fc::world
