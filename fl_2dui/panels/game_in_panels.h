// The HUD panels of GameInUI.mpd (phase HUD). Each class is the original FLC frame class of the
// same tag; addresses are the panel's entries (OnInit, OnShow, Tick
// the interface's draw, the interface's event handler).
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

#include "engine/render/texture.h"

#include "fl_2dui/panels/panel.h"

namespace fc::ui {

class GameInControl;
class ChatLog;

// Base: finds the owning FLGameInControl (FL2DUI).
class GameInPanel : public Panel {
 public:
  using Panel::Panel;

 protected:
  GameInControl* gi() const;
};

// FlCMainPannel (0x2082125, ctor): the top-right minimap (1) and help (2) buttons.
//   OnInit: buttons by ControlID -> (1), (2); minimap button state 1
//                    (Disable: drawn by its invisible Disable child while the minimap is open)
//   click: sound 2 for 1/2; 1 -> minimap shown (0x2082101, 2) unless the avatar FSM
//                    forbids it; 2 -> FishingOn_Help popup (common popup 4, 0x2082540) toggled
class MainPanel : public GameInPanel {
 public:
  using GameInPanel::GameInPanel;
  void on_init() override;
  bool handle(Control& src, std::uint32_t event) override;
  Button* minimap_button() const { return minimap_; }

 private:
  Button* minimap_ = nullptr;
  Button* help_ = nullptr;
};

// FlCMainPannelBottom (0x2082110, ctor): the bottom bar.
//   OnInit: children by ControlID (buttons 1..8, 0x10..0x18; radios 0x20..0x24 = quick
//                    slots F1..F5; statics 0x25, 0x100, 0x101 = chat tab bar); 6, 7, 8 disabled
//   OnShow: every button enabled, 7 and 8 disabled, chat layout
//   Tick: the quick-slot use cooldown counts down
//   draw: chat tab buttons (the current tab Push), quick-slot icons (32x32 bag icons,
//                    count when > 1), "out of sit" (4) enabled only while seated
//   click: 1 friends, 2/3 chat size, 4 stand up, 5 ping shop, 6 cash shop, 7/8 box
//                    0x43, 0x10..0x14 chat tabs 3/0/1/8/4, 0x15 inventory, 0x16 keep-net, 0x17
//                    MENU (exit prompt), 0x18 quest; radios 0x20..0x24: event 5 uses, click picks
class BottomPanel : public GameInPanel {
 public:
  using GameInPanel::GameInPanel;
  void on_init() override;
  void on_show() override;
  void tick(float dt) override;
  bool handle(Control& src, std::uint32_t event) override;
  void draw(UiRenderer& r, int ox, int oy) override;
  // chat windows and the tab bar's y for.
  void layout_chat(int size);
  Control* by_id(std::uint32_t id) const;

 private:
  const render::Texture* icon(const std::string& name);  // ItemIcon.IGD bag icon
  std::map<std::string, render::Texture> icons_;
};

// FlCGameInMyChaInfo (0x2082128, ctor): the player box at the top left.
//   OnInit: edit boxes 5..9, digit statics 1..3 (frame 0), exp bar 4 (range 100), HP bar
//                    0x20, buttons 0x10/0x11
//   OnShow: 5 = "%s %d" (TXTDATA MapName, zone + 1); exp % digits 1..3 and
//                    bar 4 from ftol(exp) (100 -> "100"); 9 = "LV.%d"; 8 = "%d/%d" grade exp /
//                    [grade]; 6 = PlayClass[grade - 1]; 7 = STRINGDATA 0x30 for a PC-bang
//                    login, else ""; HP bar
//   draw: base draw, then the HP bar range = HP max, value = HP (seen next frame)
//   click: 0x10 / 0x11 -> common popup 3 with 0x2082530 / 0x2082520
class MyChaInfoPanel : public GameInPanel {
 public:
  using GameInPanel::GameInPanel;
  void on_init() override;
  void on_show() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;
};

// FlCGameInTime (0x2082129, ctor): the clock under the bottom bar.
//   OnInit: digit statics 1..4 (hour tens, hour ones, minute tens, minute ones), AM/PM 5
//   OnShow: hour digits from FLApp (12-hour: h > 12 -> h - 12), AM/PM = h > 12
//   draw: when is set: hour digits again, BOTH minute digits 0, AM/PM; the flag
//                    is cleared. The minutes are never shown (they stay "00").
class GameTimePanel : public GameInPanel {
 public:
  using GameInPanel::GameInPanel;
  void on_show() override;
  void draw(UiRenderer& r, int ox, int oy) override;
};

// FlCGameInMiniMap (0x2082101, ctor): the minimap frame (the map image itself is
// FLMiniMap's, drawn by GameInControl).
//   OnInit: close button (1)
//   OnShow: FLMiniMap visible, MainPannel minimap button state 1
//   close: FLMiniMap hidden, invisible, button state 0
//   click: 1 -> close
class MiniMapPanel : public GameInPanel {
 public:
  using GameInPanel::GameInPanel;
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
  void close();
};

// FlCChattingList6Pannel / 9 / 13 0x2082103 / 0x2082123 / 0x2082124; OnInit
// a chat window; message a = 5 refills it (the log of a tab,
// scrolled to the last line).
class ChatListPanel : public GameInPanel {
 public:
  using GameInPanel::GameInPanel;
  void on_init() override;
  void set_lines(const ChatLog* log, int tab);

 private:
  class ChatListBox* list_ = nullptr;
};

// FlCChattingEditPannel (0x2082127, ctor): the chat input line.
//   OnInit: edit box (1), IME to English, empty, read-only
//   Tick: avatar "typing" flag = the edit box has the keyboard focus
//   click: Enter in the edit box (1) -> (GameInControl::submit_chat)
//   off = text cleared, typing flag off, read-only; on = editable
//   the edit box takes the keyboard focus
class ChatEditPanel : public GameInPanel {
 public:
  using GameInPanel::GameInPanel;
  void on_init() override;
  void tick(float dt) override;
  bool handle(Control& src, std::uint32_t event) override;
  void set_editable(bool on);
  void focus();
  void unfocus();
  EditBox* edit() const { return edit_; }
  bool empty_submit = false;   // the last Enter had no text (the next toggle closes)

 private:
  EditBox* edit_ = nullptr;
};

// FlCSystemChattingPannel (0x2012122, ctor): the notice lines under the top bar.
//   OnInit: the list box (FlCSysTemChatListBox 0x2070004)
//   Tick: while no server notice is up, every 10 s a random tip
//                    (GAMEINMESSAGE 0x89 + rand() % 0x3B) replaces the system log and is shown;
//                    above level 10 the log is cleared and the panel hidden
//   a = 5: refill, scrolled to the last line
class SystemChatPanel : public GameInPanel {
 public:
  using GameInPanel::GameInPanel;
  void on_init() override;
  void tick(float dt) override;
  void set_lines(const ChatLog* log);

 private:
  class SystemChatListBox* list_ = nullptr;
  bool alarm_on_ = false;
  float alarm_s_ = 0.0f;
};

// FlCGameSystemMenu (0x2089902 in common.mpd, ctor): the state-7 MENU / exit prompt.
//   click: buttons 1..17 close the menu (sound 1); seated, 10..13 refuse with GAMEIN 0x6B;
//   1..8 MainPannel (inventory pages, keep-net, character, album, tournament, pole
//   options), 9 cash shop, 10 ping shop, 11 map select, 12 aquarium, 13 character select,
//   14 options (0x2088100), 15 GAME EXIT: the two-button box 0x2089100 with text 0x37 ("Do you
//   wish to end Fishing Champ?"; its OK logs out and quits, case 0x37), 16 the X.
class GameSystemMenuPanel : public Panel {
 public:
  using Panel::Panel;
  bool handle(Control& src, std::uint32_t event) override;
};

void register_game_in_panel_classes();

}  // namespace fc::ui
