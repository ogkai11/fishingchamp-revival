#include "fl_2dui/panels/inventory_panels.h"

#include "fl_2dui/panels/lui_bridge.h"  // LUI

#include <algorithm>
#include <format>

#include "engine/core/text.h"
#include "fl_2dui/panels/game_in_items.h"
#include "fl_2dui/text_renderer.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"

namespace fc::ui::items {

namespace {

constexpr int kSlotPx = 32;  // icon size of the bag slots (0x20 x 0x20)

// GAMEIN ids behind the text pointers the panels pass to.
constexpr int kTextLevelTooLowEquip = 0x20;
constexpr int kTextCannotWear = 0x55;
constexpr int kTextInventoryFull = 0x0C;     // box 0x2089000 text 0x0C

ItemUi* iu() { return ItemUi::get(); }
ItemState* state() { return iu() ? iu()->state() : nullptr; }

void draw_tex(UiRenderer& r, const render::Texture* t, int x, int y) {
  if (t && t->valid()) r.draw(*t, x, y);
}

}  // namespace

// ---------------------------------------------------------------- slot frame

void ItemSlotFrame::on_lbutton_down(Point) {
  pressed_ = true;
  page().set_capture(this);
  fire(kSlotClick);
}

void ItemSlotFrame::on_lbutton_up(Point pt) {
  const bool was = pressed_;
  pressed_ = false;
  page().release_capture(this);
  if (was && screen_rect().contains(pt.x, pt.y)) fire(kSlotClick);
}

void ItemSlotFrame::on_rbutton_down(Point) { fire(right_event_); }

// ---------------------------------------------------------------- bag pages

int BagPagePanel::grid_index(std::uint32_t id) {
  return static_cast<int>((id / 16) * 10 + id % 16) - 3;  // "(id >> 4) * 10 - 3 + (id & 0xf)"
}

int BagPagePanel::equip_slot_for(std::uint32_t id) const {
  // (id >> 4) * 10 - 0x12 + (id & 0xf) = 1..7 for ControlIDs 0x19, 0x20..0x25; the
  // tackle page adds 7 (equipment slots 8..13).
  const int base = static_cast<int>((id / 16) * 10 + id % 16) - 0x12;
  return base + (layout_.equip_first - 1);
}

Control* BagPagePanel::equip_slot_control(int equip_slot) const {
  for (int i = 0; i < layout_.equip_count; ++i) {
    if (equip_slots_[static_cast<std::size_t>(i)] &&
        equip_slot_for(equip_slots_[static_cast<std::size_t>(i)]->control_id()) == equip_slot) {
      return equip_slots_[static_cast<std::size_t>(i)];
    }
  }
  return nullptr;
}

// children cached by ControlID.
void BagPagePanel::on_init() {
  for (std::uint32_t id : {3u, 4u, 5u, 6u, 7u, 8u, 9u, 16u, 17u, 18u, 19u, 20u, 21u, 22u, 23u, 24u}) {
    const int g = grid_index(id);
    for (auto& c : children()) {
      if (c->control_id() == id && dynamic_cast<ItemSlotFrame*>(c.get())) bag_slots_[static_cast<std::size_t>(g)] = c.get();
    }
  }
  for (int i = 0; i < layout_.equip_count; ++i) {
    for (auto& c : children()) {
      if (c->control_id() == layout_.equip_ids[static_cast<std::size_t>(i)] && dynamic_cast<ItemSlotFrame*>(c.get())) {
        equip_slots_[static_cast<std::size_t>(i)] = c.get();
      }
    }
  }
  for (auto& c : children()) {
    if (c->control_id() == 2) {
      if (auto* s = dynamic_cast<ScrollBar*>(c.get())) scroll_ = s;
    }
    if (c->control_id() == layout_.gold_id) {
      if (auto* e = dynamic_cast<EditBox*>(c.get())) gold_ = e;
    }
    for (int i = 0; i < 2; ++i) {
      if (c->control_id() == layout_.lock_ids[static_cast<std::size_t>(i)]) locks_[static_cast<std::size_t>(i)] = c.get();
    }
  }
}

int BagPagePanel::scroll() const { return scroll_ ? std::max(0, scroll_->value) : 0; }

// equip slot frames not disabled, scroll range = (capacity - 1) / 4 - 2 rows
// (broadcast 0x2082113 msg 5, handled), the panel flag 4 set while trading.
void BagPagePanel::on_show() {
  ItemState* st = state();
  const int cap = st ? st->capacity(layout_.container) : 0;
  if (scroll_) {
    scroll_->range = std::max(0, (cap - 1) / 4 - 3);  // rows past the 4 visible ones
    scroll_->value = std::min(scroll_->value, scroll_->range);
  }
  set_gold_text();
}

void BagPagePanel::set_gold_text() {
  if (!gold_) return;
  ItemState* st = state();
  // tail: "%d" with ',' groups, into the gold box.
  gold_->set_text_cp949(group_digits(st ? st->gold() : 0));
}

void BagPagePanel::tick(float dt) {
  (void)dt;
  if (!visible()) return;
  set_gold_text();
  update_tooltip();
}

// the slot under the cursor sets FLItemManager's info item and shows
// the balloon 0x2082136 (or the cash balloon 0x2082156 for cash items) below the slot.
void BagPagePanel::update_tooltip() {
  ItemUi* ui_items = iu();
  UiRoot* root = ui();
  if (!ui_items || !root || !state()) return;
  const Point cur = page().cursor();
  // Only changes are broadcast (the original re-shows every frame; FL2DUI logs each message).
  auto hide = [&] {
    if (ui_items->info().key == 0) return;
    ui_items->clear_info();
    root->broadcast(kTagCashBalloon, 1, 0, 0);
    root->broadcast(kTagItemBalloon, 1, 0, 0);
  };
  if (!screen_rect().contains(cur.x, cur.y)) {
    if (ui_items->info().container == layout_.container ||
        (ui_items->info().container == kEquipment && layout_.equip_count > 0)) {
      hide();
    }
    return;
  }
  auto show_for = [&](Control* slot, const ItemView& it, int container, int index) {
    if (it.empty()) {
      hide();
      return;
    }
    const auto& cur_info = ui_items->info();
    if (cur_info.key == it.key && cur_info.container == container && cur_info.slot == index) return;
    ui_items->set_info(it.key, container, index);
    const Rect r = slot->screen_rect();
    ui_items->balloon_x = r.left;
    ui_items->balloon_y = r.top + kSlotPx;  // "+ 0x20" below the slot
    root->broadcast(kTagItemBalloon, 2, 0, 0);
  };
  for (int i = 0; i < layout_.equip_count; ++i) {
    Control* c = equip_slots_[static_cast<std::size_t>(i)];
    if (c && c->visible_on_screen() && c->screen_rect().contains(cur.x, cur.y)) {
      const int e = equip_slot_for(c->control_id());
      show_for(c, state()->item(kEquipment, e), kEquipment, e);
      return;
    }
  }
  for (int g = 0; g < 16; ++g) {
    Control* c = bag_slots_[static_cast<std::size_t>(g)];
    if (c && c->visible_on_screen() && c->screen_rect().contains(cur.x, cur.y)) {
      const int index = g + scroll() * 4;
      show_for(c, state()->item(layout_.container, index), layout_.container, index);
      return;
    }
  }
  // nothing under the cursor: balloons hidden
  hide();
}

// (clothes), (tackle), (consumables): the press on a slot.
//   hand (7, 0) holds an item: equipment target -> slot match, level (vs
//     GAMEIN 0x20), character (GAMEIN 0x55), then ItemMoveReq(5, s, 7, 0);
//     bag target -> ItemMoveReq(c, s, 7, 0).
//   nothing picked: the slot's item becomes the picked item.
//   the picked item clicked again: ItemMoveReq(7, 0, c, s) moves it into the hand; the pick
//     keeps the record with container 0 (pushes 0, 0).
//   another slot: an empty one clears the pick, a filled one becomes the pick.
void BagPagePanel::slot_click(int container, int slot) {
  ItemUi* u = iu();
  ItemState* st = state();
  if (!u || !st) return;
  const ItemView hand = u->hand();
  if (!hand.empty()) {
    ItemActions* act = u->actions();
    if (container == kEquipment) {
      if (u->equip_slot_of(hand.key) != slot) return;
      if (st->level() < u->level_of(hand.key)) {
        if (act) act->system_text(kTextLevelTooLowEquip);
        return;
      }
      const int av = u->avatar_of(hand.key);
      if (av != 0 && st->selected_char() + 1 != av) {
        if (act) act->system_text(kTextCannotWear);
        return;
      }
    }
    if (act) act->move(container, slot, kHandContainer, kHandSlot);
    return;
  }
  const ItemView target = st->item(container, slot);
  const auto& picked = u->picked();
  if (!picked.present()) {
    u->set_picked(target, container, slot);
    return;
  }
  if (target.empty()) {
    u->clear_picked();
    return;
  }
  if (picked.container == container && picked.slot == slot && picked.item.key == target.key) {
    u->set_picked(target, 0, 0);
    if (ItemActions* act = u->actions()) act->move(kHandContainer, kHandSlot, container, slot);
    return;
  }
  u->set_picked(target, container, slot);
}

// param 1: a bag item goes straight to its equipment slot (the key's category
// byte, after level / character checks); an equipped item goes to the first free
// place of this page's bag (none -> box 0x2089000 text 0x0C).
void BagPagePanel::slot_use(int container, int slot) {
  ItemUi* u = iu();
  ItemState* st = state();
  if (!u || !st || !u->hand().empty()) return;
  ItemActions* act = u->actions();
  if (container == kEquipment) {
    if (st->item(kEquipment, slot).empty()) return;
    const int cap = std::min(st->capacity(layout_.container), kBagSlots);
    int free_slot = -1;
    for (int s = 0; s < cap; ++s) {
      if (st->item(layout_.container, s).empty()) {
        free_slot = s;
        break;
      }
    }
    if (free_slot < 0) {
      if (UiRoot* root = ui()) root->broadcast(0x2089000, 2, kTextInventoryFull, 0);
      return;
    }
    if (act) act->move(kEquipment, slot, layout_.container, free_slot);
    return;
  }
  if (layout_.equip_count == 0) {  // consumables are used, not worn: (LUI)
    if (lui::LuiBridge* b = lui::bridge()) b->use_consumable(slot);
    return;
  }
  const ItemView it = st->item(container, slot);
  if (it.empty()) return;
  const int target = (static_cast<std::uint32_t>(it.key) >> 16) & 0xFF;  // key byte 2 = ITEM key[0]
  if (st->level() < u->level_of(it.key)) {
    if (act) act->system_text(kTextLevelTooLowEquip);
    return;
  }
  const int av = u->avatar_of(it.key);
  if (av != 0 && st->selected_char() + 1 != av) {
    if (act) act->system_text(kTextCannotWear);
    return;
  }
  if (act) act->move(container, slot, kEquipment, target);
}

bool BagPagePanel::handle(Control& src, std::uint32_t event) {
  const std::uint32_t id = src.control_id();
  if (auto* slot = dynamic_cast<ItemSlotFrame*>(&src)) {
    (void)slot;
    for (int i = 0; i < layout_.equip_count; ++i) {
      if (equip_slots_[static_cast<std::size_t>(i)] == &src) {
        const int e = equip_slot_for(id);
        if (event == kSlotClick) slot_click(kEquipment, e);
        else if (event == kSlotUse) slot_use(kEquipment, e);
        return true;
      }
    }
    const int g = grid_index(id);
    if (g >= 0 && g < 16 && bag_slots_[static_cast<std::size_t>(g)] == &src) {
      const int index = g + scroll() * 4;
      ItemState* st = state();
      if (st && index >= st->capacity(layout_.container)) return true;  // past the capacity: ignored
      if (event == kSlotClick) slot_click(layout_.container, index);
      else if (event == kSlotUse) slot_use(layout_.container, index);
      return true;
    }
    return false;
  }
  if (event != kEventClick) return false;
  if (id == 1) {  // close (refused while the hand holds an item: case 1)
    if (iu() && !iu()->hand().empty()) return true;
    if (UiRoot* root = ui()) root->broadcast(layout_.tag, 1, 0, 0);
    return true;
  }
  // tabs: through the main panel
  const int pages[3] = {1, 2, 4};
  for (int i = 0; i < 3; ++i) {
    if (id == layout_.tab_ids[static_cast<std::size_t>(i)]) {
      if (iu() && !iu()->hand().empty()) return true;
      if (UiRoot* root = ui()) show_inventory_page(*root, pages[i]);
      return true;
    }
  }
  if (id == layout_.trash_id) {
    // case 0x30: drop the picked item (ItemDropReq, phase G6); equipped items cannot
    // be thrown away (GAMEIN 0x79).
    if (ItemUi* u = iu(); u && u->picked().present() && u->actions()) {
      u->actions()->system_text(u->picked().container == kEquipment ? 0x79 : 0x78);
    }
    return true;
  }
  if (id == 2) return true;  // scroll bar step: the next draw uses its value
  return false;
}

// base draw, then per visible bag cell the pick highlight
// (ItemBG) and the icon, the locked marks past the capacity, then the
// equipment slots, the stack counts (tackle page) and the gold text.
void BagPagePanel::draw(UiRenderer& r, int ox, int oy) {
  Panel::draw(r, ox, oy);
  if (!visible()) return;
  ItemUi* u = iu();
  ItemState* st = state();
  if (!u || !st) return;
  const int cap = st->capacity(layout_.container);
  const int first = scroll() * 4;
  bool locked = false;
  GdiFont* font = page().font("Tahoma12");
  auto draw_count = [&](const ItemView& it, int x, int y) {
    if (!font || it.count < 2 || layout_.container != kBagTackle) return;
    const std::wstring t = std::to_wstring(it.count);
    const int w = font->width(t);
    font->draw(r, x + kSlotPx - w - 1, y + kSlotPx - font->line_height(), t, 0xFFFFFFFF,
               Rect{x, y, x + kSlotPx, y + kSlotPx});
  };
  for (int g = 0; g < 16; ++g) {
    Control* c = bag_slots_[static_cast<std::size_t>(g)];
    if (!c) continue;
    const int index = first + g;
    if (index >= cap) {
      locked = true;
      break;
    }
    const ItemView it = st->item(layout_.container, index);
    if (it.empty()) continue;
    const Point p = c->screen_pos();
    const auto& pk = u->picked();
    if (pk.present() && pk.container == layout_.container && pk.slot == index) draw_tex(r, u->common(0), p.x, p.y);
    draw_tex(r, u->bag_icon(it.key), p.x, p.y);
    draw_count(it, p.x, p.y);
  }
  for (Control* l : locks_) {
    if (l) l->set_visible(locked);
  }
  for (int i = 0; i < layout_.equip_count; ++i) {
    Control* c = equip_slots_[static_cast<std::size_t>(i)];
    if (!c) continue;
    const int e = equip_slot_for(c->control_id());
    const ItemView it = st->item(kEquipment, e);
    if (it.empty()) continue;
    const Point p = c->screen_pos();
    const auto& pk = u->picked();
    if (pk.present() && pk.container == kEquipment && pk.slot == e) draw_tex(r, u->common(0), p.x, p.y);
    draw_tex(r, u->bag_icon(it.key), p.x, p.y);
    draw_count(it, p.x, p.y);
  }
}

// ---------------------------------------------------------------- keep-net

void FishNetPanel::on_init() {
  for (auto& c : children()) {
    const std::uint32_t id = c->control_id();
    if (dynamic_cast<ItemSlotFrame*>(c.get())) {
      const int i = frame_index(id);
      if (i >= 0 && i < 20) frames_[static_cast<std::size_t>(i)] = c.get();
    } else if (id >= 1 && id <= 4 && !dynamic_cast<Button*>(c.get())) {
      digits_[id - 1] = c.get();
    }
  }
}

void FishNetPanel::on_show() {
  page_ = 0;
  set_digits();
}

// The two-digit count and capacity (frames of "0~9(tree)").
void FishNetPanel::set_digits() {
  ItemState* st = state();
  if (!st) return;
  int count = 0;
  const int cap = std::min(st->capacity(kKeepNet), kBagSlots);
  for (int s = 0; s < cap; ++s) count += st->fish(s).empty() ? 0 : 1;
  const int v[4] = {count / 10 % 10, count % 10, cap / 10 % 10, cap % 10};
  for (int i = 0; i < 4; ++i) {
    if (digits_[static_cast<std::size_t>(i)]) digits_[static_cast<std::size_t>(i)]->set_frame(v[i]);
  }
}

bool FishNetPanel::handle(Control& src, std::uint32_t event) {
  if (dynamic_cast<ItemSlotFrame*>(&src)) {
    // LUI: param 1 on a fish frame: the cooking gate ("Start cooking?").
    const int i = frame_index(src.control_id());
    if (event == kSlotUse && i >= 0 && i < 20) {
      if (lui::LuiBridge* b = lui::bridge()) b->fish_net_press(page_ * 20 + i);
    }
    return true;
  }
  if (event != kEventClick) return false;
  switch (src.control_id()) {
    case 5:
      if (UiRoot* root = ui()) root->broadcast(kTagFishNet, 1, 0, 0);
      return true;
    case 6:
      if (page_ > 0) --page_;
      return true;
    case 7: {
      ItemState* st = state();
      const int cap = st ? std::min(st->capacity(kKeepNet), kBagSlots) : 0;
      if ((page_ + 1) * 20 < cap) ++page_;
      return true;
    }
    default: return false;
  }
}

void FishNetPanel::draw(UiRenderer& r, int ox, int oy) {
  set_digits();
  Panel::draw(r, ox, oy);
  if (!visible()) return;
  ItemUi* u = iu();
  ItemState* st = state();
  if (!u || !st) return;
  for (int i = 0; i < 20; ++i) {
    Control* c = frames_[static_cast<std::size_t>(i)];
    if (!c) continue;
    const FishView f = st->fish(page_ * 20 + i);
    if (f.empty()) continue;
    const Point p = c->screen_pos();
    draw_tex(r, u->fish_image(f.fish_id), p.x, p.y);
  }
}

// ---------------------------------------------------------------- tooltip

void ItemInfoBalloon::on_init() {
  for (auto& c : children()) {
    const std::uint32_t id = c->control_id();
    if (auto* e = dynamic_cast<EditBox*>(c.get()); e && id >= 1 && id <= 10) edits_[id] = e;
    if (auto* p = dynamic_cast<ProgressBar*>(c.get()); p && id == 16) durability_ = p;
  }
}

void ItemInfoBalloon::on_show() {
  shown_key_ = -1;
  fill();
}

void ItemInfoBalloon::tick(float) {
  if (!visible()) return;
  ItemUi* u = iu();
  if (!u) return;
  if (u->info().key != shown_key_ || u->info().container != shown_container_ || u->info().slot != shown_slot_) fill();
}

void ItemInfoBalloon::fill() {
  ItemUi* u = iu();
  ItemState* st = state();
  for (EditBox* e : edits_) {
    if (e) e->set_text(L"");
  }
  if (durability_) durability_->set_visible(false);
  if (!u || !st) return;
  const auto& info = u->info();
  shown_key_ = info.key;
  shown_container_ = info.container;
  shown_slot_ = info.slot;
  const data::ItemRecord* rec = u->item_record(info.key);
  if (!rec) return;
  const UiRoot* root = ui();
  auto set = [&](int id, const std::string& cp949) {
    if (edits_[static_cast<std::size_t>(id)]) edits_[static_cast<std::size_t>(id)]->set_text_cp949(cp949);
  };
  set(1, u->item_name(info.key));
  // character: STRINGDATA (key byte 1) - 1, or 0x39 for "any"
  const int av = rec->key[1];
  set(2, std::string(root ? root->string_text(av == 0 ? 0x39 : av - 1) : std::string_view()));
  set(3, std::format("{}", static_cast<int>(rec->kind)));  // "%d\n"
  set(4, "-");                                              // "-\n"
  set(5, std::format("{}", rec->v5c));
  const ItemView it = st->item(info.container, info.slot);
  for (int i = 0; i < 4; ++i) set(6 + i, std::format("{}", it.stats[i]));
  set(10, std::format("{}", rec->v5c * 5));
  if (rec->key[0] == 8 && rec->v64 > 0) {  // rods: durability bar and percent
    const int pct = static_cast<int>(static_cast<std::int64_t>(it.durability) * 100 / static_cast<std::int64_t>(rec->v64));
    if (durability_) {
      durability_->set_visible(true);
      durability_->set_value(static_cast<std::uint32_t>(std::clamp(pct, 0, 100)));
    }
    set(4, std::format("{}%", pct));
  }
}

// ---------------------------------------------------------------- registration

namespace {

BagPageLayout clothes_layout() {
  BagPageLayout l;
  l.tag = kTagInventory;
  l.container = kBagClothes;
  l.page = 1;
  l.equip_first = 1;
  l.gold_id = 41;
  l.trash_id = 48;
  l.tab_ids = {38, 39, 49};
  l.lock_ids = {50, 51};
  l.equip_count = 7;
  l.equip_ids = {25, 32, 33, 34, 35, 36, 37};
  return l;
}

BagPageLayout tackle_layout() {
  BagPageLayout l;
  l.tag = kTagPreparePage;
  l.container = kBagTackle;
  l.page = 2;
  l.equip_first = 8;
  l.gold_id = 40;
  l.trash_id = 41;
  l.tab_ids = {37, 38, 48};
  l.lock_ids = {49, 50};
  l.equip_count = 6;
  l.equip_ids = {25, 32, 33, 34, 35, 36, 0};
  return l;
}

BagPageLayout consumables_layout() {
  BagPageLayout l;
  l.tag = kTagConsumablePage;
  l.container = kBagConsumables;
  l.page = 4;
  l.gold_id = 34;
  l.trash_id = 35;
  l.tab_ids = {25, 32, 36};
  l.lock_ids = {37, 38};
  l.equip_count = 0;
  return l;
}

}  // namespace

void register_inventory_panels() {
  for (std::uint32_t tag : {0x2089010u, 0x2089020u, 0x2089060u, 0x2089050u}) {
    register_panel(tag, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
      return std::make_unique<ItemSlotFrame>(p, n, kSlotUse);
    });
  }
  register_panel(kTagInventory, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<BagPagePanel>(p, n, clothes_layout());
  });
  register_panel(kTagPreparePage, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<BagPagePanel>(p, n, tackle_layout());
  });
  register_panel(kTagConsumablePage, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<BagPagePanel>(p, n, consumables_layout());
  });
  register_panel(kTagFishNet, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<FishNetPanel>(p, n);
  });
  register_panel(kTagItemBalloon, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<ItemInfoBalloon>(p, n);
  });
}

}  // namespace fc::ui::items
