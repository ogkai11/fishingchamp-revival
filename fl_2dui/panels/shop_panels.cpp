#include "fl_2dui/panels/shop_panels.h"

#include <algorithm>
#include <charconv>
#include <format>

#include "engine/core/text.h"
#include "fl_2dui/panels/game_in_items.h"
#include "fl_2dui/panels/inventory_panels.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"

namespace fc::ui::items {

namespace {

ItemUi* iu() { return ItemUi::get(); }
ItemState* state() { return iu() ? iu()->state() : nullptr; }

// GAMEIN texts (table) and boxes the shop raises.
constexpr int kTextSellThis = 0x11;      // "Sell this item?"
constexpr int kTextSellLimit = 0x12;     // "You cannot sell more than 20 items at a time."
constexpr int kTextCannotSell = 0x13;    // "This item can not be sold."
constexpr int kTextSellAllFish = 0x5E;   // "Sell all the fish in the keep-net."

// (id >> 4) * 10 + (id & 0xF): how the panels turn a ControlID into a row-major position.
int id_number(std::uint32_t id) { return static_cast<int>((id / 16) * 10 + id % 16); }

void draw_tex(UiRenderer& r, const render::Texture* t, int x, int y) {
  if (t && t->valid()) r.draw(*t, x, y);
}

std::string strip_eol(std::string s) {
  while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
  return s;
}

std::string string_data(UiRoot* root, int id) { return root ? std::string(root->string_text(id)) : std::string(); }

void hide_self(Panel& p) {
  if (UiRoot* r = p.ui()) r->broadcast(p.tag(), 1, 0, 0);
}

// The shop icon position inside a 150 x 80 item frame (draws 0x40 x 0x40 at the frame
// origin + 9; A-G5U-05).
constexpr int kIconDx = 9, kIconDy = 8;

}  // namespace

int BuyShopPanel::position_of(std::uint32_t id, std::uint32_t first) {
  return id_number(id) - id_number(first);
}

// ---------------------------------------------------------------- shop menu

void ShopMenuPanel::on_show() { tick(0); }

// The cash (1, under "My Cash") and ping (2, under "My Ping") amounts with ',' groups.
void ShopMenuPanel::tick(float) {
  ItemState* st = state();
  if (!visible() || !st) return;
  if (auto* e = find_by_id_as<EditBox>(1)) e->set_text_cp949(group_digits(st->cash()));
  if (auto* e = find_by_id_as<EditBox>(2)) e->set_text_cp949(group_digits(st->gold()));
}

// 3 buy tab (while in the shop), 4 sell tab, 5 exit
// (the main game leaves the shop). Ignored while the hand holds an item.
bool ShopMenuPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  if (iu() && !iu()->hand().empty()) return true;
  UiRoot* root = ui();
  if (!root) return false;
  root->broadcast(kTagBuyItemInfo, 1, 0, 0);
  switch (src.control_id()) {
    case 3:
      root->broadcast(kTagSellShop, 1, 0, 0);
      root->broadcast(0x2089902, 1, 0, 0);
      root->broadcast(kTagBuyShop, 2, 0, 0);
      root->broadcast(kTagBuyList, 2, 0, 0);
      return true;
    case 4:
      root->broadcast(kTagBuyShop, 1, 0, 0);
      root->broadcast(kTagBuyList, 1, 0, 0);
      root->broadcast(0x2089902, 1, 0, 0);
      root->broadcast(kTagSellShop, 2, 0, 0);
      return true;
    case 5:
      if (GameInItemsUi* g = GameInItemsUi::active()) g->request_close_shop();
      return true;
    default: return false;
  }
}

// ---------------------------------------------------------------- buy shop

// children by ControlID; category 1, page 0, the clothes sub-categories shown.
void BuyShopPanel::on_init() {
  for (auto& c : children()) {
    const std::uint32_t id = c->control_id();
    if (dynamic_cast<ItemSlotFrame*>(c.get())) {
      const int p = position_of(id, 5);
      if (p >= 0 && p < kShopPageItems) frames_[static_cast<std::size_t>(p)] = c.get();
    } else if (auto* e = dynamic_cast<EditBox*>(c.get())) {
      const int p = position_of(id, 0x13);
      if (p >= 0 && p < kShopPageItems) texts_[static_cast<std::size_t>(p)] = e;
    } else if (dynamic_cast<RadioButton*>(c.get()) && id >= 0x29 && id <= 0x41) {
      const int cat = id_number(id) - 28;  // 0x29 -> 1 .. 0x41 -> 13
      if (cat >= 1 && cat <= 13) sub_radios_[static_cast<std::size_t>(cat - 1)] = c.get();
    }
  }
  select_tab(1);
}

void BuyShopPanel::select_category(int category) {
  category_ = category;
  page_ = 0;
  count_ = iu() ? iu()->shop_count(category) : 0;
  if (iu()) iu()->shop_category = category;
  set_texts();
}

// cases 1 / 2 / 0x99: the 7 clothes or 6 tackle sub-categories, the first one
// selected; consumables (category 14) have none.
void BuyShopPanel::select_tab(int tab) {
  for (int i = 0; i < 13; ++i) {
    Control* r = sub_radios_[static_cast<std::size_t>(i)];
    if (!r) continue;
    const bool on = tab == 1 ? i < 7 : tab == 2 ? i >= 7 : false;
    r->set_visible(on);
    if (auto* rb = dynamic_cast<RadioButton*>(r)) rb->set_checked(false);
  }
  int first = tab == 1 ? 1 : tab == 2 ? 8 : 14;
  if (first <= 13) {
    if (auto* rb = dynamic_cast<RadioButton*>(sub_radios_[static_cast<std::size_t>(first - 1)])) rb->set_checked(true);
  }
  for (std::uint32_t id : {1u, 2u, 0x99u}) {
    if (auto* rb = find_by_id_as<RadioButton>(id)) rb->set_checked(id == static_cast<std::uint32_t>(tab));
  }
  select_category(first);
}

bool BuyShopPanel::handle(Control& src, std::uint32_t event) {
  const std::uint32_t id = src.control_id();
  UiRoot* root = ui();
  if (dynamic_cast<ItemSlotFrame*>(&src)) {
    // item frames 5..0x12; 2 = try-on (the avatar preview: G5), 5 = info.
    const int pos = position_of(id, 5);
    const int index = page_ * kShopPageItems + pos;
    if (pos < 0 || pos >= kShopPageItems || index >= count_) return true;
    if (iu()) iu()->shop_index = index;
    if (event == kSlotInfo && root) root->broadcast(kTagBuyItemInfo, 2, 0, 0);
    return true;
  }
  if (event != kEventClick) return false;
  if (root) root->broadcast(kTagBuyItemInfo, 1, 0, 0);
  if (id == 1 || id == 2 || id == 0x99) {
    select_tab(static_cast<int>(id));
    return true;
  }
  if (id >= 0x29 && id <= 0x41) {
    select_category(id_number(id) - 28);
    return true;
  }
  switch (id) {
    case 3:  // previous page
      if (page_ > 0) --page_;
      set_texts();
      return true;
    case 4:  // next page: while (count - 1) / 8 > page
      if (page_ < (count_ - 1) / kShopPageItems) ++page_;
      set_texts();
      return true;
    default: break;
  }
  if (id >= 0x21 && id <= 0x28) {
    // buy buttons: index = page * 8 + position; bait asks for a quantity (0x2089300).
    const int index = page_ * kShopPageItems + position_of(id, 0x21);
    if (index >= count_ || !iu() || iu()->shop_key(category_, index) == 0) return true;
    iu()->shop_index = index;
    if (root) root->broadcast(category_ == kBaitCategory ? kTagDirectBait : kTagDirectBuy, 2, 0, 0);
    return true;
  }
  return false;
}

// per item " name\r\n price Ping\r\n" (categories other than 2 and 3), with the
// last non-zero stat line for 2 and 3, plus "Quantity:n" when the entry sells more than one;
// cash items show " name\r\n price Cash\r\n".
void BuyShopPanel::set_texts() {
  ItemUi* u = iu();
  UiRoot* root = ui();
  for (int pos = 0; pos < kShopPageItems; ++pos) {
    EditBox* e = texts_[static_cast<std::size_t>(pos)];
    if (!e) continue;
    const int index = page_ * kShopPageItems + pos;
    const std::int32_t key = (u && index < count_) ? u->shop_key(category_, index) : 0;
    const data::ItemRecord* rec = u ? u->item_record(key) : nullptr;
    if (!rec) {
      e->set_text(L"");
      continue;
    }
    const std::string name = strip_eol(rec->name);
    std::string stat;
    if (category_ >= 2 && category_ <= 3) {
      const std::pair<std::uint32_t, int> stats[] = {{rec->v4c, 0x26}, {rec->v50, 0x27}, {rec->v54, 0x28}};
      for (const auto& [v, sid] : stats) {
        if (v != 0) stat = std::format("{}: {}", string_data(root, sid), static_cast<std::int32_t>(v));
      }
    }
    std::string t;
    if (rec->b68 == 0) {
      const std::string price = group_digits(rec->v70);
      t = (category_ < 2 || category_ > 3) ? std::format(" {}\r\n {} {}\r\n", name, price, string_data(root, 0x17))
                                           : std::format(" {}\r\n {}\r\n {} {}\r\n", name, stat, price, string_data(root, 0x17));
    } else {
      t = (category_ < 2 || category_ > 3)
              ? std::format(" {}\r\n {} {}\r\n", name, rec->v70, string_data(root, 0x16))
              : std::format(" {}\r\n {}\r\n {} {}\r\n", name, stat, rec->v70, string_data(root, 0x16));
    }
    const int qty = u->shop_quantity(category_, index);
    if (qty > 1) t += std::format("{}:{}", string_data(root, 0x31), qty);
    e->set_text_cp949(t);
  }
}

// the 64 x 64 shop icons of the visible page.
void BuyShopPanel::draw(UiRenderer& r, int ox, int oy) {
  Panel::draw(r, ox, oy);
  ItemUi* u = iu();
  if (!visible() || !u) return;
  for (int pos = 0; pos < kShopPageItems; ++pos) {
    Control* f = frames_[static_cast<std::size_t>(pos)];
    const int index = page_ * kShopPageItems + pos;
    if (!f || index >= count_) continue;
    const std::int32_t key = u->shop_key(category_, index);
    if (key == 0) continue;
    const Point p = f->screen_pos();
    draw_tex(r, u->shop_icon(key), p.x + kIconDx, p.y + kIconDy);
  }
}

// ---------------------------------------------------------------- sell shop

void SellShopPanel::on_init() {
  for (auto& c : children()) {
    const std::uint32_t id = c->control_id();
    if (dynamic_cast<ItemSlotFrame*>(c.get())) {
      const int p = id_number(id) - 7;
      if (p >= 0 && p < kShopPageItems) frames_[static_cast<std::size_t>(p)] = c.get();
    } else if (auto* e = dynamic_cast<EditBox*>(c.get())) {
      const int p = id_number(id) - 15;
      if (p >= 0 && p < kShopPageItems) texts_[static_cast<std::size_t>(p)] = e;
    }
  }
}

// the sell lists rebuilt, the fish tab first.
void SellShopPanel::on_show() {
  mode_ = 3;
  page_ = 0;
  for (std::uint32_t id : {1u, 2u, 3u, 4u}) {
    if (auto* rb = find_by_id_as<RadioButton>(id)) rb->set_checked(id == 1);
  }
  if (iu()) iu()->clear_sell_list();
  set_texts();
}

void SellShopPanel::tick(float) {
  ItemUi* u = iu();
  if (!visible() || !u) return;
  const std::vector<SellEntry> now = u->sell_candidates(mode_);
  bool same = now.size() == list_.size();
  for (std::size_t i = 0; same && i < now.size(); ++i) {
    same = now[i].container == list_[i].container && now[i].slot == list_[i].slot &&
           now[i].item.key == list_[i].item.key && now[i].item.count == list_[i].item.count &&
           now[i].fish.fish_id == list_[i].fish.fish_id;
  }
  if (same) return;
  const int pages = std::max(1, (static_cast<int>(now.size()) + kShopPageItems - 1) / kShopPageItems);
  page_ = std::min(page_, pages - 1);
  set_texts();
}

bool SellShopPanel::handle(Control& src, std::uint32_t event) {
  const std::uint32_t id = src.control_id();
  UiRoot* root = ui();
  if (dynamic_cast<ItemSlotFrame*>(&src)) {
    const int index = page_ * kShopPageItems + (id_number(id) - 7);
    if (event == kSlotInfo && index < static_cast<int>(list_.size()) && root) root->broadcast(kTagBuyItemInfo, 2, 0, 0);
    return true;
  }
  if (event != kEventClick) return false;
  if (root) root->broadcast(kTagBuyItemInfo, 1, 0, 0);
  const int count = static_cast<int>(list_.size());
  switch (id) {
    case 1: mode_ = 3; page_ = 0; set_texts(); return true;  // fish
    case 2: mode_ = 1; page_ = 0; set_texts(); return true;  // clothes
    case 3: mode_ = 2; page_ = 0; set_texts(); return true;  // tackle
    case 4: mode_ = 4; page_ = 0; set_texts(); return true;  // consumables
    case 5:  // previous
      if (page_ > 0) --page_;
      set_texts();
      return true;
    case 6:  // next
      if (page_ < (count - 1) / kShopPageItems) ++page_;
      set_texts();
      return true;
    case 0x31:  // sell all fish -> two-button box text 0x5E
      if (root) root->broadcast(kTagMsgBoxTwo, 2, kTextSellAllFish, 0);
      return true;
    default: break;
  }
  if (id >= 0x23 && id <= 0x30) {
    const int index = page_ * kShopPageItems + (id_number(id) - 23);
    if (index >= count || !iu()) return true;
    if (static_cast<int>(iu()->sell_list().size()) >= ItemUi::kSellListMax) {
      if (root) root->broadcast(0x2089000, 2, kTextSellLimit, 0);
      return true;
    }
    const int added = iu()->add_to_sell_list(list_[static_cast<std::size_t>(index)]);
    if (root) root->broadcast(added ? kTagMsgBoxTwo : 0x2089000, 2, added ? kTextSellThis : kTextCannotSell, 0);
    return true;
  }
  return false;
}

// (A-G5U-06: the text layout is a simplified port): " name\r\n price Ping\r\n"
// with the ITEM sell price; fish show " name\r\n length cm\r\n value Ping\r\n".
void SellShopPanel::set_texts() {
  ItemUi* u = iu();
  UiRoot* root = ui();
  list_ = u ? u->sell_candidates(mode_) : std::vector<SellEntry>{};
  for (int pos = 0; pos < kShopPageItems; ++pos) {
    EditBox* e = texts_[static_cast<std::size_t>(pos)];
    if (!e) continue;
    const int index = page_ * kShopPageItems + pos;
    if (!u || index >= static_cast<int>(list_.size())) {
      e->set_text(L"");
      continue;
    }
    const SellEntry& s = list_[static_cast<std::size_t>(index)];
    if (s.kind == 3) {
      const data::FishRecord* f = u->fish_record(s.fish.fish_id);
      e->set_text_cp949(std::format(" {}\r\n {:.2f}cm\r\n {} {}\r\n", f ? f->name : std::string("?"), s.fish.length_cm,
                                    group_digits(s.fish.value), string_data(root, 0x17)));
      continue;
    }
    const data::ItemRecord* rec = u->item_record(s.item.key);
    if (!rec) {
      e->set_text(L"");
      continue;
    }
    std::string t = std::format(" {}\r\n {} {}\r\n", strip_eol(rec->name), group_digits(rec->v74), string_data(root, 0x17));
    if (s.item.count > 1) t += std::format("{}:{}", string_data(root, 0x31), s.item.count);
    e->set_text_cp949(t);
  }
}

// the shop icons (fish: the FISH image
// 0x40 x 0x20).
void SellShopPanel::draw(UiRenderer& r, int ox, int oy) {
  Panel::draw(r, ox, oy);
  ItemUi* u = iu();
  if (!visible() || !u) return;
  for (int pos = 0; pos < kShopPageItems; ++pos) {
    Control* f = frames_[static_cast<std::size_t>(pos)];
    const int index = page_ * kShopPageItems + pos;
    if (!f || index >= static_cast<int>(list_.size())) continue;
    const SellEntry& s = list_[static_cast<std::size_t>(index)];
    const Point p = f->screen_pos();
    if (s.kind == 3) draw_tex(r, u->fish_image(s.fish.fish_id), p.x + kIconDx, p.y + kIconDy + 16);
    else draw_tex(r, u->shop_icon(s.item.key), p.x + kIconDx, p.y + kIconDy);
  }
}

// ---------------------------------------------------------------- small panels

void ClearedTextPanel::on_init() {
  for (auto& c : children()) {
    if (auto* e = dynamic_cast<EditBox*>(c.get())) e->set_text(L"");
  }
  // FlCBuyList_Frame: the remove buttons (ControlIDs 102..120) belong to try-on entries; with
  // the basket empty they stay hidden (A-G5U-07).
  if (tag() == kTagBuyList) {
    for (auto& c : children()) {
      if (dynamic_cast<Button*>(c.get()) && c->control_id() >= 102 && c->control_id() <= 120) c->set_visible(false);
    }
  }
}

// The info popup: name (4), level (5), price (6), description (18) of the chosen buy item.
void BuyItemInfoPanel::on_show() {
  ItemUi* u = iu();
  if (!u) return;
  const std::int32_t key = u->shop_key(u->shop_category, u->shop_index);
  const data::ItemRecord* rec = u->item_record(key);
  auto set = [&](std::uint32_t id, const std::string& s) {
    if (auto* e = find_by_id_as<EditBox>(id)) e->set_text_cp949(s);
  };
  for (auto& c : children()) {
    if (auto* e = dynamic_cast<EditBox*>(c.get())) e->set_text(L"");
  }
  if (!rec) return;
  set(4, strip_eol(rec->name));
  set(5, std::format("{}lv", static_cast<int>(rec->kind)));
  set(6, group_digits(rec->v70));
  set(18, strip_eol(rec->desc));
}

bool BuyItemInfoPanel::handle(Control& src, std::uint32_t event) {
  if (event == kEventClick && src.control_id() == 3) {
    hide_self(*this);
    return true;
  }
  return false;
}

// the key and quantity of the chosen item go to
// the name box (1 or 3) shows the item name; the bait box keeps its
// quantity box (4).
void BuyQuantityPanel::on_show() {
  ItemUi* u = iu();
  if (!u) return;
  u->pending_key = u->shop_key(u->shop_category, u->shop_index);
  u->pending_qty = u->shop_quantity(u->shop_category, u->shop_index);
  const std::uint32_t name_id = tag() == kTagDirectBait ? 3 : 1;
  if (auto* e = find_by_id_as<EditBox>(name_id)) e->set_text_cp949(u->item_name(u->pending_key));
  if (tag() == kTagDirectBait) {
    if (auto* q = find_by_id_as<EditBox>(4)) q->set_text(L"1");
  }
}

// (OK 2 / Cancel 3) and (OK 1 / Cancel 2; quantity 1..250 from box 4).
bool BuyQuantityPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  ItemUi* u = iu();
  const bool bait = tag() == kTagDirectBait;
  const std::uint32_t ok = bait ? 1 : 2, cancel = bait ? 2 : 3;
  const std::uint32_t id = src.control_id();
  if (id != ok && id != cancel) return false;
  if (id == ok && u && u->actions() && u->pending_key != 0) {
    int qty = u->pending_qty;
    if (bait) {
      qty = 0;
      if (auto* q = find_by_id_as<EditBox>(4)) {
        const std::string s = q->text_utf8();
        std::from_chars(s.data(), s.data() + s.size(), qty);
      }
      if (qty == 0 || qty > 250) return true;  // the box stays
    }
    u->actions()->buy(u->pending_key, qty);
  }
  if (u) {
    u->pending_key = 0;
    u->pending_qty = 0;
  }
  set_visible(false);
  shown = 0;
  return true;
}

// (the two-button box handler): OK (2) on text 0x11 sends ItemSellReq for every
// sell-list entry (up to 0x14) and clears the list; OK on 0x5E sends
// SellAllFishReq when the keep-net holds fish; Cancel (3) on 0x11 clears the list.
bool ShopConfirmBox::handle(Control& src, std::uint32_t event) {
  if (event == kEventClick && (src.control_id() == 2 || src.control_id() == 3)) {
    ItemUi* u = iu();
    const bool ok = src.control_id() == 2;
    if (u && text_id() == kTextSellThis) {
      if (ok && u->actions()) {
        for (const SellEntry& e : u->sell_list()) {
          const int qty = e.kind == 3 ? 1 : e.item.count;
          u->actions()->sell(e.container, e.slot, e.item.serial, qty);
        }
      }
      u->clear_sell_list();
    } else if (u && ok && text_id() == kTextSellAllFish) {
      if (!u->sell_candidates(3).empty() && u->actions()) u->actions()->sell_all_fish();
    }
  }
  return MsgBoxPanel::handle(src, event);
}

// ---------------------------------------------------------------- cash shop (stub)

void CashShopMenuPanel::on_show() {
  ItemState* st = state();
  if (auto* e = find_by_id_as<EditBox>(1)) e->set_text_cp949(group_digits(st ? st->cash() : 0));
  if (auto* e = find_by_id_as<EditBox>(2)) e->set_text_cp949(group_digits(st ? st->gold() : 0));
  if (ItemUi* u = iu()) u->logf("Cash shop: frame only (stub, phase L5)");
}

bool CashShopMenuPanel::handle(Control& src, std::uint32_t event) {
  if (event == kEventClick && src.control_id() == 3) {
    if (GameInItemsUi* g = GameInItemsUi::active()) g->request_close_shop();
    return true;
  }
  return event == kEventClick;  // every other cash-shop control is inert (stub)
}

// ---------------------------------------------------------------- registration

void register_shop_panels() {
  for (std::uint32_t tag : {0x2089030u, 0x2089070u}) {
    register_panel(tag, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
      return std::make_unique<ItemSlotFrame>(p, n, kSlotInfo);
    });
  }
  register_panel(kTagShopMenu, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<ShopMenuPanel>(p, n);
  });
  register_panel(kTagBuyList, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<ClearedTextPanel>(p, n);
  });
  register_panel(kTagBuyShop, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<BuyShopPanel>(p, n);
  });
  register_panel(kTagSellShop, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<SellShopPanel>(p, n);
  });
  register_panel(kTagBuyItemInfo, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<BuyItemInfoPanel>(p, n);
  });
  for (std::uint32_t tag : {kTagDirectBuy, kTagDirectBait}) {
    register_panel(tag, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
      return std::make_unique<BuyQuantityPanel>(p, n);
    });
  }
  register_panel(kTagMsgBoxTwo, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<ShopConfirmBox>(p, n);
  });
  register_panel(kTagCashMenu, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CashShopMenuPanel>(p, n);
  });
  register_panel(kTagCashFrame, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<ClearedTextPanel>(p, n);
  });
}

}  // namespace fc::ui::items
