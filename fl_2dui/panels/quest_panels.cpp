#include "fl_2dui/panels/quest_panels.h"

#include <algorithm>
#include <cctype>
#include <format>

#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/panels/lui_bridge.h"
#include "fl_2dui/panels/lui_common.h"
#include "fl_2dui/text_renderer.h"
#include "fl_2dui/ui_root.h"

namespace fc::ui::lui {

namespace {

// Quest.mpd ControlIDs (FLCQuestFrame + id buttons, + id texts; FLCQuestList + id).
constexpr std::uint32_t kListLv0 = 1, kListIcon0 = 4, kListClose = 7;
constexpr std::uint32_t kStaticTimeOut = 1, kStaticSuccess = 2;
constexpr std::uint32_t kBtnClose = 0x10, kBtnAccept = 0x11, kBtnReject = 0x12, kBtnGiveUp = 0x13, kBtnComplete = 0x14;
constexpr std::uint32_t kTxtLevel = 0x20, kTxtName = 0x21, kTxtProgress = 0x22, kTxtGradeIcon = 0x23, kTxtReward0 = 0x24;
constexpr int kStrTimeOut = 0x55;  // STRINGDATA line

std::string upper(std::string s) {
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return s;
}

// EM_GRADE_001..015.TGA (archive 5), drawn 32 x 16 at +8 below grade 8
// and 32 x 32 from grade 8 (width 0x20, height 0x10 / 0x20), i.e. at the
// images' own sizes (32 x 16 with the round emblem in the middle, 32 x 32).
void draw_grade(UiRenderer& r, UiRoot* root, int grade, Point at) {
  if (!root || grade < 1 || grade > 15) return;
  const render::Texture* t = archive_texture(*root, kArchMisc, std::format("EM_GRADE_{:03}.TGA", grade));
  if (grade < 8) draw_scaled(r, t, at.x, at.y + 8, 32, 16);
  else draw_scaled(r, t, at.x, at.y, 32, 32);
}

void set_button(Control& panel, std::uint32_t id, bool on) {
  if (Control* c = child(panel, id)) c->set_visible(on);
}

}  // namespace

// ---------------------------------------------------------------- FLCQuestList

void QuestListPanel::on_init() {
  for (auto& c : children()) {
    if (auto* l = dynamic_cast<ListBox*>(c.get())) list_ = l;
  }
  if (list_) list_->text_color = kQuestTextColor;
}

void QuestListPanel::on_show() {
  filled_ = -1;
  fill();
}

void QuestListPanel::tick(float) {
  LuiBridge* b = bridge();
  if (b && b->quest_available_count() != filled_) fill();
}

// The list cells ("%s" of the quest name, colour 0xFFFF0055).
void QuestListPanel::fill() {
  LuiBridge* b = bridge();
  if (!list_ || !b) return;
  list_->clear();
  filled_ = b->quest_available_count();
  for (int row = 0; row < filled_; ++row) {
    const auto q = b->quest_available(row);
    list_->add_row({cp949_to_wide(q ? q->name_cp949 : std::string())});
  }
}

// (id 7 closes everything) and the list box's row click.
bool QuestListPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  LuiBridge* b = bridge();
  if (!b) return true;
  if (&src == list_) {
    b->quest_pick(list_->selected());
    return true;
  }
  if (src.control_id() == kListClose) {
    b->quest_close_all();
    return true;
  }
  return false;
}

// per visible row "LV.%d" (ReqLevel) and the grade emblem at the row's icon box.
void QuestListPanel::draw(UiRenderer& r, int ox, int oy) {
  LuiBridge* b = bridge();
  const int top = list_ ? list_->top() : 0;
  for (int i = 0; i < 3; ++i) {
    std::string lv;
    if (b && top + i < b->quest_available_count()) {
      if (const auto q = b->quest_available(top + i)) lv = std::format("LV.{}", q->req_level);
    }
    set_text(*this, kListLv0 + static_cast<std::uint32_t>(i), lv);
  }
  Panel::draw(r, ox, oy);
  if (!visible() || !b) return;
  for (int i = 0; i < 3; ++i) {
    if (top + i >= b->quest_available_count()) break;
    const auto q = b->quest_available(top + i);
    Control* box = child(*this, kListIcon0 + static_cast<std::uint32_t>(i));
    if (q && box) draw_grade(r, ui(), q->req_grade, box->screen_pos());
  }
}

// ---------------------------------------------------------------- FLCQuestFrame

// statics 1/2 hidden, the speech box (FLCQuestBox) found by class.
void QuestFramePanel::on_init() {
  for (auto& c : children()) {
    if (c->tag() == kTagQuestBox) speech_ = dynamic_cast<ListBox*>(c.get());
  }
  if (speech_) speech_->text_color = kQuestTextColor;
  if (Control* c = child(*this, kStaticTimeOut)) c->set_visible(false);
  if (Control* c = child(*this, kStaticSuccess)) c->set_visible(false);
}

void QuestFramePanel::on_show() { sync(true); }
void QuestFramePanel::tick(float) { sync(false); }

// (OnShow) and (time out), re-run whenever the handlers changed the
// panel fields (the replies call the panel directly in the original).
void QuestFramePanel::sync(bool force) {
  LuiBridge* b = bridge();
  if (!b) return;
  const QuestPanelView p = b->quest_panel();
  if (!force && p.mode == shown_mode_ && p.quest == shown_quest_ && p.progress_cp949 == shown_progress_ &&
      p.speech_quest == shown_speech_q_ && p.speech_type == shown_speech_t_ && p.hud == shown_hud_) {
    return;
  }
  shown_hud_ = p.hud;
  shown_mode_ = p.mode;
  shown_quest_ = p.quest;
  shown_progress_ = p.progress_cp949;
  shown_speech_q_ = p.speech_quest;
  shown_speech_t_ = p.speech_type;
  set_text(*this, kTxtProgress, p.mode == 2 || p.mode == 3 ? p.progress_cp949 : std::string());
  set_text(*this, kTxtGradeIcon, "");
  if (const auto q = b->quest_row(p.index)) {
    set_text(*this, kTxtLevel, std::format("LV.{}", q->req_level));
    set_text(*this, kTxtName, q->name_cp949);
  } else {
    set_text(*this, kTxtLevel, "");
    set_text(*this, kTxtName, "");
  }
  // The mode switch: accept / reject / give up / complete.
  switch (p.mode) {
    case 1: set_button(*this, kBtnAccept, true); set_button(*this, kBtnReject, true);
            set_button(*this, kBtnGiveUp, false); set_button(*this, kBtnComplete, false); break;
    case 2: set_button(*this, kBtnAccept, false); set_button(*this, kBtnReject, false);
            set_button(*this, kBtnGiveUp, true); set_button(*this, kBtnComplete, false); break;
    case 3: set_button(*this, kBtnAccept, false); set_button(*this, kBtnReject, false);
            set_button(*this, kBtnGiveUp, false); set_button(*this, kBtnComplete, true); break;
    case 4: break;
    default: set_button(*this, kBtnAccept, false); set_button(*this, kBtnReject, false);
             set_button(*this, kBtnGiveUp, false); set_button(*this, kBtnComplete, false); break;
  }
  if (Control* c = child(*this, kStaticTimeOut)) c->set_visible(p.mode == 4);
  // A-LUI-03: the "success" picture (static 2) has no writer in the traced code; shown with
  // the Complete button (mode 3).
  if (Control* c = child(*this, kStaticSuccess)) c->set_visible(p.mode == 3);
  if (p.mode == 4) {
    set_text(*this, kTxtLevel, "");
    set_text(*this, kTxtName, "");
    set_text(*this, kTxtProgress, "");
    if (UiRoot* root = ui()) set_text(*this, kTxtGradeIcon, root->string_text(kStrTimeOut));
    set_button(*this, kBtnAccept, false);
    set_button(*this, kBtnReject, false);
    set_button(*this, kBtnGiveUp, true);
    set_button(*this, kBtnComplete, false);
  }
  if (p.hud) {  // case 0x18 after the show: (give up) on, (complete) off
    set_button(*this, kBtnGiveUp, true);
    set_button(*this, kBtnComplete, false);
  }
  // FLCQuestBox -> rows.
  if (speech_) {
    speech_->clear();
    if (p.speech_quest != 0) {
      for (const std::string& line : b->quest_speech(p.speech_quest, p.speech_type)) speech_->add_row({cp949_to_wide(line)});
    }
  }
}

bool QuestFramePanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  const std::uint32_t id = src.control_id();
  if (id < kBtnClose || id > kBtnComplete) return false;
  if (LuiBridge* b = bridge()) b->quest_button(static_cast<int>(id));
  return true;
}

// the reward icons (REWARDATA image, upper-cased, ItemIcon.IGD, 32 x 32) at the
// boxes 0x24..0x28 and the grade emblem at the box 0x23. (The reward tooltip 0x2082136 is not
// shown: A-LUI-04.)
void QuestFramePanel::draw(UiRenderer& r, int ox, int oy) {
  Panel::draw(r, ox, oy);
  LuiBridge* b = bridge();
  UiRoot* root = ui();
  if (!visible() || !b || !root) return;
  const QuestPanelView p = b->quest_panel();
  if (p.quest == 0 || p.mode == 4) return;
  const auto q = b->quest_row(p.index);
  if (!q) return;
  for (int i = 0; i < 5; ++i) {
    const int number = q->reward[static_cast<std::size_t>(i)];
    if (number == 0) continue;
    const auto rw = b->quest_reward(number);
    Control* box = child(*this, kTxtReward0 + static_cast<std::uint32_t>(i));
    if (!rw || !box) continue;
    const Point at = box->screen_pos();
    draw_scaled(r, archive_texture(*root, kArchItemIcon, upper(rw->image)), at.x, at.y, 32, 32);
  }
  if (Control* box = child(*this, kTxtGradeIcon)) draw_grade(r, root, q->req_grade, box->screen_pos());
}

// ---------------------------------------------------------------- FLCPelikan

void PelikanPanel::on_init() { bulb_ = child(*this, 1); }

// 0.5 s after the timer (re)started, the bulb's visibility flips.
void PelikanPanel::tick(float dt) {
  if (!visible() || !bulb_) return;
  t_ += dt;
  if (t_ >= 0.5f) {
    t_ = 0;
    bulb_->set_visible(!bulb_->visible());
  }
}

bool PelikanPanel::bulb_visible() const { return bulb_ && bulb_->visible(); }

// ---------------------------------------------------------------- registration

void register_quest_panels() {
  register_panel(kTagQuestList, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<QuestListPanel>(p, n);
  });
  register_panel(kTagQuestFrame, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<QuestFramePanel>(p, n);
  });
  register_panel(kTagPelikan, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<PelikanPanel>(p, n);
  });
}

}  // namespace fc::ui::lui
