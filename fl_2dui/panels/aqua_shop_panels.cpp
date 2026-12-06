// AquaShop.mpd (the aquarium shop: AQUASHOP.FOB) and AquaExhibit.mpd (the public room: rankings
// and favourites), plus the aquarium system menu of common.mpd. Class/address table: aqua_panels.h.
#include <algorithm>
#include <cstring>
#include <format>

#include "engine/core/text.h"
#include "fl_2dui/aqua_game.h"
#include "fl_2dui/managers/aqua_control.h"
#include "fl_2dui/panels/aqua_panels.h"
#include "fl_2dui/panels/system_menu.h"
#include "fl_2dui/panels/options_panel.h"
#include "fl_2dui/text_renderer.h"
#include "fl_2dui/ui_root.h"

namespace fc::ui {

namespace {

void show(Control* c, bool on) {
  if (c) c->set_visible(on);
}

void set_frame_of(Control* c, int f) {
  if (c) c->set_frame(f);
}

// "<name> <level - 9>/11" ("%s %d/%d"): the upgrade step of a tank item.
std::string level_text(const AquaTankView& t, const AquaTankItem& it) {
  return std::format("{} {}/{}", t.name_cp949, it.level - 9, 0xB);
}

}  // namespace

// ---------------------------------------------------------------- FLCAqua_Shop_Box1

// buttons 1..4 (previous, next, the two "Aquarium information"), names 5/6, the
// statics 0x10..0x14 (the box animation, two select frames hidden, two tank icons).
void AquaShopBox1Panel::on_init() {
  first = 1;  // the left box shows my aquarium 1 (the Basic aquarium, entry 0, is not upgradable)
  show(find_by_id(0x11), false);
  show(find_by_id(0x13), false);
  set_frame_of(find_by_id(0x10), 2);  // the box animation table (shorts {2, 0, 1, 2, 2}, ctor) at step 0
  show(find_by_id(1), false);
  show(find_by_id(2), false);
}

// (without the box animation): each box shows "<name> <level>/11", its
// icon and its "Aquarium information" button for a Waterweed tank (level 1..11); an empty box
// shows nothing. "Next" while more aquariums follow, "Previous" after a page turn.
void AquaShopBox1Panel::draw(UiRenderer& r, int ox, int oy) {
  AquaGame* g = game();
  if (g) {
    const int n = g->tank_count();
    for (int side = 0; side < 2; ++side) {
      const int idx = first + side;
      EditBox* name = find_by_id_as<EditBox>(static_cast<std::uint32_t>(5 + side));
      Control* icon = find_by_id(static_cast<std::uint32_t>(side == 0 ? 0x12 : 0x14));
      Control* info = find_by_id(static_cast<std::uint32_t>(3 + side));
      if (name) name->set_text(L"");
      if (idx > n - 1) {
        show(info, false);
        show(icon, false);
        continue;
      }
      const AquaTankView t = g->tank(idx);
      const AquaTankItem it = g->tank_item(t.tank_item);
      if (name) name->set_text_cp949(level_text(t, it));
      show(icon, true);
      set_frame_of(icon, 0);
      const int lv = it.level - 9;
      show(info, lv >= 1 && lv <= 0xB);
    }
    show(find_by_id(2), first + 1 < n - 1);
    show(find_by_id(1), first > 1);
  }
  Panel::draw(r, ox, oy);
}

// 1 / 2 turn the page by two; 3 / 4 show that aquarium in the shop's State panel
// pick it for the upgrade machine.
bool AquaShopBox1Panel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  AquaControl* c = ctl();
  if (!c) return true;
  switch (src.control_id()) {
    case 1: first = std::max(1, first - 2); return true;
    case 2: first += 2; return true;
    case 3:
    case 4: {
      const int idx = first + static_cast<int>(src.control_id() - 3);
      c->upgrade_index = idx;
      if (Page* p = c->current()) {
        if (auto* st = dynamic_cast<AquaShopStatePanel*>(p->find_panel(aqua::kShopState))) st->source = idx;
        if (Panel* up = p->find_panel(aqua::kShopUpgrade)) {
          show(up->find_by_id(6), true);  // the "Upgrade" button
          show(up->find_by_id(7), false);
          show(up->find_by_id(8), false);
        }
      }
      if (AquaGame* g = game()) {
        if (idx < g->tank_count()) g->load_tank(g->tank(idx).tank_item);  // the preview
      }
      return true;
    }
    default: return false;
  }
}

// ---------------------------------------------------------------- FLCAqua_Shop_Purse

// "<cash> Cash" (id 2) and "<ping> Ping" (id 1), "%d%s" with
// STRINGDATA 22 / 23.
void AquaShopPursePanel::draw(UiRenderer& r, int ox, int oy) {
  AquaGame* g = game();
  UiRoot* root = ui();
  if (g && root) {
    set_text_id(2, std::format("{}{}", g->cash(), root->string_text(0x16)));
    set_text_id(1, std::format("{}{}", g->gold(), root->string_text(0x17)));
  }
  Panel::draw(r, ox, oy);
}

// ---------------------------------------------------------------- FLCAqua_Shop_State

// the eight text boxes by id.
void AquaShopStatePanel::on_init() { source = 0; }

// all eight emptied; then for the buy machine's item or one of my
// aquariums (index): name, "Upgrade level: n/10", "Maximum size of fish: nCm",
// "Maximum number of fish", width / height / length, "Theme: ..." (STRINGDATA 0x18..0x1F); an
// aquarium shows "now -> after the upgrade".
void AquaShopStatePanel::draw(UiRenderer& r, int ox, int oy) {
  for (std::uint32_t id = 1; id <= 8; ++id) set_text_id(id, "");
  AquaGame* g = game();
  UiRoot* root = ui();
  if (g && root && source != 0) {
    auto s = [&](int id) { return std::string(root->string_text(id)); };
    if (source == 100) {
      const AquaTankItem it = g->tank_item(g->shop_key(1, 0));
      set_text_id(1, it.name_cp949);
      set_text_id(2, std::format("{}: {}/10", s(0x18), it.level - 9));
      set_text_id(3, std::format("{}: {}Cm", s(0x19), it.max_length));
      set_text_id(4, std::format("{}: {}{}", s(0x1A), it.max_fish, s(0x1B)));
      set_text_id(5, std::format("{}: {}Cm", s(0x1C), it.width));
      set_text_id(6, std::format("{}: {}Cm", s(0x1D), it.height));
      set_text_id(7, std::format("{}: {}Cm", s(0x1E), static_cast<int>(it.length)));
      set_text_id(8, std::format("{}: {}", s(0x1F), it.theme_cp949));
    } else if (source > 0 && source < g->tank_count()) {
      const AquaTankView t = g->tank(source);
      const AquaTankItem cur = g->tank_item(t.tank_item);
      const AquaTankItem nxt = cur.level - 9 != 0xB ? g->tank_item(g->shop_key(cur.equip - 0xD, cur.level - 9)) : cur;
      set_text_id(1, t.name_cp949);
      set_text_id(2, std::format("{}  {} -> {}", s(0x18), cur.level - 9, nxt.level - 9));
      set_text_id(3, std::format("{}  {} -> {}Cm", s(0x19), cur.max_length, nxt.max_length));
      set_text_id(4, std::format("{}  {} -> {} {}", s(0x1A), cur.max_fish, nxt.max_fish, s(0x1B)));
      set_text_id(5, std::format("{}  {} -> {}Cm", s(0x1C), cur.width, nxt.width));
      set_text_id(6, std::format("{}  {} -> {}Cm", s(0x1D), cur.height, nxt.height));
      set_text_id(7, std::format("{}  {} -> {}Cm", s(0x1E), static_cast<int>(cur.length), static_cast<int>(nxt.length)));
      set_text_id(8, std::format("{}  {}", s(0x1F), cur.theme_cp949));
    }
  }
  Panel::draw(r, ox, oy);
}

// ---------------------------------------------------------------- FLCAqua_Shop_Buy

// the theme radio (1), Purchase / OK / Cancel (0x10..0x12) hidden, the price and
// text boxes (0x13, 0x14) and the name box 0x15 hidden; the statics 4..7 (tank icon, coin
// animations, return gate) at frame 0 (the two coin animations overlap, as in the file).
void AquaShopBuyPanel::on_init() {
  for (std::uint32_t id = 0x10; id <= 0x12; ++id) show(find_by_id(id), false);
  show(find_by_id(0x15), false);
  for (std::uint32_t id = 4; id <= 7; ++id) set_frame_of(find_by_id(id), 0);
  if (auto* e = find_by_id_as<EditBox>(0x13)) e->set_text(L"");
  if (auto* e = find_by_id_as<EditBox>(0x14)) e->set_text(L"");
  if (auto* e = find_by_id_as<EditBox>(0x15)) e->set_text(L"");
  item = 0;
}

// (without the coin animation): with the theme picked, the price "<n> Ping" and
// the sale text; otherwise both empty and the tank icon at frame 0.
void AquaShopBuyPanel::draw(UiRenderer& r, int ox, int oy) {
  AquaGame* g = game();
  UiRoot* root = ui();
  auto* radio = find_by_id_as<CheckButton>(1);
  if (g && root && radio && radio->checked() && item != 0) {
    const AquaTankItem it = g->tank_item(g->shop_key(1, 0));
    set_text_id(0x13, std::format("{}{}", it.price, root->string_text(0x17)));
    set_text_id(0x14, std::format("{}", it.sale_price));
    set_frame_of(find_by_id(4), 1);
  } else {
    set_text_id(0x13, "");
    set_text_id(0x14, "");
    set_frame_of(find_by_id(4), 0);
  }
  Panel::draw(r, ox, oy);
}

// the theme's first tank (AQUASHOP category 1 slot 0) becomes the State
// preview and the scene preview; the Purchase button shows.
void AquaShopBuyPanel::pick(int theme) {
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (!c || !g) return;
  g->sound(2);
  item = theme;
  show(find_by_id(0x10), true);
  g->load_tank(g->shop_key(1, 0));
  if (Page* p = c->current()) {
    if (auto* st = dynamic_cast<AquaShopStatePanel*>(p->find_panel(aqua::kShopState))) st->source = 100;
  }
}

// the typed name (1..10 bytes, word filter, not one of my aquariums' names) and
// enough ping -> ItemBuyReq {AQUASHOP key, 1, name}; boxes 6 (bad name), 7 (name taken),
// 0x0A (ping).
void AquaShopBuyPanel::buy() {
  AquaGame* g = game();
  if (!g || g->waiting()) return;
  std::string name;
  if (auto* e = find_by_id_as<EditBox>(0x15)) name = text::utf8_to_cp949(e->text_utf8());
  if (name.empty() || name.size() > 10 || !g->name_allowed(name)) {
    box(6);
    return;
  }
  for (int i = 0; i < g->tank_count(); ++i) {
    if (_stricmp(name.c_str(), g->tank(i).name_cp949.c_str()) == 0) {
      box(7);
      return;
    }
  }
  const std::int32_t key = g->shop_key(1, item > 0 ? item - 1 : 0);
  if (g->gold() < g->tank_item(key).price) {
    box(0x0A);
    return;
  }
  g->set_waiting(true);
  g->send_buy(key, 1, name);
  for (std::uint32_t id = 0x10; id <= 0x12; ++id) show(find_by_id(id), false);
  show(find_by_id(0x15), false);
  item = 0;
}

// 1 the theme tab (pick), 0x10 Purchase (the coin goes in: OK / Cancel and the name
// box show), 0x11 OK (buy), 0x12 Cancel (hide).
bool AquaShopBuyPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  switch (src.control_id()) {
    case 1:
      if (item == 0) pick(1);
      return true;
    case 0x10:
      show(find_by_id(0x10), false);
      show(find_by_id(0x11), true);
      show(find_by_id(0x12), true);
      show(find_by_id(0x15), true);
      if (Page* p = &page()) {
        if (auto* e = find_by_id_as<EditBox>(0x15)) p->set_focus(e);
      }
      return true;
    case 0x11: buy(); return true;
    case 0x12:
      for (std::uint32_t id = 0x10; id <= 0x12; ++id) show(find_by_id(id), false);
      show(find_by_id(0x15), false);
      item = 0;
      return true;
    default: return false;
  }
}

// ---------------------------------------------------------------- FLCAqua_Shop_Upgrade

// buttons 6..8 hidden, the edit boxes 0x10..0x12 emptied, 0x13 hidden, statics
// 1..5 at frame 0.
void AquaShopUpgradePanel::on_init() {
  for (std::uint32_t id = 6; id <= 8; ++id) show(find_by_id(id), false);
  for (std::uint32_t id = 0x10; id <= 0x13; ++id) {
    if (auto* e = find_by_id_as<EditBox>(id)) e->set_text(L"");
  }
  show(find_by_id(0x13), false);
  for (std::uint32_t id = 1; id <= 5; ++id) set_frame_of(find_by_id(id), 0);
}

// with an aquarium picked (the "Upgrade" button shown): "n/10" now and next and
// the price of the next step.
void AquaShopUpgradePanel::draw(UiRenderer& r, int ox, int oy) {
  AquaControl* c = ctl();
  AquaGame* g = game();
  Control* up = find_by_id(6);
  if (c && g && up && up->visible() && c->upgrade_index > 0 && c->upgrade_index < g->tank_count()) {
    const AquaTankItem cur = g->tank_item(g->tank(c->upgrade_index).tank_item);
    const int lv = cur.level - 9;
    set_text_id(0x10, std::format("{}/10", lv));  // "%d/10"
    set_text_id(0x11, std::format("{}/10", lv + 1));
    const AquaTankItem nxt = g->tank_item(g->shop_key(cur.equip - 0xD, lv));
    UiRoot* root = ui();
    set_text_id(0x12, std::format("{}{}", nxt.price, root ? root->string_text(0x17) : std::string_view()));
    set_frame_of(find_by_id(2), 1);
  } else {
    for (std::uint32_t id = 0x10; id <= 0x12; ++id) set_text_id(id, "");
  }
  Panel::draw(r, ox, oy);
}

// 6 the coin goes in (OK / Cancel), 7 OK -> AquaUpgradeReq for the picked
// aquarium, 8 Cancel.
bool AquaShopUpgradePanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (!c || !g) return true;
  switch (src.control_id()) {
    case 6:
      show(find_by_id(6), false);
      show(find_by_id(7), true);
      show(find_by_id(8), true);
      return true;
    case 7:
      if (g->waiting()) return true;
      g->set_waiting(true);
      g->send_aqua_upgrade(c->upgrade_index);
      show(find_by_id(7), false);
      show(find_by_id(8), false);
      return true;
    case 8:
      show(find_by_id(7), false);
      show(find_by_id(8), false);
      show(find_by_id(6), true);
      return true;
    default: return false;
  }
}

// ---------------------------------------------------------------- FLCAqua_Shop_Lower

// 1 exit (back to the select page, the tank's limits again), 3 sell
// (box 0x43 "not available").
bool AquaShopLowerPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  AquaControl* c = ctl();
  AquaGame* g = game();
  switch (src.control_id()) {
    case 1:
      if (!c) return true;
      if (g) g->sound(1);
      c->back(0);
      return true;
    case 2: return true;
    case 3: box(0x43); return true;
    default: return false;
  }
}

// ---------------------------------------------------------------- AquaExhibit.mpd

// The rows of the ranking lists (the cell callbacks of 0x4F2..): "<name>@<owner>"
// (STRINGDATA 15 shape) in 0xFFE0DD75, the score in the boxes next to the week / total lists.
void AquaRankListBox::draw(UiRenderer& r, int ox, int oy) {
  UiRoot* root = page_.ui_root();
  auto* c = root ? dynamic_cast<AquaControl*>(root->state_ui()) : nullptr;
  AquaGame* g = c ? c->game() : nullptr;
  std::vector<std::vector<std::wstring>> rows;
  if (g) {
    const int n = favourites ? g->favourite_count() : std::min(count_, g->ranking_count() - first_);
    for (int i = 0; i < n; ++i) {
      const AquaTankView t = favourites ? g->favourite(i) : g->ranking(first_ + i);
      const std::wstring txt = cp949_to_wide(std::format("{}@{}", t.name_cp949, t.owner_cp949));
      if (image_col_) rows.push_back({L"", txt});
      else if (columns().size() > 1) rows.push_back({cp949_to_wide(std::format("{}", i + 1)), txt});
      else rows.push_back({txt});
    }
  }
  draw_rows(r, ox, oy, rows, aqua::kRowColor);
}

// A row asks AquaViewReq for that aquarium (with both strings empty).
void AquaRankListBox::on_lbutton_down(Point pt) {
  if (!enabled() || row_height() <= 0) return;
  const int row = (pt.y - screen_rect().top) / row_height();
  UiRoot* root = page_.ui_root();
  auto* c = root ? dynamic_cast<AquaControl*>(root->state_ui()) : nullptr;
  AquaGame* g = c ? c->game() : nullptr;
  if (!g || g->waiting()) return;
  const int idx = top() + row;
  const int n = favourites ? g->favourite_count() : std::min(count_, g->ranking_count() - first_);
  if (row < 0 || row >= row_count() || idx >= n) return;
  set_selected(idx);
  const AquaTankView t = favourites ? g->favourite(idx) : g->ranking(first_ + idx);
  g->set_waiting(true);
  g->set_pending(100);
  g->send_aqua_view(t.key);
}

// the edit boxes start empty (the
// address box of the top bar, the score boxes of the week / total lists).
void AquaExhibitPanel::on_init() {
  for (std::uint32_t id = 1; id <= 6; ++id) {
    if (auto* e = find_by_id_as<EditBox>(id)) e->set_text(L"");
  }
}

// the week list shows each aquarium's week recommendations, the total
// list its total (the ranking entry's) in the boxes 2..6.
void AquaExhibitPanel::draw(UiRenderer& r, int ox, int oy) {
  AquaGame* g = game();
  if (g && (tag() == aqua::kWeek || tag() == aqua::kUnity)) {
    const int first = tag() == aqua::kWeek ? 0 : 5;
    for (int i = 0; i < 5; ++i) {
      const int k = first + i;
      set_text_id(static_cast<std::uint32_t>(2 + i), k < g->ranking_count() ? std::format("{}", g->ranking(k).v20) : std::string());
    }
  }
  Panel::draw(r, ox, oy);
}

// (Exhibit_Top): 2 visit by name, 3 EXIT; the list frames'
// handlers (favourites: 8 deletes the ticked ones) forward the rest.
bool AquaExhibitPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (!c || !g) return true;
  if (tag() == aqua::kExhibitTop) {
    switch (src.control_id()) {
      case 3:
        g->sound(1);
        c->back(2);
        return true;
      case 2:
        return true;  // visit by name: AquaViewReq{0, name} (A-L1C-06: not wired)
      default: return false;
    }
  }
  return false;
}

// ---------------------------------------------------------------- FlCAquaSystemMenu (common.mpd)

// 1..4 / 6 the select page's buttons (1 public room, 2 observe, 3 shop,
// 4 sale, 6 exit), 5 map move, 7 change character (state 4), 8 options, 9 game exit
// (box 0x37). Every button closes the menu first.
bool AquaSystemMenuPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  UiRoot* root = ui();
  if (!root) return true;
  const std::uint32_t id = src.control_id();
  if (id >= 1 && id <= 0xB) root->broadcast(aqua::kSystemMenu, 1, 0, 0);
  auto* c = dynamic_cast<AquaControl*>(root->state_ui());
  AquaGame* g = c ? c->game() : nullptr;
  if (g) g->sound(1);
  Page* p = c ? c->current() : nullptr;
  auto* fish = p ? dynamic_cast<AquaSelectFishPanel*>(p->find_panel(aqua::kSelectFish)) : nullptr;
  switch (id) {
    case 1:
      if (fish && c) {
        c->leaving = true;
        c->go_page(3);
        if (g) g->send_aqua_ranking();
      }
      return true;
    case 2:
      if (fish) fish->observe();
      return true;
    case 3:
      if (fish && c && g) {
        c->leaving = true;
        g->set_proc_mode(2);
        c->go_page(2);
      }
      return true;
    case 4: root->broadcast(aqua::kMsgOne, 2, 0x43, 0); return true;
    case 6:
      if (g) g->leave_to_char_select(g->list_index());
      return true;
    case 5: system_map_select(*root); return true;   // (FIX2): CheckOutReq -> Map Select
    case 7: system_char_select(*root); return true;  // in state 5: straight to state 4
    case 8: system_options(*root); return true;      // (the options page is L9's)
    case 9: system_game_exit(*root); return true;
    default: return true;
  }
}

// ---------------------------------------------------------------- registration

void register_aqua_panels() {
  static bool done = false;
  if (done) return;
  done = true;
  auto panel = [](std::uint32_t tag, auto make) { register_panel(tag, make); };
  panel(aqua::kSelectState, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaSelectStatePanel>(p, n);
  });
  panel(aqua::kSelectNet, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaSelectNetPanel>(p, n);
  });
  panel(aqua::kSelectFish, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaSelectFishPanel>(p, n);
  });
  panel(aqua::kSelectCheck, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaSelectCheckPanel>(p, n);
  });
  panel(aqua::kSelectCondition, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaSelectConditionPanel>(p, n);
  });
  panel(aqua::kSelectList, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaSelectListPanel>(p, n);
  });
  for (std::uint32_t t : {aqua::kSelectTop, aqua::kMainTop, aqua::kShopTop}) {
    panel(t, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
      return std::make_unique<AquaNoticePanel>(p, n);
    });
  }
  panel(aqua::kMainLower, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaMainLowerPanel>(p, n);
  });
  panel(aqua::kMainFeed, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaMainFeedPanel>(p, n);
  });
  panel(aqua::kMainFunctional, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaMainFunctionalPanel>(p, n);
  });
  for (std::uint32_t t : {aqua::kMainCondAqua, aqua::kMainCondFish}) {
    panel(t, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
      return std::make_unique<AquaMainConditionPanel>(p, n);
    });
  }
  panel(aqua::kShopBox1, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaShopBox1Panel>(p, n);
  });
  panel(aqua::kShopPurse, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaShopPursePanel>(p, n);
  });
  panel(aqua::kShopState, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaShopStatePanel>(p, n);
  });
  panel(aqua::kShopBuy, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaShopBuyPanel>(p, n);
  });
  panel(aqua::kShopUpgrade, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaShopUpgradePanel>(p, n);
  });
  panel(aqua::kShopLower, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaShopLowerPanel>(p, n);
  });
  for (std::uint32_t t : {aqua::kExhibitTop, aqua::kFavourites, aqua::kLatest, aqua::kUnity, aqua::kWeek}) {
    panel(t, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
      return std::make_unique<AquaExhibitPanel>(p, n);
    });
  }
  panel(aqua::kSystemMenu, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AquaSystemMenuPanel>(p, n);
  });
  // list boxes (MListBox subclasses)
  register_control(aqua::kNetListSel, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Control> {
    return std::make_unique<AquaNetListBox>(p, n);
  });
  register_control(aqua::kListSel, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Control> {
    return std::make_unique<AquaListBox>(p, n);
  });
  // rankings: UI week (shown with a), 5 total (b), 12 latest
  register_control(aqua::kWeekBox, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Control> {
    return std::make_unique<AquaRankListBox>(p, n, 0, 5, false);
  });
  register_control(aqua::kUnityBox, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Control> {
    return std::make_unique<AquaRankListBox>(p, n, 5, 5, true);
  });
  register_control(aqua::kLatestBox, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Control> {
    return std::make_unique<AquaRankListBox>(p, n, 10, 12, false);
  });
  register_control(aqua::kFavouritesBox, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Control> {
    auto b = std::make_unique<AquaRankListBox>(p, n, 0, 10, false);
    b->favourites = true;
    return b;
  });
  // The aquarium grid frames of AquaSelect.mpd are MFrames the panel reacts to (the MFrame
  // interface query): built as clickable frames. Other MFrames: the default.
  register_control(0x02080000, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Control> {
    if (p.file_name().size() < 14 || _stricmp(p.file_name().c_str(), "AquaSelect.mpd") != 0) return nullptr;
    const std::string nm = n.props.name.value_or(std::string());
    // the instance names "<fish frame>N": U+BB3C U+ACE0 U+AE30 U+D504 U+B808 U+C784 in UTF-8
    static const unsigned char kPrefix[] = {0xEB, 0xAC, 0xBC, 0xEA, 0xB3, 0xA0, 0xEA, 0xB8, 0xB0,
                                            0xED, 0x94, 0x84, 0xEB, 0xA0, 0x88, 0xEC, 0x9E, 0x84};
    const std::string prefix(reinterpret_cast<const char*>(kPrefix), sizeof(kPrefix));
    if (nm.rfind(prefix, 0) != 0) return nullptr;
    return std::make_unique<AquaClickFrame>(p, n);
  });
}

}  // namespace fc::ui
