#include "fl_2dui/panels/fish_viewer_panels.h"

#include <algorithm>
#include <format>

#include "fl_2dui/panels/item_ui.h"
#include "fl_2dui/ui_root.h"
#include "fl_2dui/widgets/control.h"
#include "fl_data/game_data.h"
#include "fl_data/item_manager.h"

namespace fc::ui {
namespace fishview {
namespace {

FishViewerHost* g_host = nullptr;

items::ItemUi* iu() { return items::ItemUi::get(); }
items::ItemState* st() { return iu() ? iu()->state() : nullptr; }

// The sprite: (texture, w, h) drawn at a point (colour -1).
void draw_sprite(UiRenderer& r, const render::Texture* t, Point p, int w, int h) {
  if (!t || !t->valid()) return;
  const Rect src{0, 0, std::min(t->width(), w), std::min(t->height(), h)};
  r.draw(*t, p.x, p.y, 0xFFFFFFFF, &src);
}

void set_text(EditBox* e, const std::string& cp949) {
  if (e) e->set_text_cp949(cp949);
}

// The page root's child panel of that class (FLCFrameRoot, as finds them).
Panel* panel_of(Control& from, std::uint32_t tag) {
  Control* root = &from;
  while (root->parent()) root = root->parent();
  return frame_root::find(*root, tag);
}

}  // namespace

std::optional<std::string> map_name(std::uint32_t index) {
  items::ItemUi* u = iu();
  if (!u || !u->data()) return std::nullopt;
  const auto& names = u->data()->txt.list(data::TxtList::MapName);
  if (index >= names.size()) return std::nullopt;
  return names[index];
}

std::string album_known_text(const UiRoot& ui) {
  items::ItemUi* u = iu();
  if (!u) return {};
  const items::ItemUi::FishInfo info = u->fish_info();
  const data::FishRecord* fr = u->fish_record(info.fish_id);
  const float known = g_host && fr ? g_host->catalog_length(fr->enabled) : 0.0f;
  return std::format("[{}]{}\r\n {}{:.2f}Cm\r\n {}{:.2f}Cm", fr ? fr->name : std::string(), ui.string_text(0x58),
                     ui.string_text(0x59), known, ui.string_text(0x5A), info.length_cm);
}

FishViewerHost* FishViewerHost::get() { return g_host; }
void FishViewerHost::set(FishViewerHost* h) { g_host = h; }

// ================================================================ FlCRecentFishPannel

void RecentFishPanel::on_init() {
  up_ = find_by_id(5);
  down_ = find_by_id(6);
  for (int i = 0; i < 3; ++i) cells_[static_cast<std::size_t>(i)] = find_by_id(static_cast<std::uint32_t>(7 + i));
}

// the three cells, then the base OnShow.
void RecentFishPanel::on_show() {
  scroll_ = 0;
  for (Control* c : cells_) {
    if (c) c->set_enabled(true);
  }
}

int RecentFishPanel::entry_of_cell(int cell) const {
  const items::ItemState* s = st();
  if (!s) return -1;
  const int idx = scroll_ - cell + s->catch_count();  // (. index i) - i + count
  return idx > 0 ? idx - 1 : -1;
}

// the base draw, then per cell the highlight and the fish picture.
void RecentFishPanel::draw(UiRenderer& r, int ox, int oy) {
  Panel::draw(r, ox, oy);
  if (!visible()) return;
  items::ItemUi* u = iu();
  items::ItemState* s = st();
  if (!u || !s) return;
  ++draws_;
  drawn_fish_ = {-1, -1, -1};
  drawn_highlight_ = {};
  for (int i = 0; i < 3; ++i) {
    Control* cell = cells_[static_cast<std::size_t>(i)];
    const int e = entry_of_cell(i);
    if (e < 0 || !cell) continue;
    const items::CatchView c = s->catch_entry(e);
    if (c.fish_id == -1) continue;
    const std::int32_t kn = s->fish(c.slot & 0xFF).fish_id;
    const Point p = cell->screen_pos();  // panel + cell
    if (u->picked().container == items::kKeepNet && u->picked().slot == c.slot) {
      draw_sprite(r, u->common(2), p, 0x40, 0x20);  // FishBG.tga
      drawn_highlight_[static_cast<std::size_t>(i)] = true;
      u->info_picture_fish = kn;
      cell->set_enabled(true);
    }
    // FISH. A slot emptied by a move (kn == -1) would read row -1 in the
    // original; nothing is drawn (A-FIX3-03).
    if (kn >= 0) {
      draw_sprite(r, u->fish_image(kn), p, 0x40, 0x20);
      drawn_fish_[static_cast<std::size_t>(i)] = kn;
    }
  }
}

void RecentFishPanel::on_lbutton_down(Point pt) {
  for (Control* c : cells_) {
    if (c && c->visible() && c->screen_rect().contains(pt.x, pt.y)) {
      c->fire(kEventClick);  // reaches handle() through the parent chain, logged by the page
      return;
    }
  }
}

bool RecentFishPanel::handle(Control& src, std::uint32_t event) {
  items::ItemUi* u = iu();
  items::ItemState* s = st();
  const std::uint32_t id = src.control_id();
  if (id > 6 && id < 10 && u && s) {
    ++clicks_;
    // ((id >> 4) * 10 - 7 + (id & 0xF)) + count: the 1-based entry.
    const int count = s->catch_count();
    const int n = scroll_ - ((static_cast<int>(id) >> 4) * 10 - 7 + (static_cast<int>(id) & 0xF)) + count;
    items::CatchView c{-1, 0};
    if (n >= 1) c = s->catch_entry(n - 1);
    UiRoot* ui = this->ui();
    if (n < 1 || c.fish_id == -1) {
      u->clear_picked();
      u->clear_fish_info();
      if (ui) ui->broadcast(kTagFishInfo, 1, 0, 0);
      if (Panel* p = panel_of(*this, kTagFishInfo)) p->set_visible(false);
    } else {
      items::ItemView rec;
      rec.key = c.fish_id;
      rec.count = 1;
      u->set_picked(rec, items::kKeepNet, c.slot);
      u->set_fish_info(c.fish_id, c.slot);
      if (ui) ui->broadcast(kTagFishInfo, 2, 2, 0);
      if (Panel* p = panel_of(*this, kTagFishInfo)) {
        p->set_pos(u->fish_info_x, u->fish_info_y);
      }
      if (ui) ui->logf(std::format("Fish viewer: entry {} (fish {}, keep-net slot {}) -> FlCFishInfoPannel", n - 1,
                                   c.fish_id, c.slot));
    }
    return true;
  }
  if (event == kEventClick && s) {
    const int count = s->catch_count();
    if (id == 5) {  // up: older entries
      if (scroll_ - 3 + count < 1) return true;
      --scroll_;
      return true;
    }
    if (id == 6) {  // down: newer entries
      if (count <= scroll_ + count) return true;
      ++scroll_;
      return true;
    }
  }
  return false;
}

// ================================================================ FlCFishInfoPannel

void FishInfoPanel::on_init() {
  picture_ = find_by_id(1);
  close_ = find_by_id(2);
  album_ = find_by_id(7);
  cook_ = find_by_id(8);
  name_ = find_by_id_as<EditBox>(3);
  length_ = find_by_id_as<EditBox>(4);
  place_ = find_by_id_as<EditBox>(5);
  date_ = find_by_id_as<EditBox>(6);
}

// The original draws the base first and sets the texts after it (they
// show from the next frame); the port sets them first (the same picture one frame earlier).
void FishInfoPanel::draw(UiRenderer& r, int ox, int oy) {
  items::ItemUi* u = iu();
  FishViewerHost* h = FishViewerHost::get();
  const items::ItemUi::FishInfo info = u ? u->fish_info() : items::ItemUi::FishInfo{};
  bool picture = false;
  if (!info.named) {
    set_text(name_, ""), set_text(length_, ""), set_text(place_, ""), set_text(date_, "");
  } else {
    picture = u && u->info_picture_fish != -1;
    set_text(name_, info.name);                                // "%s"
    set_text(length_, std::format("{:.2f}Cm", info.length_cm));  // "%0.2fCm"
    const auto place = map_name(info.place);
    set_text(place_, place ? *place : std::string("(null)"));
    set_text(date_, info.date);
    // the album button while not seated, for a catalog fish, place != 10.
    const data::FishRecord* fr = u ? u->fish_record(info.fish_id) : nullptr;
    const bool album = h && !h->avatar_seated() && fr && fr->enabled != 0 && info.place != kPlaceNoAlbum;
    if (album_) album_->set_visible(album);
    if (cook_) cook_->set_visible(h && h->avatar_cook_area());
  }
  Panel::draw(r, ox, oy);
  if (!visible() || !picture || !picture_) return;
  // the picture (128 x 64) at the picture box + (1, 1).
  const data::FishRecord* pr = u->fish_record(u->info_picture_fish);
  const Point p = picture_->screen_pos();
  if (pr) draw_sprite(r, u->icon_texture(pr->image), Point{p.x + 1, p.y + 1}, 0x80, 0x40);
}

// while the card is shown (set by ShowAt on (panel + 8) + 0xC8,
// cleared by Hide(class) and the X): the cursor over the picture box -> the
// fish manual (0x2082126) for the card's fish, anchored at the card; elsewhere -> hidden.
void FishInfoPanel::tick(float) {
  if (shown == 0 || !visible()) return;  // (a hidden frame gets no tick)
  items::ItemUi* u = iu();
  UiRoot* ui = this->ui();
  if (!u || !ui) return;
  if (!u->hand().empty()) return;  // FLItemManager
  int a = 1;
  if (picture_ && picture_->screen_rect().contains(ui->cursor().x, ui->cursor().y)) {
    const items::ItemUi::FishInfo info = u->fish_info();
    items::ItemView rec;
    rec.key = info.fish_id;
    rec.count = 1;
    u->set_picked(rec, 0, 0);
    const Point p = screen_pos();
    u->fish_info_x = p.x;  // panel's position
    u->fish_info_y = p.y;
    if (info.fish_id != -1) a = 2;
  }
  ui->broadcast(kTagFishMenu, a, 0, 0);
}

bool FishInfoPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  items::ItemUi* u = iu();
  FishViewerHost* h = FishViewerHost::get();
  UiRoot* ui = this->ui();
  switch (src.control_id()) {
    case 2:
      shown = 0;           // (= (this + 8) + 0xC8) = 0
      set_visible(false);  // (this - 0x24)
      return true;
    case 7: {
      if (!u || !h) return true;
      const items::ItemUi::FishInfo info = u->fish_info();  // of the card
      const data::FishRecord* fr = u->fish_record(info.fish_id);
      const int no = fr ? fr->enabled : 0;  // FISH, the catalog number
      if (!h->catalog_registered(no)) {
        h->register_catalog(info.slot);
      } else if (ui) {
        ui->broadcast(0x2089100, 2, kTextAlbumKnown, 0);  // "[%s]Already registered. ..."
      }
      return true;
    }
    case 8:
      if (!h) return true;
      if (h->avatar_flag_144()) return true;
      if (h->cook_pending()) {
        h->system_text(kTextUnprocessed);
        return true;
      }
      if (ui) ui->broadcast(0x2089100, 2, kTextStartCooking, 0);  // OK -> (keep-net)
      return true;
    default:
      return false;
  }
}

std::string FishInfoPanel::text(int id) const {
  const EditBox* e = id == 3 ? name_ : id == 4 ? length_ : id == 5 ? place_ : id == 6 ? date_ : nullptr;
  return e ? e->text_utf8() : std::string();
}
bool FishInfoPanel::album_button_shown() const { return album_ && album_->visible(); }
bool FishInfoPanel::cook_button_shown() const { return cook_ && cook_->visible(); }

// ================================================================ FlCFishMenuPannel

void FishMenuPanel::on_init() {
  for (int i = 0; i < 5; ++i) edits_[static_cast<std::size_t>(i)] = find_by_id_as<EditBox>(static_cast<std::uint32_t>(i + 1));
}

void FishMenuPanel::on_show() {
  for (EditBox* e : edits_) {
    if (e) e->set_text(L"");
  }
}

// the FISHMENU.TXT row of FISH[picked key].id: name, classification,
// maximum size, habitat, prey ("%s" each), then the base draw.
void FishMenuPanel::draw(UiRenderer& r, int ox, int oy) {
  items::ItemUi* u = iu();
  const data::FishMenuRow* row = nullptr;
  if (u && u->data()) {
    const data::FishRecord* fr = u->fish_record(u->picked().item.key);  // FISH +0
    if (fr) row = u->data()->fish_menu.find(fr->id);
  }
  set_text(edits_[0], row ? row->name : std::string());
  set_text(edits_[1], row ? row->classification : std::string());
  set_text(edits_[2], row ? row->max_size : std::string());
  set_text(edits_[3], row ? row->habitat : std::string());
  set_text(edits_[4], row ? row->prey : std::string());
  Panel::draw(r, ox, oy);
}


bool fish_viewer_message(Control& root, std::uint32_t msg, int a, int b) {
  items::ItemUi* u = iu();
  if (msg == kTagFishInfo) {
    if (a == 1) {
      frame_root::hide(root, kTagFishInfo);
      frame_root::hide(root, kTagFishMenu);
      return true;
    }
    if (a != 2) return true;
    // b 0 / 1: left / right of the keep-net window (/ + 0xA4): the keep-net's own
    // path to the card is not ported (A-FIX3-06); b 2: the Fish viewer's fixed place.
    if (b == 2 && u) {
      u->fish_info_x = kInfoX;
      u->fish_info_y = kInfoY;
    }
    if (u) frame_root::show_at(root, kTagFishInfo, {u->fish_info_x, u->fish_info_y});
    return true;
  }
  if (msg == kTagFishMenu) {
    if (a == 1) {
      frame_root::hide(root, kTagFishMenu);
    } else if (a == 2 && u) {
      frame_root::show_at(root, kTagFishMenu, {u->fish_info_x, u->fish_info_y + kMenuDy});
    }
    return true;
  }
  return false;
}

}  // namespace fishview

void register_fish_viewer_panels() {
  using namespace fishview;
  register_panel(kTagRecentFish, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<RecentFishPanel>(p, n);
  });
  register_panel(kTagFishInfo, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<FishInfoPanel>(p, n);
  });
  register_panel(kTagFishMenu, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<FishMenuPanel>(p, n);
  });
}

}  // namespace fc::ui
