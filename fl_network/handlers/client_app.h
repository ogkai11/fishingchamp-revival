// What the ported handlers need from the rest of the client (FLApp, UI, data, sockets).
//
// The original handlers call FLApp methods, the UI bus and the item tables
// directly. fl_network sits below fl_main, so the handlers reach them through this interface;
// fl_main implements it over FLApp (fl_main/client_session.*) and tests use a fake.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace fc::net {

// ITEM.FOB values (find by code)
// return for an item; used by the bag/equipment setters for items outside categories 1..6.
struct ItemStats {
  std::int32_t a = 0;  // (ITEM)
  std::int32_t b = 0;  // (ITEM)
  std::int32_t c = 0;  // (ITEM)
  std::int32_t d = 0;  // (ITEM)
  std::int32_t e = 0;  // (ITEM)
};

// W4: FISH.FOB values the fishing handlers read (stride 0x70).
struct FishInfo {
  std::uint16_t catalog_no = 0;
  std::uint16_t category = 0;    // (0 normal, 1 boss)
  std::string name;
  float f5105 = 0;
  float f5106 = 0;
  float f5107 = 0;
};

// W4: what the fishing handlers tell the avatar / UI side (G3/G4 implement the reactions).
enum class FishingEvent {
  kSeatRefused,   // TakeChairReply 0/4 (avatar)
  kSeated,        // TakeChairReply 1 (avatar, UI 0x2082102)
  kReady,         // FishingReadyNotify (avatar)
  kCorkLanded,    // ThrowCorkReply 1
  kNightHint,     // chemilight hint
  kBite,          // BiteFishNotify (S4)
  kFightStart,    // StrikeFishReply
  kCaught,        // FightingFinishReply 1
  kLost,          // FightingFinishReply 2: the rod broke, stand up (FG count frame 0x2082150 hidden)
  kFinishError,   // FightingFinishReply 0 (the fish got away, stay seated) or other (log 0x1AB)
  kRiseChair,     // RiseChairNotify (stand-up)
  kLevelUp,       // LevelUpNotify (effects 8/9, sound 6 / 0xB)
  kCatalogRegistered,  // CatalogUpdateReply 1 (UI 0x2082109)
  kTakeChairReply,     // G3: TakeChairReply, any status (value): avatar part
};

// L3: what the bait / cooking handlers tell the avatar and UI side (G3 / the cooking UI).
enum class CookEvent {
  kBaitStart,    // CollectBaitStartNotify: (bait state, BC001/BC002)
  kBaitResult,   // CollectBaitFinishNotify: (BC004/5/6 after BC003)
  kReward,       // CollectBaitFinishReply with an item: temporary inventory + UI 0x2082104
  kCookStart,    // StartCookingReply 1 / StartCookingNotify: (CM001/CM002)
  kCookFrame,    // StartCookingReply 1: the cooking frame opens (value = kind)
  kCookFinish,   // FinishCookingNotify: (CM003, BC004/5/6)
};

class ClientApp {
 public:
  virtual ~ClientApp() = default;

  // ---- FLApp ----
  virtual int state() const = 0;
  virtual void set_state(int state) = 0;
  virtual void state_tick() = 0;                // state manager tick, at once
  virtual int return_state() const = 0;
  // writes (AquaListNotify clears it). L1a; default ignores it.
  virtual void set_return_state(int state) { (void)state; }
  virtual void set_login_expected(bool on) = 0;
  virtual void set_game_expected(bool on) = 0;
  virtual void start_clock(int hour, int minute) = 0;
  // after storing hour/minute: in state 7 it updates the sun, sky and lamps
  // Filled in by the world-scene phases (R3/G6).
  virtual void game_time_changed(int hour, int minute) { (void)hour, (void)minute; }
  // (MainGame proc): weather/sky (G6).
  virtual void weather_changed(int type, int value) { (void)type, (void)value; }

  // ---- procs and UI ----
  // the ServerChoice proc's "character list received" flag
  // The original dereferences the proc without a check, so it needs state 2.
  virtual void server_choice_set_char_list_flag() {}
  // (0, sel): CharChoice proc refreshes the character preview.
  virtual void char_choice_refresh() {}
  // tail: the zone frame of the character-select UI shows the new list (G2).
  virtual void zone_list_refreshed() {}
  // FL2DUI::Broadcast(msg, a, b, c).
  virtual void ui_broadcast(std::uint32_t msg, int a, int b, int c) = 0;
  // a system line in the chat window.
  virtual void system_chat(int gamein_id) { (void)gamein_id; }
  // tail: the in-game UI's panel FlCGameInMyChaInfo,
  // gets (the exp %, bar, level and grade texts).
  virtual void refresh_player_panel() {}
  // L11, case 1: when the sub UI holds the album its page is
  // filled again (FLCFishAlbumFrame).
  virtual void refresh_album() {}

  // ---- items (W3 handlers, item_handlers.cpp); the UI/avatar side is G5 ----
  // with wear != 0: the local
  // avatar puts the item on (key 0: takes the part of `slot` off).
  virtual void wear_item(std::int32_t item_key, int slot) { (void)item_key, (void)slot; }
  // status 1: FLShop list 200-byte entries, item key at
  // the entry with the bought key is removed.
  virtual void shop_bought(std::int32_t item_key) { (void)item_key; }
  // tail: sell-list cleanup (fish)
  // the shop window refresh.
  virtual void shop_sold(int container, int slot) { (void)container, (void)slot; }
  // tail: fish entries dropped from FLItemManager
  // the shop window refresh.
  virtual void fish_sold_all() {}
  // tail: in state 5 (aquarium) the sub-UI's pending-move counter.
  virtual void item_moved() {}

  // ---- data ----
  // loads the shop file of avatar `index` (0..3). False = load failed
  // (the ZoneJoinReply handler then logs out and quits).
  virtual bool load_avatar_shop(int index) { (void)index; return true; }
  virtual std::optional<ItemStats> item_stats(std::int32_t item_key) { (void)item_key; return std::nullopt; }
  // ITEM of an item (a bought rod's durability).
  virtual std::int32_t item_durability(std::int32_t item_key) { (void)item_key; return 0; }

  // ---- fishing (W4) ----
  virtual std::optional<FishInfo> fish_info(std::uint32_t fish_id) { (void)fish_id; return std::nullopt; }
  // (STRINGDATA) and the GAMEINMESSAGE pointer table (texts by id).
  virtual std::string string_data(int id) { (void)id; return {}; }
  virtual std::string gamein_text(int id) { (void)id; return {}; }
  // a line in the chat window. Default: logged by the handlers.
  virtual void chat_line(const std::string& text) { (void)text; }
  // the client clock as hours (h + m/60); nullopt -> GameTimeNotify's hour:minute.
  virtual std::optional<float> clock_hour() { return std::nullopt; }
  // chemilights the player carries (night hint at level < 11).
  virtual int chemilight_count() { return 0; }
  // The avatar / UI side of the fishing handlers (G3/G4).
  virtual void fishing_event(FishingEvent ev, std::int32_t object_id, std::int32_t value) {
    (void)ev, (void)object_id, (void)value;
  }
  // play sound effect `id` (S1).
  virtual void play_sound(int id) { (void)id; }

  // ---- L5: cash shop, item use, lucky box, renames (cash_handlers.cpp) ----
  // ITEM "use kind" of an item (4 HP, 5 exp/ping, 6 scan, 7
  // shoestring, 8 renamer, 0x11/0x12 lucky box); -1 = unknown item.
  virtual int item_use_kind(std::int32_t item_key) { (void)item_key; return -1; }
  // the avatar's item motion/effect (0x13..0x16
  // stat food, 0x28 exp, 0x29 ping, 0x2A scan) - G3/X1 draw it.
  virtual void avatar_motion(int motion, std::int32_t object_id) { (void)motion, (void)object_id; }
  // "event box_01.i3d" (1, opening) / "event box_02.i3d" (2, opened)
  // on an avatar; 0 = none.
  virtual void lucky_box_animation(std::int32_t object_id, int box) { (void)object_id, (void)box; }
  // tail: the original opened the billing page in a browser.
  // OFFLINE: never opens anything (the text only says how much free cash was added).
  virtual void open_charge_page(const std::string& text) { (void)text; }
  // (avatar name) + (name label) after a rename.
  virtual void avatar_renamed(const std::string& name) { (void)name; }
  // ---- quests (L2, quest_handlers.cpp) ----
  // the ITEM.FOB name of an item key (nullopt = not in ITEM.FOB, the
  // FinishQuestReply handler then logs "QUEST_FINISH_REPLY ItemID No Search").
  virtual std::optional<std::string> item_name(std::int32_t item_key) { (void)item_key; return std::nullopt; }
  // the sub-UI show/hide of the quest windows.
  virtual void sub_ui_broadcast(std::uint32_t msg, int a, int b, int c) { (void)msg, (void)a, (void)b, (void)c; }
  // ---- bait collection and cooking (L3, cook_handlers.cpp) ----
  // For my avatar the handlers call it for the reactions; for another object id it asks whether
  // that avatar exists (the original walks the avatar list and logs "%d - Character Not
  // Found.." when it does not; offline there is nobody else until L6). Return true = handled.
  virtual bool cook_event(CookEvent ev, std::int32_t object_id, std::int32_t value) {
    (void)ev, (void)object_id, (void)value;
    return false;
  }

  // ---- sockets ----
  virtual bool connect_login() = 0;                                      // mode 1: 127.0.0.1:4000
  // Sleep(ms) inside a handler (CheckOutReply: Sleep(0x5DC) before the login
  // reconnect). The app blocks like the original; headless fakes skip it.
  virtual void block_ms(int ms) { (void)ms; }
  virtual bool connect_game(const std::string& host, std::uint32_t port) = 0;  // mode 0
  // LogoutReq + on both connections (ZoneJoinReply shop failure).
  virtual void disconnect_all() {}
};

}  // namespace fc::net
