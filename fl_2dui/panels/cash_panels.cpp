#include "fl_2dui/panels/cash_panels.h"

#include <algorithm>
#include <format>
#include <optional>

#include "fl_2dui/front_game.h"
#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/panels/cook_panels.h"
#include "fl_2dui/panels/game_in_items.h"
#include "fl_2dui/panels/item_ui.h"
#include "fl_2dui/panels/lui_bridge.h"
#include "fl_2dui/panels/lui_common.h"
#include "fl_2dui/text_renderer.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/cash_shop.h"
#include "engine/core/text.h"
#include "fl_data/game_data.h"

namespace fc::ui::lui {

namespace {

constexpr int kStrCash = 0x16, kStrPing = 0x17, kStrDay = 0x4D, kStrTime = 0x4E, kStrStock = 0x4F;
constexpr int kStrConfirming = 0x46;  // the lucky box text
constexpr int kTextNoCash = 0x0B, kTextBadName = 6;
constexpr int kIconDx = 9, kIconDy = 7;  // the item frame's icon offset (+9, +7)

CashFramePanel* g_frame = nullptr;

std::string strip_eol(std::string s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
  return s;
}

// FLCashShop (picks the avatar's file): the grid slot (tab, row, column).
const data::CashShopRecord* cash_slot(int tab, int row, int column) {
  items::ItemUi* u = items::ItemUi::get();
  LuiBridge* b = bridge();
  if (!u || !u->data() || !b) return nullptr;
  const int zone = b->cash_zone();
  if (zone < 0 || zone > 3 || tab < 0 || tab > 4 || row < 0 || row >= 30 || column < 0 || column > 4) return nullptr;
  const data::CashShop& shop = u->data()->cash_shops[static_cast<std::size_t>(zone)];
  const std::size_t i = static_cast<std::size_t>((row + tab * 30) * 5 + column);
  if (i >= shop.slots.size() || !shop.slots[i]) return nullptr;
  return &*shop.slots[i];
}
std::int32_t cash_key(int tab, int row) {
  const auto* s = cash_slot(tab, row, 0);
  return s ? static_cast<std::int32_t>(s->v20) : 0;
}
int cash_rows(int tab) {  // rows until the first empty one
  int n = 0;
  while (n < 30 && cash_key(tab, n) != 0) ++n;
  return n;
}
std::string sd(UiRoot* r, int id) { return r ? std::string(r->string_text(id)) : std::string(); }

}  // namespace

// ---------------------------------------------------------------- FlCCashShopMenu

// the radios 4, 8 and 9 disabled.
void CashMenuPanel::on_init() {
  for (std::uint32_t id : {4u, 8u, 9u}) {
    if (Control* c = child(*this, id)) c->set_enabled(false);
  }
}

// the radio of the selected character checked, CashRefreshReq.
void CashMenuPanel::on_show() {
  LuiBridge* b = bridge();
  if (!b) return;
  if (auto* rb = child_as<RadioButton>(*this, 6 + static_cast<std::uint32_t>(std::clamp(b->cash_zone(), 0, 3)))) {
    rb->set_checked(true);
  }
  b->cash_refresh();
  tick(0);
}

// cash and ping with ',' groups (the CashRefreshReply handler sets the
// value the next frame shows).
void CashMenuPanel::tick(float) {
  if (!visible()) return;
  LuiBridge* b = bridge();
  if (!b) return;
  set_text(*this, 1, group(b->cash()));
  set_text(*this, 2, group(b->gold()));
}

bool CashMenuPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  if (src.control_id() == 3) {
    if (items::GameInItemsUi* g = items::GameInItemsUi::active()) g->request_close_shop();
    return true;
  }
  return true;  // avatar radios and the preview turn buttons: the 3D shop body (A-LUI-07)
}

// ---------------------------------------------------------------- FlCCashShop_Frame

CashFramePanel* CashFramePanel::active() { return g_frame && g_frame->visible() ? g_frame : nullptr; }

void CashFramePanel::on_init() {
  g_frame = this;
  for (auto& c : children()) {
    if (auto* e = dynamic_cast<EditBox*>(c.get())) e->set_text(L"");
  }
}

// the avatar's file, tab 0, page 0, texts.
void CashFramePanel::on_show() {
  g_frame = this;
  select_tab(0);
}

void CashFramePanel::select_tab(int tab) {
  tab_ = tab;
  page_ = 0;
  count_ = cash_rows(tab);
  set_texts();
}

// " %s\r\n %s\r\n %s %s\r\n" = name, an empty line, price with ',' groups column 0
// STRINGDATA 0x16 " Cash". The function prints the character an item is for (STRINGDATA
// of key byte 1 - 1) into a local buffer but passes another, empty string object to
// the format: the original shows no character name (oracle run lui2, A-LUI-07).
void CashFramePanel::set_texts() {
  items::ItemUi* u = items::ItemUi::get();
  UiRoot* root = ui();
  static constexpr std::uint32_t kIds[kCashPageItems] = {5, 6, 7, 8, 9, 0x10, 0x11, 0x12};
  for (int pos = 0; pos < kCashPageItems; ++pos) {
    auto* e = child_as<EditBox>(*this, kIds[pos]);
    if (!e) continue;
    const int row = pos + page_ * kCashPageItems;
    const std::int32_t key = row < count_ ? cash_key(tab_, row) : 0;
    const data::ItemRecord* rec = u && key ? u->item_record(key) : nullptr;
    const data::CashShopRecord* s = cash_slot(tab_, row, 0);
    if (!rec || !s) {
      e->set_text(L"");
      continue;
    }
    e->set_text_cp949(std::format(" {}\r\n {}\r\n {} {}\r\n", strip_eol(rec->name), std::string(), group(s->v18),
                                  sd(root, kStrCash)));
  }
}

// (refused with box 0xE3 while a cash request is out).
bool CashFramePanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  LuiBridge* b = bridge();
  UiRoot* root = ui();
  if (b && b->cash_waiting()) {
    if (root) root->broadcast(0x2089000, 2, 0xE3, 0);
    return true;
  }
  const std::uint32_t id = src.control_id();
  const int idn = static_cast<int>((id >> 4) * 10 + (id & 0xF));
  // The shipped radios never stay checked by a click (the release only sets the hover
  // states); the current tab is drawn pushed by the frame itself.
  if (dynamic_cast<RadioButton*>(&src)) {
    for (auto& c : children()) {
      if (auto* rb = dynamic_cast<RadioButton*>(c.get()); rb && rb->checked()) rb->set_checked(false);
    }
  }
  if (id >= 1 && id <= 4) {
    select_tab(static_cast<int>(id) - 1);
    return true;
  }
  if (id == 0x21) {
    if (page_ > 0 && page_ <= (count_ - 1) / kCashPageItems) --page_;
    set_texts();
    return true;
  }
  if (id == 0x22) {
    if (page_ < (count_ - 1) / kCashPageItems) ++page_;
    set_texts();
    return true;
  }
  const bool info = id >= 0x23 && id <= 0x30;
  const bool buy = id >= 0x31 && id <= 0x38;
  if (info || buy) {
    const int row = idn - (info ? 0x17 : 0x1F) + page_ * kCashPageItems;
    if (row >= count_) return true;
    chosen_ = row;
    if (root) {
      root->broadcast(info ? kTagCashBuy : kTagCashInfo, 1, 0, 0);
      root->broadcast(info ? kTagCashInfo : kTagCashBuy, 2, 0, 0);
    }
    return true;
  }
  return false;
}

// the 64 x 64 shop icon (ITEM) of every offer on the page.
void CashFramePanel::draw(UiRenderer& r, int ox, int oy) {
  // first line: the current tab's radio (tab * 4) in state Push (2).
  // (The other tabs show their own states: Normal, or Over under the cursor.)
  for (std::uint32_t id = 1; id <= 4; ++id) {
    auto* rb = child_as<RadioButton>(*this, id);
    if (!rb || !rb->enabled()) continue;
    if (static_cast<int>(id) == tab_ + 1) rb->set_state(Button::kPush);
    else if (rb->state() == Button::kPush || rb->state() == Button::kPushOver) rb->set_state(Button::kNormal);
  }
  Panel::draw(r, ox, oy);
  items::ItemUi* u = items::ItemUi::get();
  if (!visible() || !u) return;
  static constexpr std::uint32_t kFrames[kCashPageItems] = {0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x20};
  for (int pos = 0; pos < kCashPageItems; ++pos) {
    const int row = pos + page_ * kCashPageItems;
    if (row >= count_) break;
    Control* f = child(*this, kFrames[pos]);
    const std::int32_t key = cash_key(tab_, row);
    if (!f || key == 0) continue;
    const Point p = f->screen_pos();
    if (const render::Texture* t = u->shop_icon(key); t && t->valid()) r.draw(*t, p.x + kIconDx, p.y + kIconDy);
  }
}

// ---------------------------------------------------------------- FlCCashShopItemInfo

void CashInfoPanel::on_show() {
  CashFramePanel* f = CashFramePanel::active();
  items::ItemUi* u = items::ItemUi::get();
  const std::int32_t key = f ? cash_key(f->tab(), f->chosen()) : 0;
  const data::ItemRecord* rec = u && key ? u->item_record(key) : nullptr;
  set_text(*this, 3, rec ? strip_eol(rec->name) : std::string());
  set_text(*this, 4, rec ? strip_eol(rec->desc) : std::string());
}

bool CashInfoPanel::handle(Control& src, std::uint32_t event) {
  if (event == kEventClick && src.control_id() == 2) {
    set_visible(false);
    return true;
  }
  return false;
}

void CashInfoPanel::draw(UiRenderer& r, int ox, int oy) {
  Panel::draw(r, ox, oy);
  CashFramePanel* f = CashFramePanel::active();
  items::ItemUi* u = items::ItemUi::get();
  Control* box = child(*this, 1);
  if (!visible() || !f || !u || !box) return;
  const Point p = box->screen_pos();
  if (const render::Texture* t = u->shop_icon(cash_key(f->tab(), f->chosen())); t && t->valid()) r.draw(*t, p.x, p.y);
}

// ---------------------------------------------------------------- FlCCashShopItemBuy

// the frame's tab and row, the key, column 0 and the last column with an offer
// (days, hours or a quantity); the column button only for more than one.
// the controls by id; the charge button (0x10) disabled: the shipped
// dialog has no "Buying Cash" (oracle run lui2).
void CashBuyPanel::on_init() {
  if (Control* c = child(*this, 0x10)) c->set_enabled(false);
}

void CashBuyPanel::on_show() {
  CashFramePanel* f = CashFramePanel::active();
  column_ = 0;
  max_column_ = 0;
  if (f) {
    tab_ = f->tab();
    row_ = f->chosen();
    key_ = cash_key(tab_, row_);
    for (int c = 0; c < 5; ++c) {
      const auto* s = cash_slot(tab_, row_, c);
      if (!s || (s->v10 == 0 && s->v14 == 0 && s->b24 == 0)) break;
      max_column_ = c;
    }
  }
  if (Control* b = child(*this, 0x11)) b->set_visible(max_column_ != 0);
  set_texts();
}

// "%s + %d%s\r\n" (name, STRINGDATA 0x17), the period "%d%s" (days 0x4D,
// hours 0x4E or units 0x4F), "%d %s" price + " Cash", the cash, the price, the rest.
void CashBuyPanel::set_texts() {
  items::ItemUi* u = items::ItemUi::get();
  LuiBridge* b = bridge();
  UiRoot* root = ui();
  const data::CashShopRecord* s = cash_slot(tab_, row_, column_);
  const data::ItemRecord* rec = u && key_ ? u->item_record(key_) : nullptr;
  if (!s || !rec || !b) return;
  const data::CashShopRecord* s0 = cash_slot(tab_, row_, 0);
  set_text(*this, 2, std::format("{} + {}{}\r\n", strip_eol(rec->name), s0 ? s0->v1c : 0, sd(root, kStrPing)));
  std::string period;
  if (s->v10 != 0) period = std::format("{}{}", s->v10, sd(root, kStrDay));
  else if (s->v14 != 0) period = std::format("{}{}", s->v14, sd(root, kStrTime));
  else if (s->b24 != 0) period = std::format("{}{}", s->b24, sd(root, kStrStock));
  set_text(*this, 3, period);
  set_text(*this, 4, std::format("{} {}", s->v18, sd(root, kStrCash)));
  set_text(*this, 5, std::format("{}", b->cash()));
  set_text(*this, 6, std::format("{}", s->v18));
  set_text(*this, 7, std::format("{}", b->cash() - static_cast<std::int64_t>(s->v18)));
}

// (refused with box 0xE3 while a cash request is out).
bool CashBuyPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  LuiBridge* b = bridge();
  UiRoot* root = ui();
  if (!b || !root) return true;
  if (b->cash_waiting()) {
    root->broadcast(0x2089000, 2, 0xE3, 0);
    return true;
  }
  switch (src.control_id()) {
    case 8: {  // buy: not enough cash -> box 0x0B, else the confirm box 0xDE (its OK)
      const data::CashShopRecord* s = cash_slot(tab_, row_, column_);
      const std::int64_t price = s ? s->v18 : 0;
      if (b->cash() - price < 0) {
        root->broadcast(0x2089000, 2, kTextNoCash, 0);
      } else {
        set_pending_cash_buy(key_, column_);
        root->broadcast(0x2089100, 2, kTextBuyCash, 0);
      }
      return true;
    }
    case 9:  // close
      set_visible(false);
      return true;
    case 0x10:  // charge (the billing page; offline: free cash, A-L5-09)
      b->cash_charge();
      b->cash_refresh();
      return true;
    case 0x11:  // the next offer column (7 / 30 days ...)
      column_ = column_ < max_column_ ? column_ + 1 : 0;
      set_texts();
      return true;
    default: return false;
  }
}

// the shop icon at the frame static (1), one pixel right and down (the offsets of
// the original positions are unknown; measured against the oracle run lui2's buy dialog).
void CashBuyPanel::draw(UiRenderer& r, int ox, int oy) {
  if (visible()) set_texts();  // the cash after a charge / purchase
  Panel::draw(r, ox, oy);
  items::ItemUi* u = items::ItemUi::get();
  Control* box = child(*this, 1);
  if (!visible() || !u || !box || key_ == 0) return;
  const Point p = box->screen_pos();
  if (const render::Texture* t = u->shop_icon(key_); t && t->valid()) r.draw(*t, p.x + 1, p.y + 1);
}

// ---------------------------------------------------------------- FLCLuckyBoxFrame

void LuckyBoxPanel::on_init() {
  gift_ = child(*this, 2);
  bar_ = child_as<ProgressBar>(*this, 1);
  if (bar_) bar_->set_range_max(100);
}

// text STRINGDATA 0x46, the gift back at its first position, counters 0, the
// step and frame intervals 0.1 s.
void LuckyBoxPanel::on_show() {
  if (gift_ && !pos_saved_) {
    gift_pos_ = gift_->pos();
    pos_saved_ = true;
  }
  if (UiRoot* r = ui()) set_text(*this, 3, r->string_text(kStrConfirming));
  if (gift_) {
    gift_->set_pos(gift_pos_.x, gift_pos_.y);
    gift_->set_frame(0);
  }
  gift_x_ = static_cast<float>(gift_pos_.x);
  step_t_ = frame_t_ = 0;
  steps_ = frame_ = 0;
  finished_ = false;
  if (bar_) bar_->set_value(0);
}

// the gift's frame cycles 0..2 every 0.1 s; every 0.1 s the bar grows by one and
// the gift moves 2.9 px; past 99 the frame hides and LuckyBoxUsedFinishReq goes out.
void LuckyBoxPanel::tick(float dt) {
  if (!visible() || finished_) return;
  step_t_ += dt;
  frame_t_ += dt;
  if (frame_t_ > 0.1f) {
    if (gift_) gift_->set_frame(frame_);
    frame_ = frame_ + 1 > 2 ? 0 : frame_ + 1;
    frame_t_ = 0;
  }
  if (step_t_ > 0.1f) {
    if (steps_ > 99) {
      finished_ = true;
      if (LuiBridge* b = bridge()) b->lucky_box_finish();  // hides 0x2082158
      return;
    }
    gift_x_ += 2.9f;
    if (gift_) gift_->set_pos(static_cast<int>(gift_x_), gift_pos_.y);
    step_t_ = 0;
    ++steps_;
    if (bar_) bar_->set_value(static_cast<std::uint32_t>(steps_));
  }
}

// ---------------------------------------------------------------- FlCChangeNameFrame

// the check mark (1) hidden, the new-name box (3) cleared and focused, the
// current name (2) = the character's.
void ChangeNamePanel::on_show() {
  LuiBridge* b = bridge();
  if (Control* m = child(*this, 1)) m->set_visible(false);
  set_text(*this, 3, "");
  set_text(*this, 2, b ? b->my_name_cp949() : std::string());
  if (auto* e = child_as<EditBox>(*this, 3)) page().set_focus(e);
  last_len_ = 0;
  shown_status_ = -1;
  if (b) b->name_check_reset();
}

// a changed name hides the mark again; the CharNameCheckReply shows it
// with frame 0 (free) or 1 (taken / invalid).
void ChangeNamePanel::tick(float) {
  if (!visible()) return;
  LuiBridge* b = bridge();
  auto* e = child_as<EditBox>(*this, 3);
  Control* mark = child(*this, 1);
  if (!b || !e || !mark) return;
  const std::size_t len = e->text_bytes_cp949();
  if (len != last_len_) {
    last_len_ = len;
    mark->set_visible(false);
    b->name_check_reset();
    shown_status_ = -1;
  }
  const int st = b->name_check_status();
  if (st != shown_status_ && st >= 0) {
    shown_status_ = st;
    mark->set_visible(true);
    mark->set_frame(st == 1 ? 0 : 1);
  }
}

// 4 check (1..12 bytes and the word filter, else the "bad" mark), 5 reset (OnShow
// again), 6 apply (only while the mark is not "bad": CharChangeNameReq {4, slot, name}), 7 close.
bool ChangeNamePanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  LuiBridge* b = bridge();
  auto* e = child_as<EditBox>(*this, 3);
  Control* mark = child(*this, 1);
  if (!b || !e) return true;
  const std::string name = text::utf8_to_cp949(e->text_utf8());  // the window keeps it
  switch (src.control_id()) {
    case 4:
      if (name.empty()) return true;
      if (name.size() < 0xD) {
        b->name_check(name);
      } else if (mark) {
        mark->set_visible(true);
        mark->set_frame(1);
      }
      return true;
    case 5:
      on_show();
      return true;
    case 6:
      if (!mark || mark->frame() == 0) b->change_name(name);
      return true;
    case 7:
      if (UiRoot* r = ui()) r->broadcast(kTagChangeName, 1, 0, 0);
      return true;
    default: return false;
  }
}

// ---------------------------------------------------------------- FLCBuffCookingFrame

// The four stat-food bars (strength, luck, focus power, focus rate; ids 5..8 with their
// pictures 1..4 and texts 16..19): each runs 100 steps of value2 x 0.01 s.
void BuffCookingPanel::tick(float dt) {
  LuiBridge* b = bridge();
  if (!b) return;
  b->stat_bars_tick(dt);
  if (!visible()) return;
  for (int i = 0; i < 4; ++i) {
    const StatBarView v = b->stat_bar(i);
    const bool on = v.steps > 0;
    for (std::uint32_t id : {static_cast<std::uint32_t>(1 + i), static_cast<std::uint32_t>(5 + i),
                             static_cast<std::uint32_t>(16 + i)}) {
      if (Control* c = child(*this, id)) c->set_visible(on);
    }
    if (auto* bar = child_as<ProgressBar>(*this, static_cast<std::uint32_t>(5 + i))) {
      bar->set_range_max(100);
      bar->set_value(static_cast<std::uint32_t>(std::clamp(v.steps, 0, 100)));
    }
  }
}

// ---------------------------------------------------------------- FLCSpecialItemFrame

// one icon per running effect (ExpPower 110014, PingPower 110015, Shoestring
// 110016), side by side from the frame's origin.
void SpecialItemPanel::draw(UiRenderer& r, int ox, int oy) {
  Panel::draw(r, ox, oy);
  LuiBridge* b = bridge();
  items::ItemUi* u = items::ItemUi::get();
  if (!visible() || !b || !u) return;
  static constexpr std::int32_t kKeys[3] = {0x110014, 0x110015, 0x110016};
  const Point p = screen_pos();
  int x = p.x;
  for (int i = 0; i < 3; ++i) {
    if (!b->special_active(i)) continue;
    if (const render::Texture* t = u->bag_icon(kKeys[i]); t && t->valid()) r.draw(*t, x, p.y);
    x += 34;
  }
}

// ---------------------------------------------------------------- FlCCharKinyoFrame

// name (1) cleared and focused, cash (2), the price 7,700 (3), cash - price (4).
void KinyoPanel::on_show() {
  UiRoot* r = ui();
  FrontGame* g = r ? r->game() : nullptr;
  const std::int64_t cash = g ? g->unlock_cash() : 0;
  set_text(*this, 1, "");
  set_text(*this, 2, std::format("{}", cash));
  set_text(*this, 3, std::format("{}", kKinyoPrice));
  set_text(*this, 4, std::format("{}", cash - kKinyoPrice));
  if (auto* e = child_as<EditBox>(*this, 1)) page().set_focus(e);
}

// 6 OK (a name that passes the filter -> CashItemBuyGameClientReq {0x140001, 3,
// name}; else box 6 and the name cleared), 7 close, 8 charge (the billing page; offline: free
// cash, then the frame comes back with the new balance).
bool KinyoPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  UiRoot* r = ui();
  FrontGame* g = r ? r->game() : nullptr;
  if (!r || !g) return true;
  switch (src.control_id()) {
    case 6: {
      auto* e = child_as<EditBox>(*this, 1);
      const std::string name = e ? text::utf8_to_cp949(e->text_utf8()) : std::string();
      if (name.empty()) return true;
      if (g->name_filtered(name)) {
        r->broadcast(0x2089000, 2, kTextBadName, 0);
        set_text(*this, 1, "");
        return true;
      }
      g->unlock_buy(name);
      return true;
    }
    case 7:
      r->broadcast(kTagKinyo, 1, 0, 0);
      return true;
    case 8:
      r->broadcast(kTagKinyo, 1, 0, 0);
      g->unlock_charge();
      return true;
    default: return false;
  }
}

// ---------------------------------------------------------------- registration

void register_cash_panels() {
  register_panel(kTagCashMenu, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CashMenuPanel>(p, n);
  });
  register_panel(kTagCashFrame, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CashFramePanel>(p, n);
  });
  register_panel(kTagCashInfo, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CashInfoPanel>(p, n);
  });
  register_panel(kTagCashBuy, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CashBuyPanel>(p, n);
  });
  register_panel(kTagLuckyBox, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<LuckyBoxPanel>(p, n);
  });
  register_panel(kTagChangeName, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<ChangeNamePanel>(p, n);
  });
  register_panel(kTagBuffCooking, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<BuffCookingPanel>(p, n);
  });
  register_panel(kTagSpecialItems, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<SpecialItemPanel>(p, n);
  });
  register_panel(kTagKinyo, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<KinyoPanel>(p, n);
  });
}

}  // namespace fc::ui::lui
