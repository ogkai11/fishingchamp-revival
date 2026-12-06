// FLAquaControl (FL_2DUI\FLAquaControl.cpp, phase L1c): the UI manager of state 5, the aquarium.
//
// ctor (0x1688 bytes): +4 Init, +8 Release
// Render Input Message GoPage.
// Created by UI state 5 (FL2DUI ctor).
//
// Pages: +4 the page drawn and fed input now, +8 the page underneath, the select page while
// the exhibit is open, the slot the next page loads into, file names.
//   AquaSelect.mpd   page slot 3, loaded by Init: fish data, keep-net, aquarium grid, aquarium
//                    list (shows 0x2083000/01/02/04/06/05)
//   AquaMain.mpd page slot 1 (GoPage 1): the tank view bars (shows
//                    0x2083011 / 0x2083014, proc mode 6)
//   AquaShop.mpd page slot 1 (GoPage 2): 0x2083056/54/55/53/52/50
//   AquaExhibit.mpd page slot 1 (GoPage 3): the public room (shows
//                    0x2083060/62/63/64/65, proc mode 4); the aquarium bag is saved
//   back: the select page again (proc mode 1)
// The background AquaBG.mpd (0x2080003) is loaded by Init.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "fl_2dui/managers/managers.h"

namespace fc::ui {

class AquaGame;
class Panel;

// Class tags (SH/a5/classes_exe.json).
namespace aqua {
inline constexpr std::uint32_t kSelectState = 0x2083000, kSelectNet = 0x2083001, kSelectFish = 0x2083002,
                               kSelectTop = 0x2083003, kSelectCondition = 0x2083004, kSelectList = 0x2083005,
                               kSelectCheck = 0x2083006;
inline constexpr std::uint32_t kMainTop = 0x2083010, kMainLower = 0x2083011, kMainCondAqua = 0x2083012,
                               kMainCondFish = 0x2083013, kMainFunctional = 0x2083014, kMainFeed = 0x2083015;
inline constexpr std::uint32_t kShopBox1 = 0x2083050, kShopPurse = 0x2083052, kShopState = 0x2083053,
                               kShopBuy = 0x2083054, kShopUpgrade = 0x2083055, kShopLower = 0x2083056,
                               kShopTop = 0x2083057;
inline constexpr std::uint32_t kExhibitTop = 0x2083060, kFavourites = 0x2083062, kLatest = 0x2083063,
                               kUnity = 0x2083064, kWeek = 0x2083065;
inline constexpr std::uint32_t kAquaBg = 0x2080003, kSystemMenu = 0x2089903;
inline constexpr std::uint32_t kListSel = 0x2073005, kNetListSel = 0x2073001, kFavouritesBox = 0x2073062,
                               kLatestBox = 0x2073063, kUnityBox = 0x2073064, kWeekBox = 0x2073065;
inline constexpr std::uint32_t kMsgOne = 0x2089000, kMsgTwo = 0x2089100;
inline constexpr std::uint32_t kRowColor = 0xFFE0DD75;  // list row colour
inline constexpr int kBagSlots = 50;
inline constexpr int kGridSlots = 20;                   // aquarium grid frames
inline constexpr int kNetRows = 9;                      // FNListSel rows
}  // namespace aqua

class AquaControl final : public UiManager {
 public:
  AquaControl(UiRoot& root, AquaGame* game) : UiManager(root), game_(game) {}
  const char* name() const override { return "Aqua"; }
  bool init(std::string& error) override;
  void release() override;
  void render(UiRenderer& r) override;     // the current page only
  void update(float dt) override;
  bool input(const UiInput& in) override;
  bool message(std::uint32_t msg, int a, int b, int c) override;
  std::vector<Page*> pages() const override;

  AquaGame* game() const { return game_; }
  Page* current() const { return cur_; }

  // 1 AquaMain (tank view), 2 AquaShop, 3 AquaExhibit.
  bool go_page(int n);
  // back to the select page (from = 2 when leaving the exhibit).
  void back(int from);
  // the aquarium system menu (MENU / Escape).
  void system_menu();
  // The handler-driven refreshes (net::AquaGlobals::events, drained by fl_main each frame).
  void on_status_reply();
  void on_feed_reply();            // (+ page unless page 6)
  void on_water_reply();           // (+ page unless page 2)
  void on_upgrade_reply();         // on the upgrade panel
  void on_list_changed();          // AquaListNotify / AquaAddNotify: list rows

  // ---- FLAquaControl fields the panels share (offsets of the 0x1688-byte object)
  Panel* net_panel = nullptr;                   // FLCAqua_Select_FishingNet
  std::array<std::uint16_t, 6> cond_values{};   // (shows them)
  bool leaving = false;                         // a page switch is under way
  bool lower_shown = false;
  std::array<int, aqua::kGridSlots> aqua_checks{};  // (AquaCheck ticks)
  int net_sel = 0;                              // selected keep-net row + 1 (0 none)
  int aqua_sel = 0;                             // selected aquarium slot + 1 (0 none)
  int net_scroll = 0;                           // keep-net list top row
  int net_count_cache = 0;
  int max_length = 0;                           // the tank's largest fish (cm)
  std::int16_t camera_count = 6;                // (the AQU views; wraps on it)
  int feed_cost = 0;
  int has_carnivore = 0, has_herbivore = 0;
  std::array<std::uint8_t, 8> status_on{};      // status page flags 1..8
  std::array<std::int16_t, aqua::kGridSlots> fish_status{};  // per fish (100 = none)
  int list_pick = 0;                            // list row the box 1000 asks about
  int upgrade_index = 0;
  int anim_upgrade = 0, anim_buy = 0, anim_box = 0;  // shop animations

  // the fish status page (1..8).
  void show_status_page(int page);
  // all eight status checks.
  void refresh_status();
  void status_check(int page);  // one of the eight (the table of the ctor)
  // (the condition buttons): toggles the page.
  void toggle_status_page(int page);

 private:
  bool load_into(const char* file, int slot, std::string& error);
  void show_select_panels();
  void show_main_panels();
  void show_shop_panels();
  void show_exhibit_panels();
  Control* root_of_current() const;
  // 1 hides the panel, 2 shows it at (x, y).
  void show_hide(int a, int x, int y, std::uint32_t tag);

  AquaGame* game_ = nullptr;
  Page* cur_ = nullptr;     // +4
  Page* prev_ = nullptr;    // +8
  Page* select_ = nullptr;  // (while the exhibit is open)
  int cur_slot_ = 3, prev_slot_ = 0, select_slot_ = 0;
};

}  // namespace fc::ui
