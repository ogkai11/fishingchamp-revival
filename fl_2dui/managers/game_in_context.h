// What the in-game HUD (FLGameInControl and its panels, phase HUD) reads from and asks of the
// rest of the client. fl_2dui sits below fl_network and fl_objects, so the original's direct
// reads of globals and objects go through this interface; fl_main implements it over
// net::GameGlobals, FLApp and (from G3) the local avatar (fl_main/hud_context.*).
//
// Original sources of each value:
//   player info, copy of the selected character getters
//                    level, grade, exp %, grade exp
//                    HP / max, gold
//   map / zone ChannelList row: map index; Map Select slot
//                    (TXTDATA ;MapName); zone (FlCGameInMyChaInfo)
//   game time FLApp, "changed" flag (set by
//                    GameTimeNotify, read and cleared by the clock's draw)
//   quick slots player info + slot*0x78, container 6
//   avatar MainGame proc: busy, seated
//                    position, chat-typing flag
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace fc::ui {

// The player-info fields the HUD shows.
struct HudPlayer {
  std::string name_cp949;
  int level = 0;
  int grade = 0;                 // 1-based index into TXTDATA ;PlayClass
  float exp_progress = 0.0f;     // a PERCENTAGE 0..100 (compares
                                 //   ftol(value) with 100 and feeds a bar of range 100; A-HUD-03)
  std::uint32_t grade_exp = 0;
  int hp = 0;
  int hp_max = 0;
  int gold = 0;                  // not drawn by any HUD panel (inventory, G5)
  // L11: the character info window (FlCCharacterInfo_Pannel)
  int strength = 0;
  int luck = 0;
  int focus_power = 0;
  int focus_rate = 0;
  int equip_capacity = 0;
};

// L11: one fish album (catalog) entry, + index * 0x50 (index = FISH catalog
// number - 1; written by CatalogListNotify and CatalogUpdateReply).
struct HudCatalogEntry {
  bool registered = false;
  std::int32_t fish_id = -1;     // (-1 when never registered)
  float length_cm = 0.0f;
  std::string date;              // "%4d-%2d-%2d"
  std::int32_t caught_map = 0;   // TXTDATA ;MapName index of the catch (A-L11-01)
};

// One quick-slot item (container 6; the 0x78-byte record).
struct HudItem {
  std::int32_t key = 0;          // [0] ITEM.FOB code; 0 = empty slot
  int count = 0;                 // [1] (u8) stack count, drawn when > 1
  int item_category = -1;        // ITEM: 4 = consumable with the use cooldown
  std::string icon;              // ItemIcon.IGD bag icon, ITEM
};

// The local avatar's position for the minimap marker and its heading.
struct HudPose {
  bool valid = false;
  float x = 0.0f, z = 0.0f;
  float yaw = 0.0f;              // radians; 0 draws the marker unrotated
};

// Actions the HUD buttons and hotkeys start that belong to other phases' code. The default
// implementation logs "not available yet" and returns false.
enum class HudAction : int {
  kStandUp,             // bottom panel "out of sit" (id 4): RiseChair flow (G3)
  kOpenShop,            // ping shop (id 5, G5)
  kOpenCashShop,        // cash shop (id 6, L5)
  kInventoryPage,       // inventory window page arg: 1 clothes, 2 tackle,
                        //   4 consumables: hotkeys I / E / U
                        //   the bottom "EQUIP" button (id 0x15) (G5)
  kKeepNetToggle,       // keep-net list: hotkey N, bottom "NET" (id 0x16) (G5)
  kCharacterInfo,       // hotkey C (FlCCharacterInfo_Pannel 0x2082111) (G5/G6)
  kTournament,          // hotkey T (FlCTournamentFrame 0x2082401) (L4)
  kQuickSlotPick,       // bottom radio click: pick/drop an item into quick slot arg (G5)
  kQuest,               // bottom "quest" (id 0x18, sub UI Quest.mpd, L2)
  kFriendsToggle,       // friend button (id 1) and hotkey P (FLCFriendListFrame 0x2082146)
  kFishingPoleOption,   // system menu 8 (FlCFishingPoll_Option 0x2082135) (G5/G6)
  kLeaveZone,           // system menu MAP-SELECT / AQUARIUM / CHARACTER-SELECT: arg = the state
                        //   to go to, 2 / 5 / 4 (ZoneExitReq ...) (G2/W2)
  kSoundOptions,        // unused since L9: OPTION calls open_options (panels/options_panel.h)
};

class GameInContext {
 public:
  virtual ~GameInContext() = default;

  // ---- data
  virtual HudPlayer player() const = 0;
  virtual int map_index() const = 0;      // 0..10 (minimap MMAP01..11, table)
  virtual int server_slot() const = 0;
  virtual int zone_id() const = 0;
  virtual bool pc_bang() const { return false; }  // 1 (LoginReply)
  virtual void game_time(int& hour, int& minute) const = 0;
  // true once after a GameTimeNotify; the clock's draw clears it.
  virtual bool take_game_time_changed() = 0;
  // L11: album entry `index` (0 .. FISH enabled count - 1).
  virtual HudCatalogEntry catalog_entry(int index) const { (void)index; return {}; }
  virtual int quick_slot_count() const { return 0; }
  virtual HudItem quick_slot(int slot) const { (void)slot; return {}; }
  virtual HudPose player_pose() const { return {}; }
  virtual bool avatar_busy() const { return false; }       // (fishing FSM running)
  virtual bool avatar_flag_100() const { return false; }
  virtual bool avatar_seated() const { return false; }
  // on the avatar FSM (MainPannel minimap button, Tab): a state in which the
  // minimap may not open [I]. False until G3/G4 provide the FSM.
  virtual bool avatar_blocks_minimap() const { return false; }
  // MSVC rand() (the original shares one CRT generator; the HUD draws tips and filter
  // replacement lines from it).
  virtual int rand() = 0;

  // ---- actions
  // for type != 100: ChatReq {text, type} on the game connection.
  virtual bool send_chat(std::string_view text_cp949, int type) = 0;
  // ItemUseReq for a quick slot. False when nothing was sent.
  virtual bool use_item(std::int32_t key, int container, int slot) { (void)key, (void)container, (void)slot; return false; }
  // avatar, "the chat edit box has the keyboard" (blocks hotkeys and
  // walking keys while typing).
  virtual void set_chat_typing(bool on) = 0;
  virtual bool chat_typing() const = 0;
  virtual bool action(HudAction a, int arg) { (void)a, (void)arg; return false; }
  // tail: the speaker's speech balloon (avatar) and, for types
  // 7 / 10..16, the emote stop / start on that avatar. G3/L6.
  virtual void chat_balloon(std::int32_t object_id, std::string_view text_cp949, int type) {
    (void)object_id, (void)text_cp949, (void)type;
  }
  virtual void log(const std::string& line) { (void)line; }
};

// The keyboard as polls it (LeInputDI8): IsDown latches the key,
// Pressed fires once on the first poll after its release. DIK codes.
class HudKeyboard {
 public:
  virtual ~HudKeyboard() = default;
  virtual bool is_down(int dik) = 0;
  virtual bool pressed(int dik) = 0;
};

}  // namespace fc::ui
