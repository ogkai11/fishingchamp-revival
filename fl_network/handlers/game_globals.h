// The client globals the session handlers write (FL_NETWORK handlers, phase W2).
//
// The original keeps these as loose globals in .data/.bss; GameGlobals gathers them into one
// struct with named members. Every member names the original address (or object offset) in a
// comment. Arrays keep the original element counts; strides of the original are noted where
// code computes addresses from them. Nothing here is copied from memory: handlers fill the
// members field by field (PLAN §1.2 decision 6).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "fl_network/handlers/quest_client.h"
#include "fl_network/handlers/tmt_state.h"

namespace fc::net {

// 0x78-byte item record (30 dwords) the handlers build on the stack and pass to the
struct ItemData {
  std::int32_t item_key = 0;    // [0] ITEM.FOB code (key bytes as an integer)
  std::uint8_t count = 0;       // [1] u8 (stack count or flag)
  std::uint32_t param_c = 0;    // [2]
  std::int32_t serial = 0;      // [3] unique item serial (server uid)
  std::uint8_t b10 = 0;         // [4] (always 0 from ItemListNotify)
  std::int32_t durability = 0;  // [5] (TryCast: < 1 -> "repair your rod")
  std::int32_t stat_e = 0;      // [6] value for non-category-1..6 items, else 0
  std::int32_t stat_a = 0;
  std::int32_t stat_b = 0;
  std::int32_t stat_c = 0;
  std::int32_t stat_d = 0;
  bool empty() const { return item_key == 0; }
};

// Equipment entry of one character ((char_index * 0x17 + slot) * 0x80).
struct EquipSlot {
  std::uint32_t container = 0;  // record container byte
  std::uint32_t slot = 0;       // record slot byte
  ItemData item;                // the record: key, count, param_c,
                                //   serial, durability and the 4 wire stats
};
inline constexpr int kEquipSlotsPerChar = 0x17;  // stride 0x17 * 0x80
inline constexpr int kCharSlots = 4;

// One character slot. The player-info object keeps a copy at
// (getters), so these offsets are also player-info + off.
struct CharSlot {
  std::uint32_t char_id = 0;
  std::uint8_t slot = 0;         // 1..4 (0 = empty slot)
  std::string name;              // (C string)
  std::uint32_t exp = 0;         // UpdateExpNotify kind 0 value
  float exp_progress = 0.0f;     // exp bar PERCENT 0..100 (MyCharList rec b, HUD, A-O1-04)
  std::uint8_t level = 0;        // (MyCharList rec a, reads it)
  std::uint8_t grade = 0;        // (MyCharList rec d)
  std::uint32_t f34 = 0;         // (zeroed by CharCreateNotify)
  std::uint32_t grade_exp = 0;   // (MyCharList rec c; UpdateExpNotify kind 1)
  std::int32_t gold = 0;         // (MyCharList rec e; UpdateGoldNotify)
  std::int32_t second_currency = 0;  // (UpdateGoldNotify second field)
  // UpdateAbilityNotify outside state 7 writes here.
  std::int32_t strength = 0;
  std::int32_t luck = 0;
  std::int32_t focus_power = 0;
  std::int32_t focus_rate = 0;
  std::int32_t equip_capacity = 0;
  std::int32_t hp = 0;           // (MyCharList rec f, CharCreateNotify c)
  std::int32_t hp_max = 0;       // (MyCharList rec g, CharCreateNotify d)
  std::int32_t f60 = -1;
  bool items_cleared = false;    // dwords set to -1 (inventory copy) by the same
};

// One Map Select server entry (filled).
struct ServerEntry {
  std::uint32_t id = 0;          // ServerList id 10..20
  std::uint32_t port = 0;
  std::string name;
  std::string host;
  std::array<std::uint32_t, 4> u16s{};  // the four u16 of the record
  // a slot with port == 0 and id == 0 is disabled.
  bool disabled() const { return port == 0 && id == 0; }
};
inline constexpr int kServerSlots = 11;  // 0x510 dwords cleared = 18 * 0x48 bytes, 11 used

// One ChannelList row (13 dwords; 0xC3 dwords = 15 rows set to -1).
struct ChannelRow {
  std::int32_t channel_id = -1;  // sent back in ZoneJoinReq
  std::int32_t map_index = -1;   // LoadMap file, minimap, shop rows
  std::string name;
  std::int32_t load_a = -1;      // three numbers shown by the channel UI [I]
  std::int32_t load_b = -1;
  std::int32_t load_c = -1;
};
inline constexpr int kChannelRows = 15;

// One ZoneList entry (cleared up to entries).
struct ZoneEntry {
  std::int32_t id = -1;          // (-1 after the clear)
  std::string name;
  std::int32_t f2 = 0;
};
inline constexpr int kZoneEntries = 13;

// Keep-net / aquarium fish entry (player info).
struct FishEntry {
  std::int32_t fish_id = -1;     // slot*4 (-1 = empty)
  float length_cm = 0.0f;
  // slot*4: the TXTDATA ;MapName index of the catch, shown by the album,
  // the fish info panel and the aquarium select panel (L11, A-L11-01).
  std::uint32_t value = 0;
  std::uint32_t caught_time = 0; // slot*4
  std::string date;              // slot*0x40 ("%4d/%02d/%02d")
};

// The player-info object (pointer, 0xBFD8 bytes; cleared).
struct PlayerInfo {
  static constexpr int kBagItems = 50;  // 0x1774 / 0x78
  // Bags: container c + c * 0x1774 (c = 1, 2, 4); capacity byte right
  // after the 50 items + c * 0x1774.
  std::array<std::array<ItemData, kBagItems>, 5> bags{};
  std::array<std::uint8_t, 5> bag_capacity{};
  std::array<FishEntry, kBagItems> keep_net{};        // container 3
  std::uint8_t keep_net_capacity = 0;
  std::array<FishEntry, kBagItems> aqua_fish{};       // container 10
  std::uint8_t aqua_fish_capacity = 0;                // (clamped to 0x32)
  std::uint32_t f952c = 0;
  std::array<ItemData, 2> quick_slots{};              // container 6, + slot*0x78
  std::array<ItemData, 14> equipment{};               // slots 1..13
  CharSlot info;                                      // copy of the selected char slot
};

// Cash / event bag (container 7, stores it in the cash-shop object).
struct CashBag {
  static constexpr int kItems = 50;
  std::array<ItemData, kItems> items{};
};

// ---- W4: the fishing state the fishing handlers write (fishing_handlers.cpp) ----

// One catalog (album) entry ((catalog_no - 1) * 0x50).
struct CatalogSlot {
  std::int32_t fish_id = -1;     // (-1 until registered: fills new slots with -1)
  float length_cm = 0.0f;
  std::string date;              // char[64] "%4d-%2d-%2d"
  std::int32_t caught_map = 0;   // TXTDATA ;MapName index of the catch (album, A-L11-01)
  std::uint32_t registered = 0;  // once registered (asks before replacing)
};
inline constexpr int kCatalogSlots = 128;  // catalog numbers 1..85 in the shipped FISH.FOB

// The last FightingFinishReply record (copy).
struct FinishRecord {
  std::uint32_t fish_id = 0;
  float length_cm = 0.0f;
  std::uint32_t caught_time = 0;
  std::uint32_t value = 0;
  std::uint8_t category = 0;     // (3 = keep-net)
  std::uint8_t slot = 0;
  std::int32_t reward_item_key = 0;  // (0 = no reward popup 0x2082104)
};

// The local fisher: FLMyAvatar fishing fields and its FLFish avatar +0x?? object, getters
// as far as the network handlers write them. G4a/G4b own the rest.
struct FishingClient {
  int take_chair_status = -1;     // last TakeChairReply status
  bool seated = false;            // TakeChairReply 1 .. RiseChairNotify
  int ready_count = 0;            // FishingReadyNotify for my object
  int cork_landed = 0;            // ThrowCorkReply 1 count
  int night_hint = 0;             // chemilight hint shown
  // FLFish (on BiteFishNotify):
  std::int32_t fish_id = -1;
  std::uint16_t fish_category = 0;  // FISH
  float bite_size = 0.0f;         // the length in cm, shown by FlCFightingFishInfo
  int size_group = 0;             // 1..5 (15/50/100/300 cm)
  int size_class10 = 0;           // 1..10 (20..150 cm)
  int size_class3 = 0;            // 1..3 (50/200 cm)
  float distance = 0.0f;          // size * f5106 (x0.15 below level 11)
  std::uint32_t bite_a = 0;       // BiteFishNotify (unused)
  float bite_size_raw = 0.0f;     // G3: BiteFishNotify size as sent (the fishing core's on_bite)
  int bite_count = 0;
  // StrikeFishReply: 50 identical rows of 5 values (v * 100 >> 2) at fisher.
  bool fight_table_built = false;
  std::array<std::array<std::int32_t, 5>, 50> fight_table{};
  std::uint32_t strike_fish_id = 0;
  float strike_size = 0.0f;
  std::int32_t gauge_a = 0;       // (boss HUD)
  std::int32_t gauge_b = 0;       // percentage (boss HUD)
  std::int32_t fisher_flag_1034 = 0;  // flag, written only for category != 0
  std::array<std::int32_t, 5> strike_p_raw{};  // G3: StrikeFishReply p0..p4 as sent (FishingCore)
  std::uint8_t strike_flag_raw = 0;            // G3: StrikeFishReply flag as sent
  // FightingFinishReply
  int finish_status = -1;
  FinishRecord last_catch;
  int caught_count = 0, lost_count = 0;
  int last_exp_display = 0;       // the number prints ("You earned %d experience points")
  std::string last_catch_line;    // the chat line
  std::uint32_t event_flag = 0;   // (event fish 0x2B7)
  int level_ups = 0;              // LevelUpNotify for my object
  int catalog_pending_slot = -1;  // keep-net slot of the last CatalogUpdateReq (item)
};

// ---- FIX3: the session's catch list (FLItemManager, catch_list.h) ----
// A std::vector of 8-byte pairs: the fish id and the keep-net slot the fish went to. The Fish viewer
// (FlCRecentFishPannel 0x2082102) draws the newest three. Unbounded (vector growth).
struct CatchEntry {
  std::int32_t fish_id = 0;  // +0
  std::int32_t slot = 0;     // +4 (FightingFinishReply, zero-extended)
};

// ---- L5: cash shop, item use, lucky box, renames (cash_handlers.cpp) ----

// FLCSpecialItemFrame (UI 0x2082153, panel): one icon per running cash effect,
// 0 = ExpPower (0x110014), 1 = PingPower (0x110015), 2 = Shoestring (0x110016).
struct SpecialItemFrame {
  std::array<std::uint32_t, 3> active{};  // i*4 (second argument)
  std::array<std::uint32_t, 3> expiry{};  // i*4: time_t the tooltip prints
  bool shown = false;                     // UI 0x2082153 mode 2 / 1
};

// One stat-food bar of the panel: 100 steps of `step_s` seconds.
struct StatBar {
  int steps = 0;        // i*4 (100 at the start)
  float step_s = 0.0f;  // i*4 = value2 * 0.01f
  float elapsed = 0.0f;
};

struct CashClient {
  std::uint32_t waiting = 0;            // 1 while a cash request is out
  std::string charge_url;               // (CashChargeInfoReply, kept once)
  std::uint32_t shoe_bonus = 0;         // (ItemUse kind 9; read)
  float hp_item_cooldown = 0.0f;        // 10.0f after an HP item, counted down
  SpecialItemFrame special;
  std::array<StatBar, 4> stat_bars{};   // strength, luck, focus power, focus rate
  bool stat_frame_shown = false;        // UI 0x2082144
  bool scan_shown = false;              // UI 0x2082155 (ItemUse kind 8)
  std::uint32_t bag_use_pending = 0;    // bag-4 window (set after a use/lucky send)
  std::uint32_t quick_use_pending = 0;
  // Lucky box panel (FLC lucky box, UI 0x2082158).
  std::int32_t lucky_token = 0;         // rand() % 10000
  std::int32_t lucky_server_value = 0;  // LuckyBoxUsedStartReply +8
  int lucky_slot = 0;                   // bag-4 slot of the box
  bool lucky_panel_shown = false;       // UI 0x2082158
  int lucky_box_anim = 0;               // 1 = "event box_01" (opening), 2 = "event box_02" (opened)
  ItemData lucky_prize;                 // the prize record of LuckyBoxUsedFinishReply
  int lucky_prize_container = 0, lucky_prize_slot = 0;
  std::string lucky_prize_line;         // "%s%s": ITEM name + STRINGDATA 0x5D
  // Rename window (UI 0x2082145, panel).
  int rename_slot = -1;                 // bag-4 slot of the Renamer
  int name_check_status = -1;           // last CharNameCheckReply
  int rename_status = -1;               // last CharChangeNameReply
  // Create screen: FlCCharKinyoFrame (UI 0x2082604).
  bool kinyo_frame_shown = false;
  int kinyo_status = -1, kinyo_billing = -1;  // last CashItemBuyGameClientReply
  int last_cash_buy_status = -1;        // last CashItemBuyReply
  int last_item_use_kind = 0;           // last ItemUseReply kind (1)
  std::vector<std::pair<std::int32_t, std::uint32_t>> expired_items;
};

// ---- L3: bait collection, cooking and the temporary inventory (cook_handlers.cpp) ----

// The pending reward record (0x80 bytes, written from
// CollectBaitFinishReply / FightingFinishReply / EventRegistReply
// shown by FLCTemporaryInven_Frame, UI 0x2082104).
struct TempItem {
  bool valid = false;
  ItemData item;            // the 30-dword record
  std::int32_t slot = 0;
  std::uint8_t container = 0;  // (reply; 8 = temporary inventory)
};

// What the bait / cooking handlers write on the local avatar (FLBaseAvatar / FLMyAvatar fields)
// and the cooking UI selection.
struct CookClient {
  std::int32_t bait_time = 0;     // avatar: timeGetTime() sent in CollectBaitStartReq
  std::uint32_t bait_key = 0;     // avatar (CollectBaitStartNotify +8)
  int bait_result = -1;           // avatar (CollectBaitFinishNotify +4)
  int bait_state = 0;             // the bait state was requested
  std::uint8_t cook_kind = 0;
  std::uint32_t cook_key = 0;     // avatar (StartCookingReply +8)
  int cook_state = 0;             // the cooking state was requested
  int cook_finished = 0;
  // FlCInvenFishNetPannel's selected entry (slot, fish id), sent in StartCookingReq.
  int cook_slot = -1;
  std::int32_t cook_fish_id = -1;
  TempItem temp;
  std::uint32_t item_unprocessed = 0;  // FLApp: a reward is pending
  // counters (not in the original)
  int bait_starts = 0, bait_finishes = 0, rewards = 0, cook_replies = 0, cook_refused = 0, cook_finishes = 0;
};

struct GameGlobals {
  // ---- login (LoginReq is built from these; offline they stay empty) ----
  std::string account_id;
  std::string login_name;                // (also GSLoginReq name)
  std::uint32_t login_u32_a = 0;
  std::string login_str_c;
  std::uint32_t login_u32_b = 0;
  std::uint32_t login_u32_c = 0;
  std::uint32_t gs_key = 0;              // (LoginReply status 1, sent in GSLoginReq)
  std::int32_t login_reply_u32 = 0;      // (LoginReply)
  std::uint32_t d51508 = 0;              // cleared failure
  std::uint32_t checked_in = 0;          // after CheckInReply 1; gates the slot click
  std::uint32_t db2e94 = 0;              // cleared by CheckInReply 1

  // ---- Map Select (ServerListNotify) ----
  std::array<ServerEntry, kServerSlots> servers{};
  int selected_server_slot = 0;          // (control id - 1)
  int server_page = 0;                   // (slot + page * 12)
  std::uint32_t d51520 = 0;              // after a slot click

  // ---- channels and zones (game connection) ----
  std::array<ChannelRow, kChannelRows> channels{};
  int channel_count = 0;
  int channel_row = 0;                   // (only ever written as 0)
  std::array<ZoneEntry, kZoneEntries> zones{};
  int zone_count = 0;
  int zone_id = 0;                       // (zone UI selection; sent in ZoneJoinReq)

  // ---- characters ----
  std::uint32_t selected_char = 0xFF;    // index 0..3, 0xFF = none (char create)
  std::int32_t char_list_focus = 0;      // (MyCharList)
  std::array<CharSlot, kCharSlots> chars{};  // stride 0x1580
  std::array<std::array<EquipSlot, kEquipSlotsPerChar>, kCharSlots> char_equipment{};

  // ---- zone entry (ZoneJoinReply) ----
  std::uint8_t zone_char_slot = 0;       // (low byte: char slot 1..4)
  float spawn_x = 0.0f;
  float spawn_z = 0.0f;
  std::int32_t my_object_id = 0;         // (compared with every world object id)
  std::uint32_t new_player = 0;          // when level 1 with no exp
  std::uint32_t tutorial = 0;            // (TutorialNotify): ChannelList -> state 6

  // ---- world-entry pushes ----
  std::uint32_t game_time_received = 0;  // (GameTimeNotify)
  std::uint8_t game_hour = 0;            // FLApp
  std::uint8_t game_minute = 0;          // FLApp
  std::uint32_t ability_received = 0;    // (UpdateAbilityNotify in state 7)
  int weather_type = 0;                  // WeatherNotify on the
  int weather_value = 0;                 //   MainGame proc (kept here until G6 uses it)
  PlayerInfo player;
  CashBag cash_bag;                      // container 7

  // ---- fishing (W4) ----
  FishingClient fishing;                 // the local fisher (FLMyAvatar / FLFish fields)
  std::vector<CatchEntry> catch_list;    // FIX3: FLItemManager (catch_list.h)
  std::array<CatalogSlot, kCatalogSlots> catalog{};  // (stride 0x50)
  // the character the catalog belongs to; CatalogListNotify
  // starts a fresh catalog when it differs (L11).
  std::uint32_t catalog_owner = 0xFFFFFFFEu;
  std::uint32_t exp_bonus = 0;           // (ItemUse case 5: +20% exp, GAMEIN 0xF8)
  std::uint32_t ping_bonus = 0;          // (ItemUse case 6: +20% ping, GAMEIN 0xF9)
  std::uint32_t ui_exp_dirty = 0;        // after UpdateExp / LevelUp (UI refresh)

  // ---- L5: cash shop, item use, lucky box, renames (the cash balance itself is
  //      player.info.second_currency = player info, setter) ----
  CashClient cash;
  // ---- quests (L2) ----
  QuestClient quest;                     // FLQuestData + FLQuestPannel fields
  // ---- bait collection and cooking (L3) ----
  CookClient cook;
  // ---- tournaments (L4): FLTournament data + the globals its handlers use ----
  TmtClient tmt;

  // Counters for tests and the debug log (not in the original).
  int fish_list_records = 0;
  int item_list_records = 0;
};

}  // namespace fc::net
