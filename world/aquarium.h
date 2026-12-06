// The server half of the aquarium (state 5, phase L1b): the rules behind every Aqua* request of
// docs/aquarium_rules.md, the keep-net <-> aquarium fish moves and the AQUASHOP purchases.
//
//   CharSelectReply 1 (W2)    -> AquaListNotify (the client then enters state 5 or joins a zone)
//   AquaSelectReq {key}       -> AquaSelectReply {1, key, water, recommends} + AquaStatusReply;
//                                the first select of a session also pushes InvenSizeNotify, the
//                                keep-net FishListNotify, UpdateGoldNotify, AquaRankingListReply
//                                and FavoriteAquaListNotify (the aquarium opens)
//   AquaStatusReq {key}       -> AquaStatusReply {1, every slot, water} | {2} | {0}
//   AquaFeedReq               -> AquaFeedReply {1, fed slots} + UpdateGoldNotify | {0,2,3,4}
//   AquaReplaceWaterReq {key} -> AquaReplaceWaterReply {1} + UpdateGoldNotify | {0,2}
//   AquaUpgradeReq {key}      -> AquaUpgradeReply {1} + AquaListNotify + UpdateGoldNotify | {2,3,5,6}
//   AquaRankingListReq        -> AquaRankingListReply (never sent by the client; pushed instead)
//   AquaViewReq {key, s, s}   -> AquaViewReply {1, ...} | {2}
//   AquaRecommendReq {key}    -> AquaRecommendReply {1} | {0 own, 2 unknown, 3 already today}
//   AquaRegistFavoriteReq     -> AquaRegistFavoriteReply {1} + FavoriteAquaListNotify | {0,2,4}
//   ItemMoveReq {3|10, s1, 10|3, s2}  -> ItemMoveReply (the fish at the 2nd place moves to the
//                                1st, cases 3/10) + AquaStatusReply
//   ItemBuyReq {AQUASHOP key, 1, name} -> AquaAddNotify + AquaListNotify + UpdateGoldNotify |
//                                ItemBuyReply {2,3,5,0}
//
// Rules: docs/server_rules.md §10; numbers: world/aquarium_rules.h; assumptions A-L1B-xx.
#pragma once

#include <cstdint>
#include <ctime>
#include <functional>
#include <vector>

#include <nlohmann/json.hpp>

#include "fl_network/generated/messages.h"
#include "fl_network/packet_manager.h"
#include "world/aquarium_rules.h"
#include "world/profile.h"
#include "world/rules.h"

namespace fc::data {
struct GameData;
}

namespace fc::world {

// The client lists tanks of this item first (compares with 0xE0009).
inline constexpr std::uint32_t kClientBasicTank = 0x0E0009;

// What the aquarium needs from the world service.
struct AquariumHost {
  std::function<CharacterRecord*()> character;                 // the selected character or null
  std::function<std::vector<CharacterRecord*>()> characters;   // every character of the profile
  std::function<void(const net::Message&)> send;               // on the game connection
  std::function<void()> save;
  std::function<std::time_t()> now;                            // the real clock (ageing)
};

// ItemBuyReply statuses the aquarium shop uses (handler).
enum AquaBuyStatus : int { kAquaBuyFailed = 0, kAquaBuyBadItem = 2, kAquaBuyNoMoney = 3, kAquaBuyFull = 5 };

class AquariumService {
 public:
  AquariumService(const WorldRules& rules, const data::GameData* data, AquariumHost host);

  // Registers the Aqua* request handlers. `on_game` accepts a request on the game connection.
  void register_handlers(net::PacketManager& packets, std::function<bool(net::Connection&)> on_game);

  // W2 hook: CharSelectReply 1 went out. Gives an old save its starter tank, resets the
  // aquarium session and pushes AquaListNotify (docs/aquarium_rules.md §2).
  void on_char_selected();

  // Request handlers (public for tests that drive the service without links).
  void on_select(const net::msg::AquaSelectReq& m);
  void on_status(const net::msg::AquaStatusReq& m);
  void on_feed(const net::msg::AquaFeedReq& m);
  void on_replace_water(const net::msg::AquaReplaceWaterReq& m);
  void on_upgrade(const net::msg::AquaUpgradeReq& m);
  void on_ranking_list();
  void on_view(const net::msg::AquaViewReq& m);
  void on_recommend(const net::msg::AquaRecommendReq& m);
  void on_regist_favourite(const net::msg::AquaRegistFavoriteReq& m);
  // True when the request was the aquarium's (a keep-net <-> aquarium fish move / an AQUASHOP
  // item); false hands it to the W3 rules.
  bool on_item_move(const net::msg::ItemMoveReq& m);
  bool on_item_buy(const net::msg::ItemBuyReq& m);

  // Pushes.
  void send_list();
  void send_status(const Tank& t);
  void send_rankings();
  void send_favourites();

  // The tanks in the client's list order (0xE0009 tanks first, then the others).
  static std::vector<const Tank*> client_order(const AquariumData& a);
  // Ensures the starter tank (A-L1B-03). True when one was created.
  bool ensure_starter(CharacterRecord& c);
  // Any tank of the profile and its owner.
  struct Found {
    CharacterRecord* owner = nullptr;
    Tank* tank = nullptr;
  };
  Found find_any(std::uint32_t key);

  // /aquarium of WorldService::state_json: the selected character's tanks, the session's
  // selected key, favourites.
  nlohmann::json state_json() const;
  std::uint32_t selected_key() const { return selected_; }
  const AquariumRules& rules() const { return rules_.aquarium; }

 private:
  std::vector<CharacterRecord*> all_characters();
  Tank* own_tank(std::uint32_t key);
  Tank* selected_tank();
  std::uint32_t item_price(std::uint32_t key, std::int32_t fallback) const;
  void send_gold(const CharacterRecord& c);
  void send_open_set(CharacterRecord& c);
  int fish_capacity() const;
  std::uint32_t tank_max_length(const Tank& t) const;
  std::time_t now() const { return host_.now ? host_.now() : std::time(nullptr); }

  const WorldRules& rules_;
  const data::GameData* data_;
  AquariumHost host_;
  std::uint32_t selected_ = 0;   // the session's selected aquarium (AquaSelectReq), 0 = default
  bool opened_ = false;          // the open set went out this session
};

}  // namespace fc::world
