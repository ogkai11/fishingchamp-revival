// The offline world service (phase W2): the server half of the two original connections.
//
// It owns both in-process links (login and game), answers the client's requests in the
// original session order (docs/server_rules.md) and keeps the save file. Only bytes cross the
// links, so the same service could later serve TCP (phase O1).
//
//   connect_login()          -> 0x03 LoginConnectedNotify
//   LoginReq                 -> 0x05 LoginReply, 0x08 ServerListNotify (11 map servers)
//   CheckInReq               -> 0x07 CheckInReply                    (client: state 2)
//   connect_game(host, port) -> 0x09 GameConnectedNotify             (the Map Select slot)
//   GSLoginReq               -> 0x0B GSLoginReply, 0x33 MyCharListNotify, 0x78 UpdateAbility per
//                               character, 0x12D ItemListNotify (equipment),
//                               0x3D ChannelListReply                (client: state 4)
//   ZoneListReq              -> 0x3F ZoneListReply  (only on request: A-W2-18)
//   CharCreateReq            -> 0x36 CharCreateReply (+ 0x37 CharCreateNotify, 0x78)
//   CharDeleteReq            -> 0x39 CharDeleteReply
//   CharSelectReq            -> 0x3B CharSelectReply
//   ZoneJoinReq              -> 0x41 ZoneJoinReply                   (client: state 7)
//                               + world-entry pushes 0x65 0x66 0x78 0x132 0x12D 0x12E 0x148
//                                 0x25C 0x24B 0x74
//   ZoneExitReq              -> 0x44 ZoneExitReply
//   CheckOutReq              -> 0x0D CheckOutReply (FIX2)
//   W3 (world_items.cpp, rules in world/shop.*):
//   ItemMoveReq              -> 0x130 ItemMoveReply
//   ItemBuyReq               -> 0x134 ItemBuyReply (+ 0x74 UpdateGoldNotify on success)
//   ItemSellReq              -> 0x136 ItemSellReply
//   SellAllFishReq           -> 0x13F SellAllFishReply
//   ThrowCorkReq             -> 0xD2 ThrowCorkReply (W3 placeholder: the item checks only; W4
//                               owns the cast)
//   wear_rod()               -> 0x146 ChangeDurabilityNotify
//   fishing requests (W4)    -> world/fishing.h (TakeChair, Ready, ThrowCork, bite, Strike,
//                               FightingFinish, RiseChair, CatalogUpdate)
//   aquarium requests (L1b)  -> world/aquarium.h (Aqua*, keep-net <-> aquarium ItemMoveReq,
//                               AQUASHOP ItemBuyReq; AquaListNotify after CharSelectReply 1)
//   quest requests (L2)      -> world/quests.h (StartQuest, FinishQuest, FailQuest; QuestList push)
//   L3 (world_cooking.cpp)   -> world/bait_collection.h (CollectBaitStart/Finish),
//                               world/cooking.h (StartCooking/FinishCooking)
//   tournaments (L4)         -> world/tournament.h (TMT*: rooms, bots, rankings, prizes)
#pragma once

#include <array>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "fl_network/connection.h"
#include "fl_network/link.h"
#include "fl_network/message.h"
#include "fl_network/packet_manager.h"
#include "world/cash_service.h"
#include "world/aquarium.h"
#include "world/bait_collection.h"
#include "world/cooking.h"
#include "world/cooking_map.h"
#include "world/bots.h"
#include "world/fishing.h"
#include "world/presence.h"
#include "world/profile.h"
#include "world/quests.h"
#include "world/rules.h"
#include "world/shop.h"
#include "world/tournament.h"

namespace fc::data {
struct GameData;
}

namespace fc::world {

struct WorldConfig {
  WorldRules rules = default_rules();
  // profile.json; empty = no persistence (tests of the protocol alone).
  std::filesystem::path save_file;
  // Wall clock (time_t). Default: std::time(nullptr). Rules time.mode "fixed" overrides the
  // hour and minute of whatever this returns.
  std::function<std::time_t()> now;
  // Optional original tables: map names from TXTDATA ;MapName, avatar ids from CHARACTER.FOB.
  const data::GameData* data = nullptr;
  // Clock for the links' optional latency (tests); default SystemClock.
  const net::Clock* link_clock = nullptr;
  // W4: the fishing seats (chairs) of a map; empty = no map data (A-W4-01). Seed of the world's
  // fishing generator (--seed).
  SeatSource seats;
  std::uint64_t seed = 1;
  // L3: bait spot and cooking areas of a map (flm_cook_map_source); empty = no map data, then
  // the range checks are skipped (A-L3-02).
  CookMapSource cook_maps;
  // L6: chairs and terrain for the NPC fishers (world/bots.h); empty = no bots.
  BotMapSource bot_maps;
};

// The client's connection target of the original mode 1 (string, port 4000).
inline constexpr const char* kLoginHost = "127.0.0.1";
inline constexpr std::uint32_t kLoginPort = 4000;

class WorldService {
 public:
  explicit WorldService(WorldConfig config);
  ~WorldService();
  WorldService(const WorldService&) = delete;
  WorldService& operator=(const WorldService&) = delete;

  // Loads the save file (a missing file = fresh profile). False when the file exists but is
  // unreadable; the service then runs with an empty profile and never overwrites that file.
  bool load(std::string& error);

  // The links; the client attaches its connections to their client endpoints.
  net::Link& login_link() { return login_link_; }
  net::Link& game_link() { return game_link_; }

  // The client's sockets. connect_game picks the map server whose ServerList
  // record has that host and port; false when none matches.
  bool connect_login();
  bool connect_game(const std::string& host, std::uint32_t port);
  void disconnect_all();

  // Runs the server side once: receives and answers everything the client sent.
  void tick(float dt);

  // Every frame the world sends, as bytes (header + body), with the link name ("login"/"game").
  using FrameTap = std::function<void(const std::string& link, std::span<const std::uint8_t> frame)>;
  void set_frame_tap(FrameTap tap) { frame_tap_ = std::move(tap); }

  // World state for scenario `expect world <json-pointer>` and tests:
  //   /session/{logged_in,checked_in,game_slot,map_index,gs_logged_in,selected_slot,in_zone,object_id}
  //   /char          the selected character (null before CharSelect)
  //   /chars         every character
  //   /player/{map,pos}
  //   /profile/{file,saves}
  nlohmann::json state_json() const;

  // ---- items (W3, world_items.cpp) ----
  // The selected character's inventory (keep-net included), or nullptr before CharSelect.
  Inventory* active_inventory();
  // Server-side cast check (the client's pre-checks plus the keep-net): 0 = may cast,
  // else the GAMEIN text id of the reason (0x16 bait, 0x17 float, 0x18 hook, 0xFB rod
  // durability, 0x1E keep-net full, 0x77 no rod).
  int check_cast() const;
  // Rod wear (A-W3-08): lowers the durability of the worn rod (equipment slot 8) by `amount`
  // (at least to 0), sends ChangeDurabilityNotify {5, 8, durability} and saves. False when no
  // rod is worn. W4 calls it once per catch with rules().rod_wear_per_catch.
  bool wear_rod(int amount);
  // Keep-net insert for the catch (W4): the slot, or -1 when full; saves on success.
  int add_fish_to_keep_net(std::uint32_t fish_id, float length_cm, std::uint32_t caught_time, std::int32_t caught_map);
  // The tables the shop rules use (ITEM, FISH, shops); nullptr without a game folder.
  const data::GameData* game_data() const { return config_.data; }

  const ProfileData& profile() const { return profile_; }
  const WorldRules& rules() const { return config_.rules; }
  int saves() const { return saves_; }
  FishingService& fishing() { return *fishing_; }
  // L5: offline cash shop, item use, lucky box, renames, character unlocks (world_cash.cpp).
  CashService& cash() { return *cash_; }
  // The account's offline cash: the second field of UpdateGoldNotify / the sell replies.
  std::int32_t cash_balance() const;
  AquariumService& aquarium() { return *aquarium_; }  // L1b
  // L6: who is in the zones (player + bots) and the NPC fishers (world/presence.h, bots.h).
  Presence& presence() { return *presence_; }
  BotDirector& bots() { return *bots_; }
  QuestService& quests() { return *quests_; }
  TournamentService& tournament() { return *tournament_; }  // L4

  // ---- L3 (world_cooking.cpp) ----
  BaitCollectionService& bait_collection() { return *bait_; }
  CookingService& cooking() { return *cooking_; }
  // The player's last known (x, z): the spawn point, then each MoveCompleteReq (A-O1-05).
  std::array<float, 2> player_position() const { return {session_.pos_x, session_.pos_z}; }
  // The cook map of a map index (loaded once; nullopt without map data).
  const std::optional<CookMap>& cook_map(int map_index);

 private:
  struct Session {
    bool logged_in = false;
    bool checked_in = false;
    std::string account;
    int game_slot = -1;          // Map Select slot whose server the game link reached
    bool gs_logged_in = false;
    int selected_slot = 0;       // 1..4 after CharSelect
    bool in_zone = false;
    int map_index = -1;
    std::int32_t object_id = 0;
    float pos_x = 0.0f, pos_z = 0.0f;
  };

  void register_handlers();
  void register_chat_handler();  // HUD: ChatReq -> ChatNotify echo (world/chat.cpp)
  void send(net::Connection& c, const net::Message& m);
  void save();
  std::time_t now() const;
  std::string map_name(int index) const;
  const CharacterRecord* selected() const;
  CharacterRecord* selected();

  // request handlers
  void on_login_req(const net::Message& m);
  void on_check_in_req();
  void on_gs_login_req(const net::Message& m);
  void on_zone_list_req();
  void on_char_create_req(const net::Message& m);
  void on_char_delete_req(const net::Message& m);
  void on_char_select_req(const net::Message& m);
  void on_zone_join_req(const net::Message& m);
  void on_check_out_req();  // FIX2: CheckOutReq -> CheckOutReply
  void on_zone_exit_req();

  // pushes
  void send_server_list();
  void send_char_list();
  void send_char_ability(const CharacterRecord& c);
  void send_zone_list();
  void send_channel_list();
  void send_world_entry(const CharacterRecord& c);

  int validate_new_name(const std::string& name) const;  // 0 ok, else CharCreateReply status
  // CharCreate checks except the cash unlock: -1 = fine, else the CharCreateReply status.
  int check_new_character(int slot, const std::string& name) const;
  // Creates the character, saves, sends CharCreateNotify + UpdateAbility + ItemList (W2/W3).
  void make_character(int slot, const std::string& name);

  // L5 (world_cash.cpp)
  void init_cash();
  void register_cash_handlers();

  // items (W3, world_items.cpp)
  void register_item_handlers();
  void on_item_move_req(const net::Message& m);
  void on_item_buy_req(const net::Message& m);
  void on_item_sell_req(const net::Message& m);
  void on_repair_item_req(const net::Message& m);  // FIX2: RepaireItemReq -> RepaireItemReply
  void on_sell_all_fish_req();
  void on_throw_cork_req(const net::Message& m);
  void give_starter_kit(CharacterRecord& c);
  void send_item_list(const CharacterRecord& c, bool equipment_only);
  void send_fish_list(const CharacterRecord& c);
  void send_gold(const CharacterRecord& c);
  ShopContext shop_context();
  std::uint32_t next_item_uid();

  // presence and bots (L6, world/presence_world.cpp)
  void register_presence_handlers();
  void presence_enter(const CharacterRecord& c);
  void presence_leave();
  void on_fishing_sent(const net::Message& m);  // what W4 sent the player, relayed to the others
  struct PendingCast {
    float x = 0, z = 0;
  } pending_cast_;
  std::optional<BiteDecision> finishing_bite_;

  WorldConfig config_;
  net::Link login_link_;
  net::Link game_link_;
  net::PacketManager packets_;
  net::Connection login_conn_;
  net::Connection game_conn_;
  ProfileData profile_;
  bool persist_ = true;
  int saves_ = 0;
  Session session_;
  FrameTap frame_tap_;
  std::unique_ptr<FishingService> fishing_;  // W4
  std::unique_ptr<InventoryGear> fishing_gear_;  // W4: gear checks + bait use over the inventory
  std::unique_ptr<CashService> cash_;            // L5
  std::unique_ptr<AquariumService> aquarium_;    // L1b: Aqua* rules (world/aquarium.*)
  std::unique_ptr<Presence> presence_;           // L6
  std::unique_ptr<BotDirector> bots_;            // L6
  std::unique_ptr<QuestService> quests_;         // L2
  std::unique_ptr<TournamentService> tournament_;  // L4

  // L3 (world_cooking.cpp)
  void create_cook_services();
  void register_cook_handlers();
  void cook_enter_zone(const CharacterRecord& c);  // after the world-entry pushes
  void cook_leave_zone();
  void cook_tick(float dt);
  nlohmann::json cook_state_json() const;
  std::unique_ptr<BaitCollectionService> bait_;
  std::unique_ptr<CookingService> cooking_;
  std::map<int, std::optional<CookMap>> cook_map_cache_;
};

}  // namespace fc::world
