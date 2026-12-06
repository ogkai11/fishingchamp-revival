#include "fl_2dui/panels/options_panel.h"

#include <algorithm>
#include <format>

#include "fl_2dui/ui_root.h"

namespace fc::ui {

namespace {
constexpr std::uint32_t kBtnClose = 6, kBtnOk = 7, kBtnCancel = 8;
constexpr std::uint32_t kMuteFirst = 0x40, kSchemeKeys = 0x42, kSchemeSecond = 0x43;
constexpr std::uint32_t kTabFirst = 0x30, kTexHigh = 0x33, kTexLow = 0x34;
constexpr int kSliderCount = 10;

// The second control choice: the original's 2 (USB fishing pole), here the mouse circles (1).
constexpr int kSecondScheme = 1;  // ASSUMPTION A-L9-02

template <class T>
T* child_as(Control& c, std::uint32_t id) {
  for (auto& k : c.children()) {
    if (k->control_id() == id) {
      if (auto* t = dynamic_cast<T*>(k.get())) return t;
    }
  }
  return nullptr;
}

void set_check(CheckButton* c, bool on) {
  if (c) c->CheckButton::set_checked(on);  // SetCheck: no radio-group side effects
}
}  // namespace

int option_slider_to_volume(int pos) {
  static constexpr int kLadder[10] = {-10000, -4000, -3500, -3000, -2500, -2000, -1500, -1000, -500, 0};
  if (pos < 1) return kLadder[0];
  if (pos >= 10) return pos;  // the original leaves values >= 10 as they are
  return kLadder[pos];
}

int option_volume_to_slider(int cb) {
  static constexpr int kBelow[9] = {-4499, -3999, -3499, -2999, -2499, -1999, -1499, -999, -499};
  for (int i = 0; i < 9; ++i) {
    if (cb < kBelow[i]) return i;
  }
  return 9;
}

void OptionsPanel::on_init() {
  for (int i = 0; i < 2; ++i) {
    mute_[static_cast<std::size_t>(i)] = child_as<CheckButton>(*this, kMuteFirst + static_cast<std::uint32_t>(i));
    scheme_[static_cast<std::size_t>(i)] = child_as<CheckButton>(*this, kSchemeKeys + static_cast<std::uint32_t>(i));
    bars_[static_cast<std::size_t>(i)] = child_as<ScrollBar>(*this, 3 + static_cast<std::uint32_t>(i));
    gauges_[static_cast<std::size_t>(i)] = child_as<ProgressBar>(*this, 0x11 + static_cast<std::uint32_t>(i));
    texture_[static_cast<std::size_t>(i)] = child_as<RadioButton>(*this, kTexHigh + static_cast<std::uint32_t>(i));
    reset_slider(i);
  }
  for (int i = 0; i < 3; ++i) tabs_[static_cast<std::size_t>(i)] = child_as<RadioButton>(*this, kTabFirst + static_cast<std::uint32_t>(i));
  back_ = child_as<Control>(*this, 0x100);
  for (auto* r : tabs_) set_check(r, false);
  for (auto* r : texture_) set_check(r, false);
  tab_ = 0;

  // A-L9-02: the second control choice shows the file's own "Mouse" picture (its Disable-state
  // child) in every state; the selection dot is drawn over it (draw()).
  if (CheckButton* c = scheme_[1]) {
    if (Control* mouse = c->state_child(Button::kDisable)) {
      for (int s : {Button::kNormal, Button::kPush, Button::kOver, Button::kPushOver}) {
        if (Control* st = c->state_child(s)) {
          st->image() = mouse->image();
          st->set_pos(mouse->pos().x, mouse->pos().y);
        }
      }
    }
  }
  if (CheckButton* k = scheme_[0]) dot_ = k->state_child(Button::kPush);
}

// 10 positions, the thumb at 0.
void OptionsPanel::reset_slider(int i) {
  if (ScrollBar* b = bars_[static_cast<std::size_t>(i)]) {
    b->set_count(kSliderCount);
    b->set_pos(0);
  }
}

void OptionsPanel::on_show() {
  if (back_) back_->set_frame(tab_);
  const bool sound = tab_ == 0, video = tab_ == 1, controls = tab_ == 2;
  for (int i = 0; i < 2; ++i) {
    const auto k = static_cast<std::size_t>(i);
    if (gauges_[k]) gauges_[k]->set_visible(sound);
    if (bars_[k]) bars_[k]->set_visible(sound);
    if (mute_[k]) mute_[k]->set_visible(sound);
    if (scheme_[k]) scheme_[k]->set_visible(controls);
    if (texture_[k]) texture_[k]->set_visible(video);
  }
  for (int i = 0; i < 3; ++i) set_check(tabs_[static_cast<std::size_t>(i)], i == tab_);
  UiRoot* r = ui();
  if (video) tex_high_ = (r && r->options.map_option ? r->options.map_option() : 0) != 0;
  if (video || tex_set_) restore_radios();
  if (controls) set_scheme_checks(r && r->options.reel_scheme ? r->options.reel_scheme() : 0);
  // The original ends with tab 2 SetEnable(0): the Controls tab is not usable in the
  // shipped client. A-L9-02 keeps it enabled.
}

void OptionsPanel::restore_radios() {
  for (int i = 0; i < 3; ++i) set_check(tabs_[static_cast<std::size_t>(i)], i == tab_);
  set_check(texture_[0], tex_high_);
  set_check(texture_[1], !tex_high_);
  tex_set_ = true;
}

// On every open (A-L9-03): the pending control choice and the texture choice start from the
// current values (the original keeps the radios of the last visit and the pending choice of
// FLFishingPoll, so an OK without a Video visit after a fresh start saved MapOption 0).
void OptionsPanel::sync_from_app() {
  UiRoot* r = ui();
  pending_scheme_ = r && r->options.reel_scheme ? r->options.reel_scheme() : 0;
  tex_high_ = (r && r->options.map_option ? r->options.map_option() : 0) != 0;
  restore_radios();
}

void OptionsPanel::set_scheme_checks(int scheme) {
  set_check(scheme_[0], scheme == 0);
  set_check(scheme_[1], scheme == kSecondScheme);
}

// (Sound tab only)
void OptionsPanel::tick(float) {
  if (!visible() || tab_ != 0) return;
  for (int i = 0; i < 2; ++i) {
    const auto k = static_cast<std::size_t>(i);
    const int pos = bars_[k] ? bars_[k]->pos() : 0;
    if (pos == 0) {
      if (gauges_[k]) gauges_[k]->set_value(0);
      set_check(mute_[k], false);
    } else {
      set_check(mute_[k], true);
      if (gauges_[k]) gauges_[k]->set_value(static_cast<std::uint32_t>(pos * 0xB));
    }
  }
}

// (after Broadcast(0x2088100, 2))
void OptionsPanel::load_volumes() {
  UiRoot* r = ui();
  for (int i = 0; i < 2; ++i) {
    int cb = 0;
    if (r) {
      if (i == 0 && r->options.stream_volume) cb = r->options.stream_volume();
      if (i == 1 && r->options.effect_volume) cb = r->options.effect_volume();
    }
    if (ScrollBar* b = bars_[static_cast<std::size_t>(i)]) b->set_pos(option_volume_to_slider(cb));
  }
}

void OptionsPanel::save() {
  UiRoot* r = ui();
  if (!r) return;
  const int stream = option_slider_to_volume(bars_[0] ? bars_[0]->pos() : 0);
  const int effect = option_slider_to_volume(bars_[1] ? bars_[1]->pos() : 0);
  if (r->options.set_volumes) r->options.set_volumes(stream, effect);
  const int high = texture_[0] && texture_[0]->checked() ? 1 : 0;           // radio 0x33
  if (r->options.set_map_option) r->options.set_map_option(high);
  r->logf(std::format("Options: OK (stream {} cB, effect {} cB, MapOption {}, bUsePoll {})", stream, effect,
                      high, pending_scheme_));
}

void OptionsPanel::close() {
  if (UiRoot* r = ui()) r->broadcast(kOptionsFrame, 1, 0, 0);
}

bool OptionsPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  UiRoot* r = ui();
  const std::uint32_t id = src.control_id();
  const bool button = dynamic_cast<Button*>(&src) != nullptr && dynamic_cast<CheckButton*>(&src) == nullptr;
  if (button && (id == kBtnCancel || id == kBtnClose)) {
    close();
    pending_scheme_ = r && r->options.reel_scheme ? r->options.reel_scheme() : 0;
    if (r) r->logf("Options: closed");
    return true;
  }
  if (button && id == kBtnOk) {
    save();
    close();
    if (r && r->options.set_reel_scheme) r->options.set_reel_scheme(pending_scheme_);
    return true;
  }
  if (auto* rb = dynamic_cast<RadioButton*>(&src)) {
    if (rb == texture_[0]) tex_high_ = true;
    else if (rb == texture_[1]) tex_high_ = false;
    else if (id >= kTabFirst && id < kTabFirst + 3) tab_ = static_cast<int>(id - kTabFirst);
    if (id >= kTabFirst && id < kTabFirst + 3) on_show();
    // A-U1-04 unchecked the sibling radios (the tabs and the texture choice share a parent
    // here); the original sets both groups itself, so they are put back.
    restore_radios();
    return true;
  }
  if (auto* cb = dynamic_cast<CheckButton*>(&src)) {
    if (id == kMuteFirst || id == kMuteFirst + 1) {
      if (!cb->checked()) reset_slider(static_cast<int>(id - kMuteFirst));  // OFF: the slider to 0
      return true;
    }
    if (id == kSchemeKeys) {
      set_scheme_checks(0);
      pending_scheme_ = 0;
      return true;
    }
    if (id == kSchemeSecond) {
      set_scheme_checks(kSecondScheme);
      pending_scheme_ = kSecondScheme;  // the original: (A-L9-02)
      return true;
    }
  }
  return false;
}

void OptionsPanel::draw(UiRenderer& r, int ox, int oy) {
  Panel::draw(r, ox, oy);
  // A-L9-02: the selected "Mouse" choice gets the cyan dot of "kee-push" (its 12 x 12 pixels at
  // (33, 87)) over the Mouse picture's own dot (11 x 11 at (11, 88)).
  CheckButton* c = scheme_[1];
  if (!visible() || !c || !c->visible() || !c->checked() || !dot_) return;
  UiImage* img = dot_->image().current();
  Control* mouse = c->state_child(Button::kDisable);
  if (!img || !mouse || !page().ensure_texture(*img)) return;
  const Point p = mouse->screen_pos();
  const Rect src{33, 87, 45, 99};
  r.draw(img->texture, p.x + 10, p.y + 87, 0xFFFFFFFF, &src);
}

// ---------------------------------------------------------------- open / registration

OptionsPanel* options_panel(UiRoot& root) {
  Page* p = root.created() ? root.common().page() : nullptr;
  return p ? dynamic_cast<OptionsPanel*>(p->find_panel(kOptionsFrame)) : nullptr;
}

void open_options(UiRoot& root) {
  root.broadcast(kOptionsFrame, 2, 0, 0);
  if (OptionsPanel* o = options_panel(root)) {
    o->sync_from_app();
    o->load_volumes();
  }
}

void register_options_panels() {
  static bool done = false;
  if (done) return;
  done = true;
  register_panel(kOptionsFrame, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<OptionsPanel>(p, n);
  });
}

}  // namespace fc::ui
