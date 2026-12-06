// The quest windows of Quest.mpd (phase LUI, quests of L2), sub-UI page slot 4
// (FLGameInSubControl), ported from FL_2DUI\GameInControl\FLQuestPannel.cpp:
//
//   FLCQuestList 0x2083500 the offered quests (ctor, OnInit, draw
//                             events; list cells, row click)
//   FLCQuestFrame  0x2083501  one quest: Lv / name / progress, speech box, reward icons and the
//                             buttons 0x10 close, 0x11 accept, 0x12 reject, 0x13 give up,
//                             0x14 complete (ctor, OnInit, OnShow
//                             events, draw, time out)
//   FLCQuestBox 0x2073501 the speech list (cells set)
//   FLCPelikan 0x2013503 the quest NPC portrait (ctor; draw blinks static 1)
//
// The decisions (which quests are offered, progress, the requests) are L2's ported client code
// (fl_network/handlers/quest_handlers.*), reached through lui::LuiBridge.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "fl_2dui/panels/panel.h"

namespace fc::ui::lui {

inline constexpr std::uint32_t kTagQuestList = 0x2083500;
inline constexpr std::uint32_t kTagQuestFrame = 0x2083501;
inline constexpr std::uint32_t kTagQuestListBox = 0x2073500;
inline constexpr std::uint32_t kTagQuestBox = 0x2073501;
inline constexpr std::uint32_t kTagPelikan = 0x2013503;
inline constexpr std::uint32_t kQuestTextColor = 0xFFFF0055;

class QuestListPanel : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
  void on_show() override;
  void tick(float dt) override;
  bool handle(Control& src, std::uint32_t event) override;
  void draw(UiRenderer& r, int ox, int oy) override;

 private:
  void fill();
  ListBox* list_ = nullptr;
  int filled_ = -1;          // available count the list was filled with
};

class QuestFramePanel : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
  void on_show() override;
  void tick(float dt) override;
  bool handle(Control& src, std::uint32_t event) override;
  void draw(UiRenderer& r, int ox, int oy) override;
  int mode() const { return shown_mode_; }

 private:
  void sync(bool force);
  ListBox* speech_ = nullptr;
  int shown_mode_ = -1, shown_quest_ = -1, shown_speech_q_ = -1, shown_speech_t_ = -1;
  std::string shown_progress_;
  bool shown_hud_ = false;
};

// FLCPelikan: its draw toggles the light bulb (static 1) every 0.5 s (one
// timer for the whole game, here it runs on frame time while visible).
class PelikanPanel : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
  void tick(float dt) override;
  bool bulb_visible() const;

 private:
  Control* bulb_ = nullptr;
  float t_ = 0;
};

// Registers the four Quest.mpd classes (before the sub UI loads Quest.mpd).
void register_quest_panels();

}  // namespace fc::ui::lui
