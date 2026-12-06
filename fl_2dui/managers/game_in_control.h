// FLGameInControl: the in-game UI manager of state 7 (created by the UI
// state-7 begin = `new` 0x54 bytes, ctor) and the sub UI FLGameInSubControl
//
// FLGameInControl
//   Update per-frame tick of the GameInUI / shop pages' panels
//   Init GameInUI.mpd -> page slot 3, hide all, init all, then the HUD panels
//   Release slot 3 released (and the sub UI)
//   Render the two pages
//   Input window messages: mouse to the pages, WM_KEYUP Tab/Enter/Escape
//   Message (shop page panels) and (GameInUI panels)
//   Shop.mpd / CashShop.mpd -> slot 1 (phase G5)
//   slot 1 released (G5)
// Object fields used here: GameInUI page, shop page, page root, "a
// panel holds the keyboard" (ignores key-ups while set).
//
// The HUD part of MainGame's per-frame input (hotkeys) is `hotkeys()`; G3's MainGame
// proc calls it every frame in state 7. The minimap image (FLMiniMap, ctor
// init, marker, draw) is drawn here, below the UI pages, while the minimap
// panel is open (the original draws it from MainGame's render before the UI).
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>

#include "engine/render/texture.h"
#include "fl_2dui/managers/chat_log.h"
#include "fl_2dui/managers/game_in_context.h"
#include "fl_2dui/managers/managers.h"
#include "fl_2dui/panels/game_in_items.h"
#include "fl_2dui/panels/word_filter.h"

namespace fc::ui {

// Class tags of the GameInUI panels the HUD ports (registrations SH/a5/classes_exe.json).
namespace gamein {
inline constexpr std::uint32_t kMiniMap = 0x2082101;         // FlCGameInMiniMap
inline constexpr std::uint32_t kChatList6 = 0x2082103;       // FlCChattingList6Pannel
inline constexpr std::uint32_t kBottom = 0x2082110;          // FlCMainPannelBottom
inline constexpr std::uint32_t kChatList9 = 0x2082123;       // FlCChattingList9Pannel
inline constexpr std::uint32_t kChatList13 = 0x2082124;      // FlCChattingList13Pannel
inline constexpr std::uint32_t kMainPanel = 0x2082125;       // FlCMainPannel
inline constexpr std::uint32_t kChatEdit = 0x2082127;        // FlCChattingEditPannel
inline constexpr std::uint32_t kMyChaInfo = 0x2082128;       // FlCGameInMyChaInfo
inline constexpr std::uint32_t kGameTime = 0x2082129;        // FlCGameInTime
inline constexpr std::uint32_t kSystemChat = 0x2012122;      // FlCSystemChattingPannel
inline constexpr std::uint32_t kInfoBox = 0x2089000;         // common: message box
inline constexpr std::uint32_t kGameSystemMenu = 0x2089902;  // common: exit prompt of state 7
inline constexpr std::uint32_t kHotKeyFrame = 0x2082510;     // common popup HOTKEY.mpd
inline constexpr std::uint32_t kLevelInfo = 0x2082520;       // common popup LEVEL_GRADE_INFO.mpd
inline constexpr std::uint32_t kGradeInfo = 0x2082530;
inline constexpr std::uint32_t kFishingOnHelp = 0x2082540;   // common popup FishingOn_Help.mpd
inline constexpr std::uint32_t kAlbum = 0x2083502;           // sub UI: FLCFishAlbumFrame
}  // namespace gamein

class GameInControl : public UiManager {
 public:
  GameInControl(UiRoot& root, GameInContext& ctx);
  ~GameInControl() override;
  const char* name() const override { return "GameIn"; }
  bool init(std::string& error) override;
  void release() override;
  void update(float dt) override;                      // (+ panel ticks)
  void render(UiRenderer& r) override;                 // (+ minimap)
  bool input(const UiInput& in) override;
  bool message(std::uint32_t msg, int a, int b, int c) override;
  std::vector<Page*> pages() const override;
  Page* page() const { return page_; }
  // The item / shop part of FLGameInControl (phase G5UI, fl_2dui/panels/game_in_items.h): the
  // inventory, keep-net and balloon frames of GameInUI and the shop page (slot 1).
  items::GameInItemsUi& items() { return items_; }
  // A HUD button / hot key / menu action: the item and shop ones go to G5UI's GameInItemsUi,
  // the rest to the context (G3 ...).
  bool action(HudAction a, int arg);
  // (the HUD part): back to the zone view after the shop: bars, clock, chat window
  // of the current size, chat input, player box, the minimap if it was open.
  void restore_hud();

  // ---- the API other phases call (G3 MainGame proc, G4 fight HUD, G5 item panels, G6 handlers)
  GameInContext& ctx() { return ctx_; }
  // the UI part: hotkeys I E N U C T H P L, F1/F2 quick slots. Call once per frame
  // in state 7 (after the keyboard poll). Does nothing while the chat box has the keyboard.
  void hotkeys(HudKeyboard& kb);
  // a system line in the current chat tab (orange), shown at once.
  void system_line(std::string_view text_cp949);
  // L4c: system lines that came before the HUD existed (the chat log is a global in the
  // original: TMTCreateNotify's "... created a new tournament room right now." arrives with the
  // zone entry, before FLGameInControl's Init). Init moves them into the log.
  static std::vector<std::string>& early_lines();
  // ChatNotify (the HUD part): "%s : %s" into the chat log, then the chat windows
  // are refreshed. type 7: avatar emote stop, types 10..16 (not 0x10): emote + balloon (G3).
  void on_chat_notify(std::int32_t object_id, std::string_view name_cp949, std::string_view text_cp949, int type);
  // chat tab (MainGame): 0 general, 1, 3 system, 4 whisper, 8.
  void set_chat_tab(int tab);
  int chat_tab() const { return chat_tab_; }
  // chat window size 0 (6 rows), 1 (9), 2 (13), 3 (hidden).
  int chat_size() const { return chat_size_; }
  void set_chat_size(int size);  // (windows and tab-bar layout)
  // the chat edit box's Enter. Returns false for an empty line.
  bool submit_chat(std::string_view text_cp949);
  const ChatLog& chat_log() const { return log_; }
  ChatLog& chat_log() { return log_; }
  const WordFilter& word_filter() const { return filter_; }
  WordFilter& word_filter() { return filter_; }
  // the chat input panel is shown; typing mode toggled on.
  bool chat_input_shown() const { return chat_input_shown_; }
  // The minimap (FLMiniMap visible): its texture is drawn under the UI while open.
  bool minimap_open() const { return minimap_open_; }
  void set_minimap_open(bool on) { minimap_open_ = on; }
  // Lets other phases handle a GameInUI panel message this file does not port (G4b fight HUD,
  // G5 inventory/shop, L-phases). The hook runs instead of the built-in case.
  using MessageHook = std::function<bool(int a, int b, int c)>;
  void set_message_hook(std::uint32_t msg, MessageHook hook) { hooks_[msg] = std::move(hook); }
  // (hotkey L, system menu CATALOG): the fish album of the sub UI on / off.
  void toggle_album();
  // L11: FLGameInControl, where the character info tick puts the stat
  // balloon 0x2082137 (shown at + (0xC, -10)).
  Point& balloon_pos() { return balloon_pos_; }
  // quick slot use (F1 / F2, right click); true when ItemUseReq was sent.
  bool use_quick_slot(int slot);
  // Quick-slot use cooldown (seconds; consumables of ITEM category 4).
  float& item_cooldown() { return item_cooldown_; }
  void log(const std::string& s);

 private:
  void layout_chat();
  void refresh_chat_lists();          // the a = 5 broadcasts
  void exit_prompt();                 // Escape / MENU in state 7 (case 0x1B, 0x17)
  void draw_minimap(UiRenderer& r);
  bool ensure_minimap_textures();

  GameInContext& ctx_;
  Page* page_ = nullptr;              // GameInUI.mpd (slot 3)
  items::GameInItemsUi items_;        // shop page and the item frames (G5UI)
  bool shop_was_open_ = false;
  ChatLog log_;
  WordFilter filter_;
  int chat_tab_ = 0;                  // MainGame
  int chat_size_ = 0;
  bool chat_input_shown_ = false;
  bool minimap_open_ = false;         // FLMiniMap (mirrors it)
  float item_cooldown_ = 0.0f;
  bool album_open_ = false;           // MainPannel (hotkey L)
  Point balloon_pos_{};
  std::map<std::uint32_t, MessageHook> hooks_;
  std::function<bool(int)> prev_box_ok_;  // L4c: the box OK hook before ours
  render::Texture mmap_tex_, point_tex_;  // FLMiniMap (MMAPxx.BMP), (MMAPCPOINT.TGA)
  int mmap_index_ = -1;
  bool mmap_tried_ = false;
};

// FLGameInSubControl: GameInUISub.mpd or Quest.mpd in page slot 4, loaded when
// one of its panels is first shown, panels shown/hidden at fixed
// positions. Phases G6 (album, fish-god result) and L2 (quest) fill in the panels.
class GameInSubControl : public UiManager {
 public:
  using UiManager::UiManager;
  const char* name() const override { return "GameInSub"; }
  bool init(std::string&) override { return true; }
  void release() override;
  bool message(std::uint32_t msg, int a, int b, int c) override;
  std::vector<Page*> pages() const override { return {page_}; }
  bool input(const UiInput& in) override { return dispatch(page_, in); }
  // makes sure the page that holds `tag` is loaded.
  bool ensure_page(std::uint32_t tag);

 private:
  Page* page_ = nullptr;
  std::string file_;
};

// Registers the HUD panel and control classes (idempotent).
void register_game_in_panels();

// The G5UI part of an action (shops, inventory pages, keep-net) on the live GameInItemsUi;
// false when the action is not an item action or no item UI is up.
bool item_action(UiRoot& root, HudAction a, int arg);

// Archive slot numbers (engine/assets ArchiveId) for load_archive_texture.
inline constexpr int kArchiveInterface = 2, kArchiveItemIcon = 3;
// An image of an IGD archive as a texture (D3DX-style decode, no colour key). False when the
// file is missing or there is no device (logic tests).
bool load_archive_texture(UiRoot& root, int archive, std::string_view name, render::Texture& out);

}  // namespace fc::ui
