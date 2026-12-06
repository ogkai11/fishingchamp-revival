// Phase L5: the cash shop, item use, lucky box, name change and character unlocks of the
// offline world - the service half that answers the client's requests with the original
// replies. Rules: world/cash_shop.* (buying, unlocks, lucky prizes), world/item_use.* (item use,
// timed effects, rentals); numbers: data/world_rules.json "cash_shop"; docs/cash_shop_rules.md.
//
//   CashRefreshReq -> CashRefreshReply {1, cash}
//   CashItemBuyReq {key, column} -> CashItemBuyReply {status, cash, record}
//   CashChargeInfoReq -> (free offline top-up) CashChargeInfoReply {text}
//   CashRefreshGameClientReq -> CashRefreshGameClientReply {1, cash}
//   CashItemBuyGameClientReq {key, avatar, name} (FlCCharKinyoFrame)
//                                  -> CashItemBuyGameClientReply {1, 1, cash}
//                                     + CharCreateReply {1}, CharCreateNotify, UpdateAbility, ItemList
//   ItemUseReq {key, container, slot} -> ItemUseReply {1, kind, value, value2}
//                                     + UsedItemNotify (always; frees the client's use lock)
//                                     + UpdateAbilityNotify after an HP item off the seat
//   LuckyBoxUsedStartReq {token, key, 4, slot} -> LuckyBoxUsedStartReply {1, value}
//   LuckyBoxUsedFinishReq {value ^ token}      -> UsedItemNotify (the box) +
//                                                 LuckyBoxUsedFinishReply {1|2, prize}
//   CharNameCheckReq {name} -> CharNameCheckReply {1 | 2 taken | 3 invalid}
//   CharChangeNameReq {4, slot, name} -> UsedItemNotify (the Renamer) +
//                                     CharChangeNameReply {1, name}
//   (tick)                         -> ExpiredFunctionNotify {kind, value} when an effect ends
//                                     ExpiredItemNotify + RemoveItemListNotify /
//                                     UsedItemNotify when a rental expires
//   (world entry) -> FunctionListNotify {kind, expiry} of kinds 5/6/9
#pragma once

#include <cstdint>
#include <ctime>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "fl_network/generated/messages.h"
#include "world/cash_shop.h"
#include "world/fishing_rules.h"
#include "world/item_use.h"
#include "world/profile.h"
#include "world/rules.h"

namespace fc::data {
struct GameData;
}

namespace fc::world {

// How the cash service reaches the rest of the world service.
struct CashHost {
  std::function<CharacterRecord*()> character;   // the selected character (null = none)
  std::function<ProfileData&()> profile;
  std::function<void(const net::Message&)> send; // on the game connection
  std::function<void()> save;
  std::function<std::time_t()> now;
  std::function<std::uint32_t()> next_uid;
  const data::GameData* data = nullptr;
  std::function<bool()> in_zone;
  std::function<bool()> gs_logged_in;
  std::function<std::int32_t()> object_id;
  std::function<bool()> fishing;                 // sitting on a fishing seat
  std::function<void(bool)> set_exp_bonus;       // W4 FishingService::set_exp_bonus
  // CharCreate checks without the unlock (-1 = fine, else the CharCreateReply status 0/2/5).
  std::function<int(int avatar, const std::string& name)> check_new_character;
  // Creates the character and sends CharCreateNotify + UpdateAbility + ItemList (W2).
  std::function<void(int avatar, const std::string& name)> make_character;
  // A free, valid name? -1 = yes, 0 = invalid, 5 = taken (W2 validate_new_name).
  std::function<int(const std::string& name)> check_name;
  std::function<void(const CharacterRecord&)> send_ability;  // UpdateAbilityNotify
  std::function<void(const CharacterRecord&)> send_gold;     // UpdateGoldNotify {gold, cash}
};

class CashService {
 public:
  CashService(const WorldRules& rules, CashHost host, std::uint64_t seed);

  // The account's offline cash (granted once: rules start_balance). Call after loading the profile.
  void ensure_account();
  std::int64_t balance() const;
  bool avatar_creatable(int avatar) const;
  // The selected character's +20% fish price / +20% exp.
  bool ping_bonus() const;
  bool exp_bonus() const;

  // World entry (before the pushes): drops effects and rentals that ended while offline and syncs
  // the fishing exp bonus. The FunctionListNotify of the pushes.
  void enter_zone();
  net::msg::FunctionListNotify function_list(const CharacterRecord& c) const;
  void tick(float dt);

  // Requests (the world service checks the connection first).
  void on_cash_refresh(const net::msg::CashRefreshReq& m);
  void on_cash_item_buy(const net::msg::CashItemBuyReq& m);
  void on_cash_charge_info(const net::msg::CashChargeInfoReq& m);
  void on_cash_refresh_game_client(const net::msg::CashRefreshGameClientReq& m);
  void on_cash_item_buy_game_client(const net::msg::CashItemBuyGameClientReq& m);
  void on_item_use(const net::msg::ItemUseReq& m);
  void on_lucky_box_start(const net::msg::LuckyBoxUsedStartReq& m);
  void on_lucky_box_finish(const net::msg::LuckyBoxUsedFinishReq& m);
  void on_name_check(const net::msg::CharNameCheckReq& m);
  void on_change_name(const net::msg::CharChangeNameReq& m);

  // Puts `count` of ITEM `key` into the selected character's home bag (lucky prizes; tests).
  // The new record, or nullopt (no character, unknown item, no room).
  std::optional<std::pair<ItemLocation, ItemInstance>> grant_item(std::uint32_t key, int count, int days = 0);

  // /cash for `expect world` and tests.
  nlohmann::json state_json() const;

 private:
  struct LuckyPending {
    bool active = false;
    std::int32_t token = 0;          // the client's rand() % 10000, echoed
    std::uint32_t server_value = 0;  // LuckyBoxUsedStartReply +8 -> panel
    std::uint32_t box_key = 0;
    int slot = 0;                    // container 4 slot of the box (panel)
    const LuckyReward* prize = nullptr;
  };

  void send(const net::Message& m) const;
  void save() const;
  std::time_t now() const;
  const data::GameData* data() const { return host_.data; }
  void send_used(int container, int slot, const std::optional<ItemInstance>& rec, std::uint32_t uid, std::uint32_t key);
  void expire(bool notify);

  const WorldRules& rules_;
  CashHost host_;
  WorldRng rng_;
  LuckyPending lucky_;
  std::time_t last_check_ = 0;
  std::vector<net::msg::ExpiredItemNotify::EntriesEntry> expired_at_entry_;
  // Equipped rentals that expired at world entry, taken off on the next tick (FIX8).
  struct EntryTakeOff {
    int slot = 0;
    std::uint32_t uid = 0;
    std::uint32_t key = 0;
  };
  std::vector<EntryTakeOff> taken_off_at_entry_;
};

}  // namespace fc::world
