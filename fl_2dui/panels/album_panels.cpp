#include "fl_2dui/panels/album_panels.h"

#include <algorithm>
#include <format>
#include <string>

#include "fl_2dui/managers/game_in_control.h"
#include "fl_2dui/panels/item_ui.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"

namespace fc::ui {

namespace {

void edit_text(Control& panel, std::uint32_t id, std::string_view cp949) {
  if (auto* e = panel.find_by_id_as<EditBox>(id)) e->set_text_cp949(cp949);
}
void bar_range(Control& panel, std::uint32_t id, std::uint32_t max) {
  if (auto* b = panel.find_by_id_as<ProgressBar>(id)) b->set_range_max(max);
}
void bar(Control& panel, std::uint32_t id, std::uint32_t value) {
  if (auto* b = panel.find_by_id_as<ProgressBar>(id)) b->set_value(value);
}

GameInControl* game_in(const Panel& p) {
  UiRoot* r = p.ui();
  return r ? dynamic_cast<GameInControl*>(r->state_ui()) : nullptr;
}

// "%s" of a C string that may be NULL: MSVC's sprintf prints "(null)" (LETxtData
// return NULL past the list's count).
std::string txt_or_null(const UiRoot* r, data::TxtList list, int i) {
  if (!r || !r->data() || i < 0) return "(null)";
  const auto& l = r->data()->txt.list(list);
  return i < static_cast<int>(l.size()) ? l[static_cast<std::size_t>(i)] : std::string("(null)");
}

const data::FishRecord* fish_row(const UiRoot* r, int fish_id) {
  if (!r || !r->data() || fish_id < 0) return nullptr;
  return r->data()->items.fish.find(static_cast<std::uint16_t>(fish_id));
}

bool under_cursor(const Control* c, Point cur) {
  return c && c->screen_rect().contains(cur.x, cur.y);  // MStatic
}

}  // namespace

// ================================================================ FlCCharacterInfo_Pannel

// only caches the children by ControlID; the rewrite finds them by id.
void GameCharInfoPanel::on_init() { hovered_ = -2; }

void GameCharInfoPanel::on_show() {
  refresh();
  hovered_ = -2;
}

// (and the same writes after the base draw):
//   0x10 "%s" name, 0x11 "%d" level, 0x12 "%s" ;PlayClass[grade - 1], 0x13 "%d" equipment
//   capacity + bar 1 (range 50), 0x14 strength + bar 2 (50), 0x15 luck + bar 3 (100),
//   0x16 focus power + bar 4 (500), 0x17 focus rate + bar 5 (300), 0x18 HP + bar 6 (range = max HP).
void GameCharInfoPanel::refresh() {
  GameInControl* g = game_in(*this);
  if (!g) return;
  const HudPlayer p = g->ctx().player();
  edit_text(*this, 0x10, p.name_cp949);                                               // "%s"
  edit_text(*this, 0x11, std::format("{}", p.level & 0xFF));                           // "%d"
  edit_text(*this, 0x12, txt_or_null(ui(), data::TxtList::PlayClass, (p.grade & 0xFF) - 1));
  edit_text(*this, 0x13, std::format("{}", p.equip_capacity));
  bar_range(*this, 1, 0x32);
  bar(*this, 1, static_cast<std::uint32_t>(p.equip_capacity));
  edit_text(*this, 0x14, std::format("{}", p.strength));
  bar_range(*this, 2, 0x32);
  bar(*this, 2, static_cast<std::uint32_t>(p.strength));
  edit_text(*this, 0x15, std::format("{}", p.luck));
  bar_range(*this, 3, 100);
  bar(*this, 3, static_cast<std::uint32_t>(p.luck));
  edit_text(*this, 0x16, std::format("{}", p.focus_power));
  bar_range(*this, 4, 500);
  bar(*this, 4, static_cast<std::uint32_t>(p.focus_power));
  edit_text(*this, 0x17, std::format("{}", p.focus_rate));
  bar_range(*this, 5, 300);
  bar(*this, 5, static_cast<std::uint32_t>(p.focus_rate));
  edit_text(*this, 0x18, std::format("{}", p.hp));
  bar_range(*this, 6, static_cast<std::uint32_t>(p.hp_max));
  bar(*this, 6, static_cast<std::uint32_t>(p.hp));
}

// the base draw, then the texts again (they show on the next frame in
// the original; here before the draw, so a change shows at once).
void GameCharInfoPanel::draw(UiRenderer& r, int ox, int oy) {
  if (visible()) refresh();
  Panel::draw(r, ox, oy);
}

// (gated; here: while the window is visible). The original re-broadcasts
// every frame; only changes are broadcast here (FL2DUI logs each message), which gives the same
// result because ShowAt positions a panel only on its first show.
// Not ported: the flag that makes the tick call once more (the draw
// writes the same texts every frame, A-L11-03).
void GameCharInfoPanel::tick(float dt) {
  (void)dt;
  UiRoot* r = ui();
  GameInControl* g = game_in(*this);
  if (!r || !g || !visible()) {
    hovered_ = -2;
    return;
  }
  const Point cur = page().cursor();
  int hit = -1;
  for (int i = 0; i < 6; ++i) {
    Control* f = find_by_id(0x30u + static_cast<std::uint32_t>(i));  // i * 4
    if (under_cursor(f, cur)) {
      hit = i;
      // FLGameInControl frame's position, 0x54 higher
      const Point p = f->screen_pos();
      g->balloon_pos() = Point{p.x, p.y - 0x54};
      break;
    }
  }
  if (hit == hovered_) return;
  hovered_ = hit;
  if (hit < 0) {
    r->broadcast(album::kCharInfoBalloon, 1, 0, 0);
    return;
  }
  r->broadcast(album::kCharInfoBalloon, 2, 0, 0);
  // the balloon panel + 1
  if (Page* gp = g->page()) {
    if (auto* b = dynamic_cast<CharInfoBalloonPanel*>(gp->find_panel(album::kCharInfoBalloon))) b->index = hit + 1;
  }
}

// 0x20 / 0x21 -> MainPannel.
bool GameCharInfoPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  const std::uint32_t id = src.control_id();
  if (id < 0x20 || id > 0x21) return false;
  if (UiRoot* r = ui()) toggle_character_info(*r);
  return true;
}

// ================================================================ FlCharInfo_Balloon

// base draw, then edit 1 = "%s" of STRINGDATA[index + 0x32].
void CharInfoBalloonPanel::draw(UiRenderer& r, int ox, int oy) {
  Panel::draw(r, ox, oy);
  if (UiRoot* u = ui()) edit_text(*this, 1, u->string_text(index + 0x32));
}

// ================================================================ FLCFishAlbumFrame

// 8 rounded up, current page 1.
AlbumPanel::AlbumPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {
  const int n = count();
  pages_ = n / 8 + (n % 8 != 0 ? 1 : 0);
  page_no_ = 1;
}

int AlbumPanel::count() const {
  UiRoot* r = ui();
  return r && r->data() ? r->data()->items.fish.enabled_count : 0;
}

// edits 0x10..0x40 emptied ((id - 0x10) * 4 -> "").
void AlbumPanel::on_init() {
  const int n = count();  // the ctor's page count again (the game data is certainly bound now)
  pages_ = std::max(1, n / 8 + (n % 8 != 0 ? 1 : 0));
  for (std::uint32_t id = 0x10; id <= 0x40; ++id) edit_text(*this, id, "");
  hovered_ = -2;
}

// "1/%d" of the page count, then the fill of the current page.
void AlbumPanel::on_show() {
  edit_text(*this, 0x40, std::format("1/{}", pages_));
  fill(page_no_);
  hovered_ = -2;
}

void AlbumPanel::fill(int page) {
  if (page != 0) page_no_ = page;
  UiRoot* r = ui();
  GameInControl* g = game_in(*this);
  edit_text(*this, 0x40, std::format("{}/{}", page_no_, pages_));  // "%d/%d"
  const int n = count();
  for (int i = 0; i < album::kEntries; ++i) {
    const int index = (page_no_ - 1) * 8 + i;
    const auto id = static_cast<std::uint32_t>(i);
    const std::uint32_t num = 0x18 + id, d0 = 0x20 + id * 4;
    edit_text(*this, num, std::format("No.{}", index + 1));  // "No.%d"
    if (index >= n) {
      for (std::uint32_t k = 0; k < 4; ++k) edit_text(*this, d0 + k, "");
      edit_text(*this, num, "");
      continue;
    }
    const HudCatalogEntry e = g ? g->ctx().catalog_entry(index) : HudCatalogEntry{};
    if (!e.registered) {
      for (std::uint32_t k = 0; k < 4; ++k) edit_text(*this, d0 + k, "");
      continue;
    }
    const data::FishRecord* f = fish_row(r, e.fish_id);
    edit_text(*this, d0, (f ? f->name : std::string("(null)")) + "\r\n");          // "%s\r\n" FISH
    edit_text(*this, d0 + 1, std::format("{:.2f}Cm\r\n", e.length_cm));             // "%0.2fCm\r\n"
    edit_text(*this, d0 + 2, txt_or_null(r, data::TxtList::MapName, e.caught_map) + "\r\n");
    edit_text(*this, d0 + 3, e.date + "\r\n");                                       // "%s\r\n"
  }
}

// the first part (gated; here: while visible).
void AlbumPanel::hover() {
  UiRoot* r = ui();
  GameInControl* g = r ? dynamic_cast<GameInControl*>(r->state_ui()) : nullptr;
  items::ItemUi* iu = items::ItemUi::get();
  if (!r || !g || !visible()) {
    hovered_ = -2;
    return;
  }
  if (iu && !iu->hand().empty()) return;  // FLItemManager: an item in the hand
  const Point cur = page().cursor();
  const int first = (page_no_ - 1) * 8;
  const int n = count();
  std::int32_t fish = -1;  // the record's fish id (-1: nothing / never registered -> hidden)
  int hit = -1;
  for (int i = 0; i < album::kEntries; ++i) {
    Control* pic = find_by_id(0x10u + static_cast<std::uint32_t>(i));  // i * 4
    if (!under_cursor(pic, cur)) continue;
    if (first + i >= n) break;  // past the catalog: the loop ends, the fish menu is hidden
    const HudCatalogEntry e = g->ctx().catalog_entry(first + i);
    fish = e.fish_id;
    if (iu) iu->set_picked_record(e.fish_id, 1, 0, 0);  // {fish id, count 1}, 0, 0
    const Point p = pic->screen_pos();
    if (iu) {  // (FIX3 keeps them in the item UI)
      iu->fish_info_x = p.x;
      iu->fish_info_y = p.y + 199;
    }
    hit = i;
  }
  // 2 (show) unless the record's fish is -1. The original re-sends it every frame; ShowAt
  // only positions on the first show, so moving from one entry straight onto another
  // keeps the panel where it is and only its text changes (oracle_album_hover_lower.png).
  const int key = fish == -1 ? -1 : first + hit;
  if (key == hovered_) return;  // changes only (FL2DUI logs every message)
  hovered_ = key;
  r->broadcast(album::kFishMenu, key < 0 ? 1 : 2, 0, 0);
}

void AlbumPanel::tick(float dt) {
  (void)dt;
  hover();
}

// (the hover again), base draw, then the pictures of the registered entries.
void AlbumPanel::draw(UiRenderer& r, int ox, int oy) {
  Panel::draw(r, ox, oy);
  if (!visible()) return;
  UiRoot* u = ui();
  GameInControl* g = game_in(*this);
  items::ItemUi* iu = items::ItemUi::get();
  if (!u || !g || !iu) return;
  const int first = (page_no_ - 1) * 8;
  const int n = count();
  for (int i = 0; i < album::kEntries; ++i) {
    if (first + i >= n) break;
    const HudCatalogEntry e = g->ctx().catalog_entry(first + i);
    if (!e.registered) continue;
    Control* pic = find_by_id(0x10u + static_cast<std::uint32_t>(i));
    const data::FishRecord* f = fish_row(u, e.fish_id);
    if (!pic || !f) continue;
    const render::Texture* t = iu->icon_texture(f->image);  // FISH
    if (!t || !t->valid()) continue;
    const Point p = pic->screen_pos();
    const Rect src{0, 0, 0x80, 0x40};  // 128 x 64
    r.draw(*t, p.x + 1, p.y + 1, 0xFFFFFFFF, &src);
  }
}

bool AlbumPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  const std::uint32_t id = src.control_id();
  if (id == 1) {
    if (GameInControl* g = game_in(*this)) g->toggle_album();
    return true;
  }
  if (id == 2) {
    if (--page_no_ < 1) page_no_ = pages_;
    fill(page_no_);
    return true;
  }
  if (id == 3) {
    if (++page_no_ > pages_) page_no_ = 1;
    fill(page_no_);
    return true;
  }
  return false;
}

// ================================================================ helpers

// 0x2082111 visible -> hide (1), else show (2).
void toggle_character_info(UiRoot& root) {
  auto* g = dynamic_cast<GameInControl*>(root.state_ui());
  Panel* p = g && g->page() ? g->page()->find_panel(album::kCharInfo) : nullptr;
  if (!p) return;
  root.broadcast(album::kCharInfo, p->visible() ? 1 : 2, 0, 0);
}

void refresh_album(UiRoot& root) {
  UiManager* sub = root.sub_ui();
  if (!sub) return;
  for (Page* pg : sub->pages()) {
    if (!pg) continue;
    if (auto* a = dynamic_cast<AlbumPanel*>(pg->find_panel(album::kAlbum))) a->fill(0);
  }
}

void register_album_panels() {
  static bool done = false;
  if (done) return;
  done = true;
  register_panel(album::kCharInfo, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<GameCharInfoPanel>(p, n);
  });
  register_panel(album::kCharInfoBalloon, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CharInfoBalloonPanel>(p, n);
  });
  register_panel(album::kAlbum, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<AlbumPanel>(p, n);
  });
}

}  // namespace fc::ui
