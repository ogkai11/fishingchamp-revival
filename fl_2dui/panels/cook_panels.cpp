#include "fl_2dui/panels/cook_panels.h"

#include <algorithm>

#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/panels/item_ui.h"
#include "fl_2dui/panels/lui_bridge.h"
#include "fl_2dui/panels/lui_common.h"
#include "fl_2dui/ui_root.h"

namespace fc::ui::lui {

namespace {
constexpr int kStrCooking = 0x45;     // STRINGDATA "Cooking"
constexpr int kStrCollecting = 0x48;  // STRINGDATA "Collecting..."

std::int32_t g_pending_key = 0;
int g_pending_column = 0;
}  // namespace

void set_pending_cash_buy(std::int32_t key, int column) {
  g_pending_key = key;
  g_pending_column = column;
}

// ---------------------------------------------------------------- FLCBaitCollectionFrame

// bar (1, range 100), worm (2, frame 0, its position kept), text (3).
void BaitCollectionPanel::on_init() {
  bar_ = child_as<ProgressBar>(*this, 1);
  worm_ = child(*this, 2);
  if (bar_) bar_->set_range_max(100);
  if (worm_) {
    worm_->set_frame(0);
    worm_pos_ = worm_->pos();
  }
}

// value 0, text STRINGDATA 0x48, worm back at its place.
void BaitCollectionPanel::on_show() {
  value_ = 0;
  blink_ = 0;
  if (bar_) bar_->set_value(0);
  if (UiRoot* r = ui()) set_text(*this, 3, r->string_text(kStrCollecting));
  if (worm_) {
    worm_->set_pos(worm_pos_.x, worm_pos_.y);
    worm_->set_frame(0);
  }
}

// bar = the share of the BC002 loops done (avatar counts 4 -> 0); the worm
// rides on the bar's end and blinks between its two frames every 0.5 s. (The two ftol operands
// are not known; done/total * 100 and the bar width are A-LUI-06.)
void BaitCollectionPanel::tick(float dt) {
  if (!visible()) return;
  LuiBridge* b = bridge();
  if (!b) return;
  int done = 0, total = 0;
  b->bait_progress(done, total);
  value_ = total > 0 ? std::clamp(done * 100 / total, 0, 100) : 0;
  if (bar_) bar_->set_value(static_cast<std::uint32_t>(value_));
  if (worm_ && bar_) worm_->set_pos(worm_pos_.x + value_ * bar_->width() / 100, worm_pos_.y);
  blink_ += dt;
  if (blink_ >= 0.5f) {
    blink_ = 0;
    if (worm_) worm_->set_frame(worm_->frame() == 0 ? 1 : 0);
  }
}

// ---------------------------------------------------------------- FLCCookingFrame

void CookingPanel::on_init() {
  lamp_ = child(*this, 1);
  text_ = child(*this, 2);
  bar_ = child_as<ProgressBar>(*this, 3);
  pot_ = child(*this, 4);
  if (bar_) bar_->set_range_max(100);
}

// (UI part): text STRINGDATA 0x45, the text and pot back at the positions of the
// first start, lamp hidden, pot shown with frame 0, bar 0.
void CookingPanel::on_show() {
  if (!pos_saved_) {
    if (text_) text_pos_ = text_->pos();
    if (pot_) pot_pos_ = pot_->pos();
    pos_saved_ = true;
  }
  if (UiRoot* r = ui()) set_text(*this, 2, r->string_text(kStrCooking));
  if (text_) text_->set_pos(text_pos_.x, text_pos_.y);
  if (pot_) {
    pot_->set_pos(pot_pos_.x, pot_pos_.y);
    pot_->set_visible(true);
    pot_->set_frame(0);
  }
  if (lamp_) lamp_->set_visible(false);
  value_ = 0;
  frame_ = 0;
  if (bar_) bar_->set_value(0);
}

// (UI part): per gauge step the pot frame toggles (2 above 0x40 with the lamp
// blinking), the bar shows the value, the text and the pot move 3 px right until 0x41.
void CookingPanel::tick(float dt) {
  if (!visible()) return;
  LuiBridge* b = bridge();
  if (!b) return;
  const int v = b->cook_gauge_tick(dt);
  if (v == value_) return;
  for (int step = value_; step < v; ++step) {
    frame_ = frame_ == 0 ? 1 : 0;
    if (step + 1 > 0x40) frame_ = 2;
  }
  value_ = v;
  if (pot_) pot_->set_frame(frame_);
  if (lamp_) lamp_->set_visible(value_ > 0x40 && (value_ & 1) != 0);
  if (bar_) bar_->set_value(static_cast<std::uint32_t>(value_));
  if (value_ < 0x42) {
    if (text_) text_->set_pos(text_pos_.x + 3 * value_, text_pos_.y);
    if (pot_) pot_->set_pos(pot_pos_.x + 3 * value_, pot_pos_.y);
  }
  if (value_ >= b->cook_gauge_target() && lamp_) lamp_->set_visible(true);  // the end
}

// ---------------------------------------------------------------- FLCTemporaryInven_Frame

void TempInvenPanel::on_init() { show_pos_ = {0x44, 0x95}; }

// The next show position after take / discard: ((rand % 20 + 15) * 10, (rand % 20 + 10) * 10).
void TempInvenPanel::next_position() {
  const int x = (rng_.rand() % 0x14 + 0xF) * 10;
  const int y = (rng_.rand() % 0x14 + 10) * 10;
  show_pos_ = {x, y};
}

// ignored while the hand holds an item; 2 take, 3 discard; both clear FLApp
bool TempInvenPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  items::ItemUi* u = items::ItemUi::get();
  if (u && !u->hand().empty()) return true;
  LuiBridge* b = bridge();
  if (!b) return true;
  const std::uint32_t id = src.control_id();
  if (id == 2 || id == 3) {
    const bool gone = id == 2 ? b->temp_take() : b->temp_discard();
    if (gone) {
      set_visible(false);
      next_position();
    }
    return true;
  }
  return id == 1;
}

void TempInvenPanel::draw(UiRenderer& r, int ox, int oy) {
  Panel::draw(r, ox, oy);
  if (!visible()) return;
  LuiBridge* b = bridge();
  items::ItemUi* u = items::ItemUi::get();
  Control* frame = child(*this, 1);
  if (!b || !u || !frame) return;
  const TempItemView t = b->temp_item();
  if (!t.valid) return;
  const Point p = frame->screen_pos();
  if (const render::Texture* tex = u->bag_icon(t.key); tex && tex->valid()) r.draw(*tex, p.x, p.y);
}

// ---------------------------------------------------------------- box follow-ups

// (the OK of FlCErrMsgBoxTwo_Common) for the LUI texts; the rest is G5UI's / U1's.
bool LuiConfirmBox::handle(Control& src, std::uint32_t event) {
  if (event == kEventClick && src.control_id() == 2) {
    LuiBridge* b = bridge();
    if (b && text_id() == kTextStartCooking) b->start_cooking_confirmed();
    if (b && text_id() == kTextBuyCash && g_pending_key != 0) {
      b->cash_buy(g_pending_key, g_pending_column);
      g_pending_key = 0;
    }
  }
  return items::ShopConfirmBox::handle(src, event);
}

void register_cook_panels() {
  register_panel(kTagBaitFrame, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<BaitCollectionPanel>(p, n);
  });
  register_panel(kTagCookFrame, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CookingPanel>(p, n);
  });
  register_panel(kTagTempInven, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<TempInvenPanel>(p, n);
  });
  register_panel(items::kTagMsgBoxTwo, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<LuiConfirmBox>(p, n);
  });
}

}  // namespace fc::ui::lui
