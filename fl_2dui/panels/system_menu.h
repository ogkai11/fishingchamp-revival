// The system menus of common.mpd and the actions they share (FIX2).
//
// Three panels of common.mpd open from a MENU / system button or Escape:
//   FlCMapSystemMenu  0x2089901  states 1-4 (Map Select, character create / select)   this file
//   FlCGameSystemMenu 0x2089902  state 7 (the HUD MENU)               panels/game_in_panels.*
//   FlCAquaSystemMenu 0x2089903  state 5 (the aquarium)               panels/aqua_shop_panels.cpp
// Their buttons call the same five functions, which test the app state themselves:
//   map select, aquarium, character select, options,
//   game exit.
//
// FlCMapSystemMenu factory, ctor; handler sub-object
//   OnInit: caches its buttons by ControlID (1..7 -> + (id-1)*4)
//   OnShow: enables buttons 1..6, then disables per app state (FLApp):
//         state 2: 1 MAP MOVE, 2 AQUARIUM, 3 CHARACTER; state 3: 3; state 4: 3
//   handler: ids 1..6 close the menu with sound 1
//         and 1..5 then run their button's action; 6 (the X) only closes.
// Buttons (common.mpd): 1 "맵이동" map move, 2 "수족관" aquarium, 3 "캐릭터변경" change
// character, 4 "옵션" options, 5 "게임종료" game exit, 6 "MButton010" the X.
#pragma once

#include <cstdint>

#include "fl_2dui/panels/panel.h"

namespace fc::ui {

class UiRoot;

inline constexpr std::uint32_t kMapSystemMenuTag = 0x2089901;

class MapSystemMenuPanel final : public Panel {
 public:
  MapSystemMenuPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
};

// The shared actions. `root.game()` supplies the game side (FrontGame); without it only the UI
// part runs.
void system_map_select(UiRoot& root);
void system_aquarium(UiRoot& root);
void system_char_select(UiRoot& root);
void system_options(UiRoot& root);
void system_game_exit(UiRoot& root);

void register_system_menu_panels();

}  // namespace fc::ui
