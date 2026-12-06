// The front-screen panels of phase G2: Map Select (MapSelect.mpd) and character select
// (CharSelect.mpd) plus the character-create name window (CharCreate.mpd). The character-
// create choice panel itself lives in common_panels.* (started in U1, finished here).
//
// Each class names its original class, tag and methods it ports. Handlers are the
// panel's event function (the sub-object's); OnInit caches children by
// ControlID; OnShow; Tick; Draw = the interface's. Game actions go
// through ui::FrontGame (fl_2dui/front_game.h).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

#include "fl_2dui/panels/panel.h"

namespace fc::ui {

class FrontGame;

// a character name is ASCII letters/digits or cp949 double-byte characters in the
// ranges the original accepts, then the word filter (FrontGame::name_filtered).
// This is the character test only (`len` = bytes to check, like the original's second argument).
bool char_name_chars_ok(std::string_view name_cp949);

// The global map-list page of the zone frame (reset by the main menu's OnShow).
int& zone_page();

// FlCServerFrame (0x2082201): the 11 map tiles (radio buttons, ControlID 1..11)
// and the MENU button (0x20).
//   OnInit: tiles cached + (id-1)*4, MENU
//   Click: tile -> sound 1, the Map Select click FrontGame::map_select_click, the rest
//                    the 20 s reconnect timer; MENU -> sound 2, exit prompt
//   Tick: after 20 s without the character list: the wait box shows its "Reconnect"
//                    picture and the game socket reconnects
class ServerFramePanel : public Panel {
 public:
  ServerFramePanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  bool handle(Control& src, std::uint32_t event) override;
  void tick(float dt) override;

 private:
  bool timer_on_ = false;
  float timer_s_ = 0.0f;      // (start tick) -> elapsed seconds here
  float timer_len_s_ = 0.0f;  // (20.0)
  int timer_repeat_ = 0;
};

// FLCServerWait (0x2082203): the "connecting" box. OnInit: progress bar (1) range
// 100, value 0; the "Reconnect" picture (2) hidden. Tick: every 0.5 s the bar steps
// 0 -> 30 -> 66 -> 100 -> 0 ...
class ServerWaitPanel : public Panel {
 public:
  ServerWaitPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  void tick(float dt) override;

 private:
  bool timer_on_ = false;
  float timer_s_ = 0.0f;   // start -> elapsed
  int step_ = 0;
};

// FlCCharacterChoice (0x2082303): the 5 character slots of CharSelect.
//   OnInit: slot buttons 1..5, arrows 0x11/0x12; portraits 6,7,8,9,0x10 frame 0
//   OnShow: slot i enabled + portrait i*3+1 when it holds a character, else disabled +
//                    frame 0xC (clamped by MResource2DInfo SetFrame);
//                    then the remembered selection is selected again
//   Click: slot buttons 1..4 -> sound 1, select
class CharacterChoicePanel : public Panel {
 public:
  CharacterChoicePanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
  // (the panel part around FrontGame::select_char).
  void select(int index);
};

// FlCZoneSelectFrame (0x2082302): the map picture and the six channel buttons.
//   OnInit: buttons 2..7 (channels), 0x26/0x27 (page), 0x28..0x43 (grade filters, all
//                    disabled); map picture 1; status pictures 8,9,0x10..0x13; grade pictures
//                    0x14..0x19 (hidden); channel numbers 0x20..0x25
//   OnShow: every button disabled except the page arrows; the map picture = the Map
//                    Select slot; per channel i: enabled (the original's "empty zone"
//                    test checks an address and never fires)
//                    grade = load b (0xF on slot 5), number = page*6 + i
//   Click: channel i -> zone id [page*6+i].id, buttons state 0 / the
//                    clicked one 2, enter; 0x26/0x27 page; 0x43 ZoneListReq again
class ZoneSelectPanel : public Panel {
 public:
  ZoneSelectPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
};

// channel load bucket 0..6 of value / max.
int zone_load_frame(int value, int max);

// FlCCharacter_Main_Menu (0x2082305): the bottom buttons of CharSelect.
//   OnInit (button 7 hidden), OnShow (zone page 0)
//   Click: 1 Back (CheckOutReq), 2 Delete (box 0x2089100 text 4), 3 Create
//                    5 MENU (exit prompt), 6 Aquarium (return state 5 + CharSelectReq)
class CharMainMenuPanel : public Panel {
 public:
  CharMainMenuPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
};

// FlCCharacter_Info_Frame (0x2082306): the selected character's data.
//   OnInit, OnShow (bar ranges 50/100/500/300, everything 0 / empty),
//   Draw (name "%s\r\n", level "%d", grade "%s\n" from TXTDATA PlayClass, equipment
//   capacity "%d\n", strength / luck / focus power / focus rate as 3 digits + bar),
//   Click: rotation buttons 0x22..0x26 -> CharChoice proc,1,0,2,4.
class CharInfoPanel : public Panel {
 public:
  CharInfoPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
  void draw(UiRenderer& r, int ox, int oy) override {
    draw_state();
    Panel::draw(r, ox, oy);
  }

 private:
  void draw_state();
};

// FlCCharacter_SysChat_Frame (0x2082301): notice line of CharSelect. OnInit (edit 1),
// OnShow: its text is emptied.
class CharSysChatPanel : public Panel {
 public:
  CharSysChatPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_show() override;
};

// FlCCharCreateFrame (0x2082603): the "Character creation" name window.
//   OnInit: OK (1), Cancel (2), name edit (3), second edit (4, not in the shipped file)
//   OnShow: edits emptied, name buffer cleared, focus on the name edit
//   Click: OK -> name check (box 6 + edit emptied on failure), else
//                    CharCreateReq; Cancel hides
class CharCreateFramePanel : public Panel {
 public:
  CharCreateFramePanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;

 private:
  std::string name_;  // (0x40 bytes)
};

// Registers the panel classes above (called by register_builtin_panels).
void register_front_panels();

}  // namespace fc::ui
