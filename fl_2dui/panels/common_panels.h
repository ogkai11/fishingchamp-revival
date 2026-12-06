// Panels of common.mpd and the character-create screen that U1 ports.
#pragma once

#include <cstdint>
#include <string>

#include "fl_2dui/panels/panel.h"

namespace fc::ui {

// FlCErrMsgBoxOne_Common (0x2089000, one OK button) and FlCErrMsgBoxTwo_Common (0x2089100,
// OK + Cancel): the message box with a GAMEINMESSAGE text.
//   OnInit: loads GAMEINMESSAGE.TXT (FL_DATA's table here) (strtok "\n"), caches the OK button (ControlID 2)
//                    and the text box (ControlID 1)
//   OnShow: OK enabled, text cleared
//   text: the text id; ids 0x43, 0x68/0x69 and 0x6c..0x75 close by
//                    themselves after 1 / 2 / 4 s (tick)
//   click: OK (ControlID 2) on text 1 or 0x3a quits the game (SetState(8)); on the
//                    listed ids it closes the box
class MsgBoxPanel : public Panel {
 public:
  MsgBoxPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  void on_show() override;
  void tick(float dt) override;
  bool handle(Control& src, std::uint32_t event) override;

  void set_text_id(int id);
  int text_id() const { return text_id_; }
  bool modal() const { return modal_; }
  void set_modal(bool on) { modal_ = on; }
  EditBox* text_box() const { return edit_; }
  Button* ok_button() const { return ok_; }

 private:
  void close();
  int text_id_ = 0;
  Button* ok_ = nullptr;
  EditBox* edit_ = nullptr;
  bool modal_ = false;          // sub-object (ASSUMPTION A-U1-02)
  bool timer_on_ = false;
  float timer_s_ = 0, timer_len_s_ = 0;  // start, length
  int timer_repeat_ = 0;
};

// FlCCharCreate_SysChat_Frame (0x2082601): the notice line above the character-create screen.
//   OnInit: caches the edit box (ControlID 1)
//   OnShow: its text = STRINGDATA id 0x47 ("Select Character")
class CharCreateNoticePanel : public Panel {
 public:
  CharCreateNoticePanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  void on_show() override;

 private:
  EditBox* edit_ = nullptr;
};

// FlCCharacterCreateChoice (0x2082602): the character slots, the intro picture, the stat
// bars and the preview buttons.
//   OnInit: children cached by ControlID; image frames set to 0; the tutorial arrows
//                    and light boxes (0x41..0x45) and the default picture (0x100) hidden
//   OnShow: stat bars 0, digits frame 0, slot pictures (6,7,8,9,16) frames
//                    0,2,8,8,8 (two playable characters, three "Ready"), intro frame 4,
//                    no character selected (0xff)
//   click: slot buttons 1/2 pick Cory/Cindy for the preview CharChoice proc
//                    0x13..0x17 rotate the preview, Create (0x19) opens the name
//                    window (or box 0x47 / 0x51), MENU (0x35) the exit prompt, EXIT (0x36) goes
//                    back to character select. Slots 3..5 have no case: the shipped client
//                    creates only avatars 1 and 2 (A-G2-01).
//   draw: with a selection, the stat digits and bars from the per-avatar tables the
//                    ctor fills (strength, luck, focus power,
//                    focus rate) and the Create hint (0x43/0x44 or 0x45).
class CharCreateChoicePanel : public Panel {
 public:
  CharCreateChoicePanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
  void draw(UiRenderer& r, int ox, int oy) override {
    draw_state();
    Panel::draw(r, ox, oy);
  }
  int selected() const { return selected_; }

  // the per-avatar starting stats shown on the create screen (index = avatar 0..5).
  static constexpr int kStrength[6] = {1, 1, 2, 2, 9, 7};
  static constexpr int kLuck[6] = {0, 0, 1, 1, 8, 14};
  static constexpr int kFocusPower[6] = {100, 100, 100, 100, 90, 70};
  static constexpr int kFocusRate[6] = {20, 20, 25, 25, 64, 70};

 private:
  void draw_state();
  void pick(int avatar);
  int selected_ = 0xff;
};

}  // namespace fc::ui
