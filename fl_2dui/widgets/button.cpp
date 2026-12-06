// MButton / MCheckButton / MRadioButton behaviour (addresses in control.h).
#include <algorithm>

#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/widgets/control.h"

namespace fc::ui {

namespace mpd = assets::mpd;

namespace {
// State child names (strings Normal, Disable, Push, Over,
// PushOver), created. Index = button state.
constexpr const char* kStateNames[5] = {"Normal", "Disable", "Push", "Over", "PushOver"};
}  // namespace

Button::Button(Page& page, const mpd::Node& node) : Control(page, node) {
  repeat_ms_ = node.props.repeat_ms.value_or(0);
  if (!enabled()) state_ = kDisable;
}

Control* Button::state_child(int s) const {
  if (s < 0 || s > 4) return nullptr;
  return states_[static_cast<std::size_t>(s)];
}

void Button::bind_states() {
  states_.fill(nullptr);
  for (auto& c : children_) {
    if (c->lib() != mpd::Lib::MStatic) continue;
    for (int i = 0; i < 5; ++i) {
      if (c->name() == kStateNames[i] && !states_[static_cast<std::size_t>(i)]) states_[static_cast<std::size_t>(i)] = c.get();
    }
  }
}

// a disabled button is always in state 1.
void Button::set_state(int s) { state_ = enabled() ? s : kDisable; }

// SetEnabled -> state Disable / Normal.
void Button::set_enabled(bool on) {
  Control::set_enabled(on);
  state_ = on ? kNormal : kDisable;
}

// state 0 while the cursor is inside and nothing holds the mouse capture draws
// the Over child (the hover a single mouse-move message may not have delivered yet).
int Button::draw_state() const {
  if (!enabled()) return kDisable;
  if (state_ == kNormal && page_.capture() == nullptr) {
    const Point c = page_.cursor();
    if (screen_rect().contains(c.x, c.y)) return kOver;
  }
  return state_;
}

void Button::draw(UiRenderer& r, int ox, int oy) {
  if (!visible()) return;
  const int sx = ox + x_, sy = oy + y_;
  draw_image(r, sx, sy);
  int s = draw_state();
  // A missing state child falls back: PushOver -> Push -> Normal, Over -> Normal (ASSUMPTION
  // A-U1-03; the shipped buttons all have Normal/Disable/Push/Over, check buttons PushOver too).
  if (!states_[static_cast<std::size_t>(s)] && s == kPushOver) s = kPush;
  if (!states_[static_cast<std::size_t>(s)]) s = kNormal;
  if (Control* st = states_[static_cast<std::size_t>(s)]; st && st->visible()) st->draw(r, sx, sy);
  // Children that are not state statics (none in the shipped files' buttons draw images).
  for (auto& c : children_) {
    if (c->lib() == mpd::Lib::MStatic) continue;
    c->draw(r, sx, sy);
  }
}

// auto-repeat while pushed (scrollbar arrows: 500 ms).
void Button::update(float dt) {
  if (repeat_ms_ != 0 && state_ == kPush && pressed_) {
    repeat_acc_ms_ += dt * 1000.0f;
    if (static_cast<float>(repeat_ms_) < repeat_acc_ms_) {
      repeat_acc_ms_ -= static_cast<float>(repeat_ms_);
      fire(kEventClick);
    }
  }
  Control::update(dt);
}

void Button::on_mouse_move(Point pt, int) {
  if (!enabled()) return;
  if (inside(pt)) {
    set_state(pressed_ ? kPush : kOver);
    page_.set_capture(this);
  } else {
    set_state(kNormal);
    if (!pressed_) page_.release_capture(this);
  }
}

// if enabled: state Push, capture, reset the repeat timer, mark pressed.
void Button::on_lbutton_down(Point) {
  if (!enabled()) return;
  set_state(kPush);
  page_.set_capture(this);
  repeat_acc_ms_ = 0;
  pressed_ = true;
}

// inside -> Over, and the click fires when this button held the capture with
// the pressed bit set; outside -> Normal. Capture released, pressed bit cleared.
void Button::on_lbutton_up(Point pt) {
  bool fire_click = false;
  if (enabled()) {
    if (inside(pt)) {
      set_state(kOver);
      fire_click = page_.capture() == this && pressed_;
    } else {
      set_state(kNormal);
    }
    page_.release_capture(this);
  }
  pressed_ = false;
  if (fire_click) clicked();
}

void Button::clicked() { fire(kEventClick); }

// ---------------------------------------------------------------- MCheckButton

void CheckButton::set_checked(bool on) {
  checked_ = on;
  set_state(on ? kPush : kNormal);
}

void CheckButton::set_enabled(bool on) {
  Control::set_enabled(on);
  state_ = !on ? kDisable : (checked_ ? kPush : kNormal);
}

void CheckButton::on_mouse_move(Point pt, int) {
  if (!enabled()) return;
  if (inside(pt)) {
    set_state(checked_ ? kPushOver : kOver);
    page_.set_capture(this);
  } else {
    set_state(checked_ ? kPush : kNormal);
    if (!pressed_) page_.release_capture(this);
  }
}

// state PushOver, capture.
void CheckButton::on_lbutton_down(Point) {
  if (!enabled()) return;
  set_state(kPushOver);
  page_.set_capture(this);
  pressed_ = true;
}

// toggle the check (SetCheck(!checked)), state from inside/checked,
// release the capture, then state Over/PushOver and the click event - also when released
// outside (ported as found).
void CheckButton::on_lbutton_up(Point pt) {
  pressed_ = false;
  if (!enabled()) return;
  (void)inside(pt);
  page_.release_capture(this);
  clicked();
}

void CheckButton::clicked() {
  set_checked(!checked_);
  set_state(checked_ ? kPushOver : kOver);
  fire(kEventClick);
}

// ---------------------------------------------------------------- MRadioButton

// A checked radio unchecks the radios that share its parent (ASSUMPTION A-U1-04: the usual
// radio-group rule; the Map Select tiles behave like that in RE\screen_zone_list_full.png).
void RadioButton::set_checked(bool on) {
  if (on && parent_) {
    for (auto& c : parent_->children()) {
      if (c.get() == this) continue;
      if (auto* rb = dynamic_cast<RadioButton*>(c.get()); rb && rb->checked()) rb->CheckButton::set_checked(false);
    }
  }
  CheckButton::set_checked(on);
}

void RadioButton::clicked() {
  set_checked(true);
  set_state(kPushOver);
  fire(kEventClick);
}

}  // namespace fc::ui
