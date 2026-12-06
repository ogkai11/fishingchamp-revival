#include "fl_2dui/panels/common_panels.h"

#include "fl_2dui/panels/fish_viewer_panels.h"

#include <format>

#include "fl_2dui/front_game.h"
#include "fl_2dui/panels/front_panels.h"
#include "fl_2dui/ui_root.h"

namespace fc::ui {

// ---------------------------------------------------------------- message boxes

void MsgBoxPanel::on_init() {
  text_id_ = 0;  // the original loads GAMEINMESSAGE.TXT here; FL_DATA
                 // loads it at startup, fl_data load_gamein_message, A2
  // children by ControlID: the button with id 2 is OK, the edit box with id 1 the text
  for (auto& c : children()) {
    if (auto* b = dynamic_cast<Button*>(c.get()); b && b->control_id() == 2) ok_ = b;
    if (auto* e = dynamic_cast<EditBox*>(c.get()); e && e->control_id() == 1) edit_ = e;
  }
  text_id_ = 0;
}

void MsgBoxPanel::on_show() {
  if (ok_) ok_->set_enabled(true);
  if (edit_) edit_->set_text(L"");
}

// (timers) + (text). The text is GAMEINMESSAGE token `id` (it keeps the
// '\r' the "\n" split leaves; the edit box does not draw it). Ids the original formats with
// live data (0x26, 0x4d, 0xd1..0xd4, 0xde/0xdf, 1000..0x3ea) show their plain token for now
// (FOLLOW-UP G2/G5: port formats when that data exists).
void MsgBoxPanel::set_text_id(int id) {
  text_id_ = id;
  timer_on_ = false;
  switch (id) {
    case 0x43: timer_len_s_ = 1.0f; timer_on_ = true; break;
    case 0x68:
    case 0x69: timer_len_s_ = 2.0f; timer_on_ = true; break;
    case 0x6c: case 0x6d: case 0x6e: case 0x6f: case 0x71: case 0x72: case 0x73: case 0x75:
      timer_len_s_ = 4.0f;
      timer_on_ = true;
      break;
    default: break;
  }
  timer_s_ = 0;
  timer_repeat_ = 0;
  if (edit_) {
    if (UiRoot* r = ui()) {
      std::string formatted;
      if (id == fishview::kTextAlbumKnown) edit_->set_text_cp949(fishview::album_known_text(*r));  // FIX3
      else if (r->box_text_hook && r->box_text_hook(id, formatted)) edit_->set_text_cp949(formatted);  // L1c
      else edit_->set_text_cp949(r->gamein_raw(id));
    }
  }
}

void MsgBoxPanel::close() {
  set_visible(false);
  modal_ = false;
  shown = 0;
}

// the auto-close timer.
void MsgBoxPanel::tick(float dt) {
  if (!visible() || text_id_ == 0 || !timer_on_) return;
  timer_s_ += dt;
  if (timer_len_s_ <= timer_s_) {
    if (--timer_repeat_ >= 0) {
      timer_s_ = 0;
      return;
    }
    timer_on_ = false;
    timer_s_ = timer_len_s_ = 0;
    timer_repeat_ = 0;
    close();
  }
}

bool MsgBoxPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  if (tag() == 0x2089100) {
    // FlCErrMsgBoxTwo_Common (handler). OK on the character-delete texts (G2):
    //   4 "If you delete this character ... Delete character?" -> the same box with text 5;
    //   5 "Are you sure ...?" -> without a selection: hidden + box 2, else hidden and
    //     CharDeleteReq for the selected character.
    // The other texts' follow-ups belong to later phases: OK and Cancel close the box
    // (ASSUMPTION A-U1-08).
    if (src.control_id() == 2) {
      UiRoot* r = ui();
      FrontGame* g = r ? r->game() : nullptr;
      if (text_id_ == 4 && r) {
        r->broadcast(0x2089100, 2, 5, 0);
        return true;
      }
      if (text_id_ == 5 && r) {
        if (!g || g->selected_char() == 0xFF) {
          r->broadcast(0x2089100, 1, 0, 0);
          r->broadcast(0x2089000, 2, 2, 0);
          return true;
        }
        close();
        g->delete_selected_char();
        return true;
      }
      if (text_id_ == 0x37) {  // "Do you wish to end Fishing Champ?" (HUD: system menu GAME EXIT)
        if (r && r->logout) r->logout();
        if (r && r->request_state) r->request_state(8);
        close();
        return true;
      }
    }
    if (src.control_id() == 2) {  // L1c: the aquarium's OK follow-ups (cases 99..0x3E9)
      UiRoot* r = ui();
      if (r && r->box_ok_hook && r->box_ok_hook(text_id_)) {
        close();
        return true;
      }
    }
    if (src.control_id() == 2 || src.control_id() == 3) {
      close();
      return true;
    }
    return false;
  }
  if (src.control_id() != 2) return false;
  switch (text_id_) {
    case 1:
    case 0x3a:  // disconnected -> the game ends
      if (UiRoot* r = ui(); r && r->request_state) r->request_state(8);
      return true;
    case 2: case 3: case 6: case 7: case 8: case 9: case 10: case 0xb: case 0xc: case 0xe: case 0x10:
    case 0x12: case 0x13: case 0x1f: case 0x2e: case 0x30: case 0x31: case 0x38: case 0x3b: case 0x44:
    case 0x47: case 0x4a:
    case 0x4c: case 0x4d: case 0x4e: case 0x4f:  // L1c: closes 0x4C..0x4F too (the
                                                   // `< 0x50` branch falls through to the close)
    case 0x51: case 0x5f: case 0x60: case 0x61: case 0x62: case 0x6c: case 0x6d: case 0x6e: case 0x6f:
    case 0x71: case 0x72: case 0x73: case 0x75: case 0x77: case 0xc4: case 0xd7: case 0xd8: case 0xd9:
    case 0xe3: case 0xe4: case 0xe5: case 0xfb: case 0xfe: case 0x101:
      close();
      return true;
    case 0x43:
    case 0x68:
    case 0x69:
      close();
      timer_on_ = false;
      return true;
    case 0xdf:  // + cash-shop follow-up 0x2082706 (phase L5)
      close();
      return true;
    default:
      return true;  // the box stays (the original only forwards to the base handler)
  }
}

// ---------------------------------------------------------------- character create

void CharCreateNoticePanel::on_init() {
  for (auto& c : children()) {
    if (auto* e = dynamic_cast<EditBox*>(c.get()); e && e->control_id() == 1) edit_ = e;
  }
}

// text = LETxtData token 0x47.
void CharCreateNoticePanel::on_show() {
  if (edit_) {
    if (UiRoot* r = ui()) edit_->set_text_cp949(r->string_text(0x47));
  }
}

namespace {
void child_frame(Control& panel, std::uint32_t id, int frame) {
  if (Control* c = panel.find_by_id(id)) c->set_frame(frame);
}
void child_visible(Control& panel, std::uint32_t id, bool on) {
  if (Control* c = panel.find_by_id(id)) c->set_visible(on);
}
}  // namespace

// statics -> frame 0; 0x41..0x45 and 0x100 hidden.
void CharCreateChoicePanel::on_init() {
  for (std::uint32_t id : {6u, 7u, 8u, 9u, 0x10u, 0x18u, 0x20u, 0x21u, 0x22u, 0x23u, 0x24u, 0x25u, 0x26u, 0x27u,
                           0x28u, 0x38u, 0x39u, 0x40u, 0x41u, 0x42u, 0x43u, 0x44u, 0x45u, 0x100u}) {
    child_frame(*this, id, 0);
  }
  for (std::uint32_t id : {0x41u, 0x42u, 0x43u, 0x44u, 0x45u, 0x100u}) child_visible(*this, id, false);
}

void CharCreateChoicePanel::on_show() {
  for (std::uint32_t id : {0x32u, 0x33u, 0x34u, 0x37u}) {
    if (auto* bar = find_by_id_as<ProgressBar>(id)) bar->set_value(0);
  }
  for (std::uint32_t id : {0x38u, 0x20u, 0x21u, 0x22u, 0x39u, 0x23u, 0x24u, 0x25u, 0x40u, 0x26u, 0x27u, 0x28u, 0x100u}) {
    child_frame(*this, id, 0);
  }
  child_frame(*this, 6, 0);     // slot 1: Eori portrait
  child_frame(*this, 7, 2);     // slot 2: Somi portrait
  child_frame(*this, 8, 8);     // slots 3..5: "Ready"
  child_frame(*this, 9, 8);
  child_frame(*this, 0x10, 8);
  child_frame(*this, 0x18, 4);  // intro picture: "Choose a character."
  selected_ = 0xff;
  // (tutorial flag) shows the arrows 0x41/0x42: not set on this path.
}

namespace {
void child_bar(Control& panel, std::uint32_t id, std::uint32_t max, std::uint32_t value) {
  if (auto* b = panel.find_by_id_as<ProgressBar>(id)) {
    b->set_range_max(max);  // +200 interface
    b->set_value(value);    // +200 interface
  }
}
}  // namespace

// is this panel's draw (interface): with no character selected the
// default picture (0x100) is visible and the Create button (0x19) hidden; with one selected
// the stat digits and bars come from the per-avatar tables of the ctor.
void CharCreateChoicePanel::draw_state() {
  if (selected_ == 0xff) {
    child_visible(*this, 0x100, true);
    child_visible(*this, 0x19, false);
    return;
  }
  child_visible(*this, 0x100, false);
  child_visible(*this, 0x19, true);
  const std::size_t s = static_cast<std::size_t>(selected_ < 0 || selected_ > 5 ? 0 : selected_);
  // strength: "0", v/10, v%10 (digits 0x20..0x22), bar 0x32 out of 50
  int v = kStrength[s];
  child_frame(*this, 0x20, 0);
  child_frame(*this, 0x21, v / 10);
  child_frame(*this, 0x22, v % 10);
  child_bar(*this, 0x32, 0x32, static_cast<std::uint32_t>(v));
  // luck: 100 -> "1","0","0" (digits 0x23..0x25), bar 0x33 out of 100
  v = kLuck[s];
  child_frame(*this, 0x23, v == 100 ? 1 : 0);
  child_frame(*this, 0x24, v == 100 ? 0 : v / 10);
  child_frame(*this, 0x25, v == 100 ? 0 : v % 10);
  child_bar(*this, 0x33, 100, static_cast<std::uint32_t>(v));
  // focus power: v/100, (v%100)/10, v%10 (digits 0x26..0x28), bar 0x34 out of 300
  v = kFocusPower[s];
  child_frame(*this, 0x26, v / 100);
  child_frame(*this, 0x27, (v % 100) / 10);
  child_frame(*this, 0x28, v % 10);
  child_bar(*this, 0x34, 300, static_cast<std::uint32_t>(v));
  // focus rate: 100 -> "100" (digits 0x38, 0x39, 0x40), bar 0x37 out of 100
  v = kFocusRate[s];
  child_frame(*this, 0x38, v == 100 ? 1 : 0);
  child_frame(*this, 0x39, v == 100 ? 0 : v / 10);
  child_frame(*this, 0x40, v == 100 ? 0 : v % 10);
  child_bar(*this, 0x37, 100, static_cast<std::uint32_t>(v));
  // the hints: 0x41/0x42 off; an empty slot shows the Create box (0x43) + arrow (0x44), a
  // taken one the third hint (0x45)
  child_visible(*this, 0x41, false);
  child_visible(*this, 0x42, false);
  const bool taken = ui() && ui()->game() && ui()->game()->char_slot(selected_).exists;
  child_visible(*this, 0x43, !taken);
  child_visible(*this, 0x44, !taken);
  child_visible(*this, 0x45, taken);
}

// cases 1 and 2: the preview avatar, the intro picture (0x18), the
// two portraits (6: Cory frames 0/1, 7: Cindy frames 2/3), name window
// hidden.
void CharCreateChoicePanel::pick(int avatar) {
  FrontGame* g = ui() ? ui()->game() : nullptr;
  if (g) g->preview_select(avatar);
  child_frame(*this, 0x18, avatar);
  child_frame(*this, 6, avatar == 0 ? 1 : 0);
  child_frame(*this, 7, avatar == 0 ? 2 : 3);
  // LUI (A-LUI-08): slots 3 / 4 show Kinyo (frames 4/5) and Sena (6/7) while picked, "Ready" (8)
  // otherwise, so the unpicked screen stays the shipped one.
  child_frame(*this, 8, avatar == 2 ? 5 : 8);
  child_frame(*this, 9, avatar == 3 ? 7 : 8);
  selected_ = g ? g->preview_selected() : avatar;
  if (UiRoot* r = ui()) r->broadcast(0x2082603, 1, 0, 0);
}

bool CharCreateChoicePanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  UiRoot* r = ui();
  FrontGame* g = r ? r->game() : nullptr;
  const std::uint32_t id = src.control_id();
  if (g) {
    switch (id) {
      case 1: case 2: case 3: case 4: case 8: case 0x19: g->ui_sound(1); break;
      case 0x35: case 0x36: g->ui_sound(2); break;
      default: break;
    }
  }
  switch (id) {
    case 1:
      pick(0);
      return true;
    case 2:
      pick(1);
      return true;
    case 3:  // LUI: Kinyo (the cash-unlocked avatar 3, A-G2-01 / A-LUI-08)
      pick(2);
      return true;
    case 4:  // LUI: Sena (avatar 4, the offline extension of A-L5-06)
      pick(3);
      return true;
    case 0x13: case 0x14: case 0x15: case 0x16: case 0x17: {
      static constexpr int kMode[5] = {3, 1, 0, 2, 4};  // << < || > >>
      if (g) g->preview_rotation(kMode[id - 0x13]);
      return true;
    }
    case 0x19:  // Create Character
      if (!r) return true;
      if (selected_ == 0xff) {
        r->broadcast(0x2089000, 2, 0x47, 0);  // "Please choose a character."
        return true;
      }
      if (g && g->char_slot(selected_).exists) {
        r->broadcast(0x2089000, 2, 0x51, 0);  // "Character already exists."
        return true;
      }
      if ((selected_ == 2 || selected_ == 3) && !(g && g->avatar_unlocked(selected_ + 1))) {
        // CashRefreshGameClientReq + "Please wait." (the cash unlock; its reply opens
        // FlCCharKinyoFrame 0x2082604). Sena (3) takes the same path offline (A-L5-06).
        if (g) g->unlock_start(selected_ + 1);
        else r->broadcast(0x2089000, 2, 0xE3, 0);
        return true;
      }
      r->broadcast(0x2082603, 2, 0, 0);  // the name window
      return true;
    case 0x35:  // MENU: the map system menu (exit prompt)
      if (r) {
        if (r->box_mode() == 0) {
          r->set_exit_pos(0x2089901, {0x2d, 0x1d5});
          r->broadcast(0x2089901, 2, 0, 0);
        } else {
          r->broadcast(0x2089901, 1, 0, 0);
        }
      }
      return true;
    case 0x36:  // EXIT: back to character select
      if (r && r->character_ui()) r->character_ui()->back_to_select();
      return true;
    default:
      return false;
  }
}

void register_builtin_panels() {
  static bool done = false;
  if (done) return;
  done = true;
  auto box = [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> { return std::make_unique<MsgBoxPanel>(p, n); };
  register_panel(0x2089000, box);
  register_panel(0x2089100, box);
  register_panel(0x2082601, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CharCreateNoticePanel>(p, n);
  });
  register_panel(0x2082602, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CharCreateChoicePanel>(p, n);
  });
  register_front_panels();  // G2: Map Select + character select panels
}

}  // namespace fc::ui
