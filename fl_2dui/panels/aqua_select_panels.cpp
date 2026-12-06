// AquaSelect.mpd: the aquarium's first screen (fish data, keep-net, aquarium grid, my aquariums).
// Class/address table: aqua_panels.h.
#include <algorithm>
#include <format>
#include <functional>

#include "fl_2dui/aqua_game.h"
#include "fl_2dui/managers/aqua_control.h"
#include "fl_2dui/panels/aqua_panels.h"
#include "fl_2dui/text_renderer.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"

namespace fc::ui {

namespace {

// The frames and ticks of the aquarium grid are numbered by their ControlID printed in hex and
// read back as a decimal number (sprintf("%x") + atoi): id 0x10
// is "10", id 0x20 is "20".
int hex_digits_as_decimal(std::uint32_t id) {
  int v = 0;
  for (char ch : std::format("{:x}", id)) {
    if (ch < '0' || ch > '9') break;  // atoi stops at the first letter
    v = v * 10 + (ch - '0');
  }
  return v;
}

std::wstring wide(std::string_view cp949) { return cp949_to_wide(cp949); }

// Every descendant of `c` (depth first, file order).
void walk(Control& c, const std::function<void(Control&)>& f) {
  for (auto& k : c.children()) {
    f(*k);
    walk(*k, f);
  }
}

// The filled keep-net slot shown on list row `row` (the walk).
int net_slot_of(const AquaGame& g, int row) {
  if (row < 0) return -1;
  int seen = 0;
  const int cap = std::max(g.net_capacity(), 0);
  for (int s = 0; s < aqua::kBagSlots && s < std::max(cap, aqua::kBagSlots); ++s) {
    if (g.net_fish(s).empty()) continue;
    if (seen == row) return s;
    ++seen;
  }
  return -1;
}

}  // namespace

// ---------------------------------------------------------------- helpers

AquaControl* AquaPanel::ctl() const {
  UiRoot* r = ui();
  return r ? dynamic_cast<AquaControl*>(r->state_ui()) : nullptr;
}

AquaGame* AquaPanel::game() const {
  AquaControl* c = ctl();
  return c ? c->game() : nullptr;
}

void AquaPanel::set_text(Control* c, std::string_view cp949) {
  if (auto* e = dynamic_cast<EditBox*>(c)) e->set_text_cp949(cp949);
}

void AquaPanel::set_text_id(std::uint32_t id, std::string_view cp949) { set_text(find_by_id(id), cp949); }

void AquaPanel::set_digit(Control* c, int d) {
  if (c) c->set_frame(std::clamp(d, 0, 9));
}

void AquaPanel::box(int text, bool two) {
  if (UiRoot* r = ui()) r->broadcast(two ? aqua::kMsgTwo : aqua::kMsgOne, 2, text, 0);
}

void AquaListBase::draw_rows(UiRenderer& r, int ox, int oy, const std::vector<std::vector<std::wstring>>& rows,
                             std::uint32_t color) {
  if (!visible()) return;
  const int sx = ox + x_, sy = oy + y_;
  draw_image(r, sx, sy);
  const Rect list{sx, sy, sx + width(), sy + height()};
  for (int row = 0; row < row_count(); ++row) {
    const int i = top() + row;
    if (i < 0 || i >= static_cast<int>(rows.size())) break;
    const auto& cells = rows[static_cast<std::size_t>(i)];
    for (std::size_t c = 0; c < columns().size() && c < cells.size(); ++c) {
      const Column& col = columns()[c];
      if (!col.text) continue;
      GdiFont* f = page_.font(col.resource);
      if (!f) f = page_.default_font();
      if (!f) continue;
      Rect cell{sx + col.x, sy + row * row_height(), sx + col.width, sy + (row + 1) * row_height()};
      cell.left = std::max(cell.left, list.left);
      cell.right = std::min(cell.right, list.right);
      const int y = cell.top + (row_height() - f->line_height() + 1) / 2;  // centred, rounded down the row
      f->draw(r, sx + col.x, y, cells[c], color, cell);
    }
  }
  draw_children(r, sx, sy);
}

// ---------------------------------------------------------------- FLCAqua_Select_State

// the edit boxes 1..5 by id, their texts emptied.
void AquaSelectStatePanel::on_init() {
  for (int i = 0; i < 5; ++i) {
    edits_[i] = find_by_id_as<EditBox>(static_cast<std::uint32_t>(i + 1));
    if (edits_[i]) edits_[i]->set_text(L"");
  }
}

// nothing selected -> the four texts empty; else the fish of the selected keep-net
// row or aquarium slot: name, catch date, place, "%0.2fCm", and its picture
// (128x64) at the picture box + 16.
void AquaSelectStatePanel::draw(UiRenderer& r, int ox, int oy) {
  AquaControl* c = ctl();
  AquaGame* g = game();
  AquaFishView f;
  if (c && g && (c->net_sel != 0 || c->aqua_sel != 0)) {
    if (c->aqua_sel != 0) f = g->aqua_fish(c->aqua_sel - 1);
    if (c->net_sel != 0) f = g->net_fish(net_slot_of(*g, c->net_sel - 1));
  }
  if (f.empty() || !g) {
    for (int i = 0; i < 4; ++i) set_text(edits_[i], "");
  } else {
    set_text(edits_[0], g->fish_name(f.fish_id));
    set_text(edits_[3], std::format("{:.2f}Cm", f.length_cm));  // "%0.2fCm"
    // MapName of the map of the catch (L11 traced it, A-L11-01;
    // MSVC prints "(null)" past the list)
    const UiRoot* u = ui();
    const auto* maps = u && u->data() ? &u->data()->txt.list(data::TxtList::MapName) : nullptr;
    set_text(edits_[2], maps && f.value < maps->size() ? (*maps)[f.value] : std::string("(null)"));
    set_text(edits_[1], f.date);
  }
  Panel::draw(r, ox, oy);
  if (!visible() || f.empty() || !g || !edits_[4]) return;
  if (const render::Texture* t = g->fish_picture(f.fish_id); t && t->valid()) {
    const Point p = edits_[4]->screen_pos();
    const Rect src{0, 0, std::min(t->width(), 128), std::min(t->height(), 64)};
    r.draw(*t, p.x + 16, p.y, 0xFFFFFFFF, &src);
  }
}

// ---------------------------------------------------------------- FLCAqua_Select_FishingNet

// list box, sort buttons (0x100 name, 0x200 size), the nine ticks
// 0x301..0x309 enabled, the digits 1..4, the sort arrows 5/6 hidden.
void AquaSelectNetPanel::on_init() {
  list_ = nullptr;
  for (auto& k : children()) {
    if (auto* l = dynamic_cast<AquaNetListBox*>(k.get())) list_ = l;
  }
  for (int i = 0; i < 9; ++i) {
    boxes_[i] = find_by_id_as<CheckButton>(static_cast<std::uint32_t>(0x301 + i));
    if (boxes_[i]) boxes_[i]->set_enabled(true);
  }
  for (int i = 0; i < 4; ++i) digits_[i] = find_by_id(static_cast<std::uint32_t>(i + 1));
  for (int i = 0; i < 2; ++i) {
    sort_arrows_[i] = find_by_id(static_cast<std::uint32_t>(5 + i));
    if (sort_arrows_[i]) sort_arrows_[i]->set_visible(false);
  }
  if (AquaControl* c = ctl()) c->net_panel = this;
}

// count/capacity digits, the ticks of the visible rows, the list length.
void AquaSelectNetPanel::draw(UiRenderer& r, int ox, int oy) {
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (c && g) {
    const int count = g->net_count();
    const int cap = g->net_capacity() & 0xFF;
    set_digit(digits_[0], count / 10);
    set_digit(digits_[1], count % 10);
    set_digit(digits_[2], cap / 10);
    set_digit(digits_[3], cap % 10);
    for (int i = 0; i < 9; ++i) {
      const int idx = c->net_scroll + i;
      if (boxes_[i]) boxes_[i]->set_checked(idx >= 0 && idx < 100 && checks[idx] != 0);
    }
    if (c->net_count_cache != count || count == 0) c->net_count_cache = count;
  }
  Panel::draw(r, ox, oy);
}

// a tick 0x301..0x309 toggles the fish of that row (rows past the count stay
// unticked); the ticked row becomes the fish-data selection.
bool AquaSelectNetPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  const std::uint32_t id = src.control_id();
  if (id < 0x301 || id > 0x309) return false;
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (!c || !g) return true;
  const int idx = c->net_scroll + static_cast<int>(id - 0x301);
  if (idx < 0 || idx >= 100) return true;
  checks[idx] = checks[idx] == 0 ? 1 : 0;
  if (g->net_count() <= idx) checks[idx] = 0;
  c->net_sel = checks[idx] != 0 ? idx + 1 : 0;
  c->aqua_sel = 0;
  return true;
}

int AquaNetListBox::slot_of_row(int row) const {
  UiRoot* r = page_.ui_root();
  auto* c = r ? dynamic_cast<AquaControl*>(r->state_ui()) : nullptr;
  return c && c->game() ? net_slot_of(*c->game(), row) : -1;
}

// (cell callback): column 0 the fish name ("%s"), column 1 "%0.2fCm"; colour
// 0xFFE0DD75. The list's top row goes to the control.
void AquaNetListBox::draw(UiRenderer& r, int ox, int oy) {
  UiRoot* root = page_.ui_root();
  auto* c = root ? dynamic_cast<AquaControl*>(root->state_ui()) : nullptr;
  AquaGame* g = c ? c->game() : nullptr;
  std::vector<std::vector<std::wstring>> rows;
  if (g) {
    const int n = g->net_count();
    for (int i = 0; i < n; ++i) {
      const int s = net_slot_of(*g, i);
      if (s < 0) break;
      const AquaFishView f = g->net_fish(s);
      rows.push_back({wide(g->fish_name(f.fish_id)), wide(std::format("{:.2f}Cm", f.length_cm))});  // "%0.2fCm"
    }
  }
  if (c) set_top(c->net_scroll);
  draw_rows(r, ox, oy, rows, aqua::kRowColor);
}

// the clicked row becomes the fish-data selection, the aquarium slot
// selection goes.
void AquaNetListBox::on_lbutton_down(Point pt) {
  if (!enabled() || row_height() <= 0) return;
  const Rect sr = screen_rect();
  const int row = (pt.y - sr.top) / row_height();
  UiRoot* root = page_.ui_root();
  auto* c = root ? dynamic_cast<AquaControl*>(root->state_ui()) : nullptr;
  if (!c) return;
  const int idx = top() + row;
  if (row >= 0 && row < row_count() && slot_of_row(idx) >= 0) {
    set_selected(idx);
    c->net_sel = idx + 1;
    c->aqua_sel = 0;
  }
}

// ---------------------------------------------------------------- FLCAqua_Select_AquaFish

// the 20 frames, the digits 0x21..0x24, the buttons 0x31..0x37, the "%dCm" box
// 0x30. The ctor takes the tank's largest fish for.
void AquaSelectFishPanel::on_init() {
  frames_.fill(nullptr);
  walk(*this, [this](Control& k) {
    if (k.lib() == assets::mpd::Lib::MFrame) {
      const int n = hex_digits_as_decimal(k.control_id());
      if (n >= 1 && n <= 20) frames_[static_cast<std::size_t>(n - 1)] = &k;
    }
  });
  for (int i = 0; i < 4; ++i) digits_[i] = find_by_id(static_cast<std::uint32_t>(0x21 + i));
  for (int i = 0; i < 7; ++i) buttons_[i] = find_by_id(static_cast<std::uint32_t>(0x31 + i));
  max_text_ = find_by_id_as<EditBox>(0x30);
  selected = -1;
  if (AquaControl* c = ctl(); c && c->game()) {
    AquaGame& g = *c->game();
    const int li = g.list_index();
    if (li >= 0 && li < g.tank_count()) {
      const std::int32_t item = g.tank(li).tank_item;
      // the Basic Tank holds 30 cm (its ITEM stat b is 30 as well)
      c->max_length = item == 0xE0009 ? 0x1E : g.tank_item(item).max_length;
    }
  }
}

// the base frame draw, then every fish icon (64x32 at the frame + (5, 2);
// DIEFISH.TGA when freshness <= 0), the FishBG highlight on the selected frame at
// + (6, 5), the count digits ("01/10": capacity's units digit is always 0) and "%dCm".
void AquaSelectFishPanel::draw(UiRenderer& r, int ox, int oy) {
  if (!visible()) return;
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (c && g) {
    const int count = g->aqua_count();
    set_digit(digits_[0], count / 10);
    set_digit(digits_[1], count % 10);
    set_digit(digits_[2], (g->aqua_capacity() & 0xFF) / 10);
    set_digit(digits_[3], 0);
    if (max_text_) max_text_->set_text_cp949(std::format("{}Cm", c->max_length));  // "%dCm"
  }
  Panel::draw(r, ox, oy);  // (the panel's own image "1" is the file's 1x1 blank)
  if (!c || !g) return;
  const int cap = std::min(g->aqua_capacity(), aqua::kGridSlots);
  for (int s = 0; s < cap; ++s) {
    const AquaFishView f = g->aqua_fish(s);
    Control* fr = frames_[static_cast<std::size_t>(s)];
    if (f.empty() || !fr) continue;
    const render::Texture* t = f.freshness > 0.0f ? g->fish_icon(f.fish_id) : g->dead_fish_icon();
    if (!t || !t->valid()) continue;
    const Point p = fr->screen_pos();
    const Rect src{0, 0, std::min(t->width(), 64), std::min(t->height(), 32)};
    r.draw(*t, p.x + 5, p.y + 2, 0xFFFFFFFF, &src);
  }
  if (selected >= 0 && selected < aqua::kGridSlots && frames_[static_cast<std::size_t>(selected)]) {
    if (const render::Texture* t = g->common_texture(2); t && t->valid()) {
      const Point p = frames_[static_cast<std::size_t>(selected)]->screen_pos();
      const Rect src{0, 0, std::min(t->width(), 64), std::min(t->height(), 32)};
      r.draw(*t, p.x + 6, p.y + 5, 0xFFFFFFFF, &src);
    }
  }
}

// AquaMain (GoPage 1), AquaStatusReq for the selected aquarium, the 10-minute
// timer restarts.
void AquaSelectFishPanel::observe() {
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (!c || !g) return;
  c->leaving = true;
  ui()->popup_up() = 0;
  c->go_page(1);
  const int li = g->list_index();
  if (li >= 0 && li < g->tank_count()) g->send_aqua_status(g->tank(li).key);
  g->set_status_time(g->now_ms());
}

// the ticked keep-net fish into the first free aquarium slots, one ItemMoveReq
// {10, slot, 3, net slot} each; a fish longer than the tank allows -> box 0x4D; a full aquarium
// -> box 0x0C. With at least one move the ticks and selections clear and the UI waits for the
// replies (number of moves).
void AquaSelectFishPanel::put_checked() {
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (!c || !g || g->waiting() || !c->net_panel) return;
  auto* net = dynamic_cast<AquaSelectNetPanel*>(c->net_panel);
  if (!net) return;
  const int count = g->net_count();
  int aslot = 0, moves = 0, row = 0;
  for (int s = 0; s < aqua::kBagSlots && row < count; ++s) {
    const AquaFishView f = g->net_fish(s);
    if (f.empty()) continue;
    if (net->checks[static_cast<std::size_t>(row)] != 0) {
      if (g->aqua_capacity() <= g->aqua_count() + moves) {
        box(0x0C);
        break;
      }
      if (f.length_cm <= static_cast<float>(c->max_length)) {
        while (aslot < aqua::kBagSlots && !g->aqua_fish(aslot).empty()) ++aslot;
        g->send_item_move(10, aslot, 3, s, 1);
        ++aslot;
        ++moves;
      } else {
        box(0x4D);
      }
    }
    ++row;
  }
  if (moves != 0) {
    net->checks.fill(0);
    c->aqua_checks.fill(0);
    selected = -1;
    c->net_sel = c->aqua_sel = 0;
    g->set_waiting(true);
    g->set_pending(moves);
  }
}

// every keep-net fish that fits, in slot order.
void AquaSelectFishPanel::put_all() {
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (!c || !g || g->waiting()) return;
  int aslot = 0, moves = 0;
  const int net_cap = std::max(g->net_capacity(), 0);
  const int aqua_cap = std::min(g->aqua_capacity(), aqua::kBagSlots);
  for (int s = 0; s < net_cap && s < aqua::kBagSlots; ++s) {
    const AquaFishView f = g->net_fish(s);
    if (f.empty()) continue;
    if (static_cast<float>(c->max_length) < f.length_cm) {
      box(0x4D);  // "Fish greater than N Cm can not be put in this aquarium"
      continue;
    }
    while (aslot < aqua_cap && !g->aqua_fish(aslot).empty()) ++aslot;
    if (aqua_cap <= aslot) {
      box(0x0C);
      break;
    }
    g->send_item_move(10, aslot, 3, s, 1);
    ++moves;
    ++aslot;
  }
  if (moves == 0) return;
  if (auto* net = dynamic_cast<AquaSelectNetPanel*>(c->net_panel)) net->checks.fill(0);
  c->aqua_checks.fill(0);
  selected = -1;
  c->net_sel = c->aqua_sel = 0;
  g->set_waiting(true);
  g->set_pending(moves);
}

// the ticked (or every) living aquarium fish back to the keep-net.
void AquaSelectFishPanel::to_net(bool all) {
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (!c || !g || g->waiting()) return;
  int nslot = 0, moves = 0;
  const int cap = std::min(g->aqua_capacity(), aqua::kBagSlots);
  const int net_cap = g->net_capacity() & 0xFF;
  for (int s = 0; s < cap; ++s) {
    const AquaFishView f = g->aqua_fish(s);
    const bool ticked = s < aqua::kGridSlots && c->aqua_checks[static_cast<std::size_t>(s)] != 0;
    if (!((all && !f.empty()) || ticked)) continue;
    while (nslot < net_cap && !g->net_fish(nslot).empty()) ++nslot;
    if (f.freshness > 0.0f) {
      if (net_cap <= nslot) {
        box(0x0C);
        break;
      }
      g->send_item_move(3, nslot, 10, s, 1);
      ++nslot;
      ++moves;
    }
  }
  if (moves == 0) return;
  if (auto* net = dynamic_cast<AquaSelectNetPanel*>(c->net_panel)) net->checks.fill(0);
  c->aqua_checks.fill(0);
  selected = -1;
  c->net_sel = c->aqua_sel = 0;
  g->set_waiting(true);
  g->set_pending(moves);
}

bool AquaSelectFishPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (!c || !g) return true;
  if (src.lib() == assets::mpd::Lib::MFrame) {  // a grid frame (the MFrame interface query)
    const int n = hex_digits_as_decimal(src.control_id()) - 1;
    selected = (n >= 0 && n < aqua::kGridSlots && !g->aqua_fish(n).empty()) ? n : -1;
    c->net_sel = 0;
    c->aqua_sel = selected + 1;
    return true;
  }
  const std::uint32_t id = src.control_id();
  if ((id > 0x30 && id < 0x3A) || id == 0x40) ui()->broadcast(aqua::kSystemMenu, 1, 0, 0);
  switch (id) {
    case 0x31: case 0x32: case 0x33: case 0x38: case 0x40: g->sound(1); break;
    case 0x34: case 0x35: case 0x36: case 0x37: g->sound(4); break;
    default: break;
  }
  switch (id) {
    case 0x31: observe(); return true;                                   // Observe
    case 0x32: g->leave_to_char_select(g->list_index()); return true;    // EXIT
    case 0x33: c->system_menu(); return true;                            // MENU
    case 0x34: put_checked(); return true;                               // "Put into aquarium"
    case 0x35: to_net(false); return true;                               // "Put into net"
    case 0x36: put_all(); return true;                                   // "Put them all into aquarium"
    case 0x37: to_net(true); return true;                                // all into the net
    case 0x38:                                                           // Purchase
      c->leaving = true;
      ui()->popup_up() = 0;
      g->set_proc_mode(2);
      c->go_page(2);
      return true;
    case 0x39: box(0x43); return true;                                   // Sale: not available
    case 0x40:                                                           // Public room
      c->leaving = true;
      ui()->popup_up() = 0;
      c->go_page(3);
      g->send_aqua_ranking();
      return true;
    default: return false;
  }
}

// ---------------------------------------------------------------- FLCAqua_Select_AquaCheck

// ticks "41".."60" enabled, the "no light" frames 0x90..0x9A hidden; the last one
// applies the aquarium's capacity.
void AquaSelectCheckPanel::on_init() {
  checks_.fill(nullptr);
  nolight_.fill(nullptr);
  walk(*this, [this](Control& k) {
    if (auto* cb = dynamic_cast<CheckButton*>(&k)) {
      const int n = hex_digits_as_decimal(k.control_id()) - 41;
      if (n >= 0 && n < 20) {
        checks_[static_cast<std::size_t>(n)] = cb;
        cb->set_enabled(true);
      }
    } else if (k.control_id() >= 0x90 && k.control_id() <= 0x9A && k.lib() == assets::mpd::Lib::MStatic) {
      nolight_[k.control_id() - 0x90] = &k;
      k.set_visible(false);
    }
  });
  if (AquaGame* g = game()) set_capacity(g->aqua_capacity());
}

void AquaSelectCheckPanel::set_capacity(int cap) {
  if (cap != 10 && cap != 20) return;
  for (int i = 0; i < 10; ++i) {
    if (nolight_[i]) nolight_[i]->set_visible(cap == 10);
    if (checks_[10 + i]) checks_[10 + i]->set_visible(cap != 10);
  }
}

// each tick shows the control's flag.
void AquaSelectCheckPanel::draw(UiRenderer& r, int ox, int oy) {
  if (!visible()) return;
  if (AquaControl* c = ctl()) {
    for (int i = 0; i < 20; ++i) {
      if (checks_[i]) checks_[i]->set_checked(c->aqua_checks[static_cast<std::size_t>(i)] != 0);
    }
  }
  Panel::draw(r, ox, oy);
}

// a tick toggles the fish of its slot; a dead fish (freshness <= 0) is never
// ticked: it is selected and box 0x66 asks to throw it away (on OK).
bool AquaSelectCheckPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  auto* cb = dynamic_cast<CheckButton*>(&src);
  if (!cb) return false;
  const int n = hex_digits_as_decimal(src.control_id()) - 41;
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (!c || !g || n < 0 || n >= 20) return true;
  const AquaFishView f = g->aqua_fish(n);
  if (f.empty()) {
    c->aqua_checks[static_cast<std::size_t>(n)] = 0;
    return true;
  }
  int& flag = c->aqua_checks[static_cast<std::size_t>(n)];
  flag = flag == 0 ? 1 : 0;
  if (f.freshness <= 0.0f) {
    flag = 0;
    if (g->waiting()) return true;
    c->net_sel = 0;
    c->aqua_sel = n + 1;
    box(0x66, true);
  }
  return true;
}

// ---------------------------------------------------------------- FLCAqua_Select_Condition

// edit boxes 1..7, the status marks 0x11..0x14 hidden.
void AquaSelectConditionPanel::on_init() {
  for (int i = 0; i < 7; ++i) edits_[i] = find_by_id_as<EditBox>(static_cast<std::uint32_t>(i + 1));
  for (std::uint32_t id = 0x11; id <= 0x14; ++id) {
    if (Control* k = find_by_id(id)) k->set_visible(false);
  }
}

// the six condition numbers ("%d", control) and the title: the Basic
// aquarium (list entry 0) is STRINGDATA 13, the others "<name> <STRINGDATA 14>".
void AquaSelectConditionPanel::draw(UiRenderer& r, int ox, int oy) {
  AquaControl* c = ctl();
  AquaGame* g = game();
  UiRoot* root = ui();
  if (c && g && root) {
    for (int i = 0; i < 6; ++i) set_text(edits_[i + 1], std::format("{}", c->cond_values[static_cast<std::size_t>(i)]));
    const int li = g->list_index();
    if (li == 0) {
      set_text(edits_[0], root->string_text(13));
    } else if (li > 0 && li < g->tank_count()) {
      set_text(edits_[0], std::format("{} {}", g->tank(li).name_cp949, root->string_text(14)));  // "%s %s"
    }
  }
  Panel::draw(r, ox, oy);
}

// ---------------------------------------------------------------- FLCAqua_Select_AquaList

// the list box child at row 0.
void AquaSelectListPanel::on_init() {
  list = nullptr;
  for (auto& k : children()) {
    if (auto* l = dynamic_cast<AquaListBox*>(k.get())) list = l;
  }
  if (list) list->set_top(0);
}

// (cell callback): row 0 "Basic aquarium" (STRINGDATA 13), the others the
// aquarium's name; colour 0xFFE0DD75.
void AquaListBox::draw(UiRenderer& r, int ox, int oy) {
  UiRoot* root = page_.ui_root();
  auto* c = root ? dynamic_cast<AquaControl*>(root->state_ui()) : nullptr;
  AquaGame* g = c ? c->game() : nullptr;
  std::vector<std::vector<std::wstring>> rows;
  if (g && root) {
    for (int i = 0; i < g->tank_count(); ++i) {
      rows.push_back({wide(i == 0 ? std::string(root->string_text(13)) : g->tank(i).name_cp949)});
    }
  }
  draw_rows(r, ox, oy, rows, aqua::kRowColor);
}

// a row asks box 1000 ("Will you select ...") and remembers it.
void AquaListBox::on_lbutton_down(Point pt) {
  if (!enabled() || row_height() <= 0) return;
  const Rect sr = screen_rect();
  const int row = (pt.y - sr.top) / row_height();
  UiRoot* root = page_.ui_root();
  auto* c = root ? dynamic_cast<AquaControl*>(root->state_ui()) : nullptr;
  if (!c || !c->game()) return;
  const int idx = top() + row;
  if (row < 0 || row >= row_count() || idx >= c->game()->tank_count()) return;
  set_selected(idx);
  c->list_pick = idx;
  root->broadcast(aqua::kMsgTwo, 2, 1000, 0);
}

// ---------------------------------------------------------------- notices (Top panels)

// the notice text box, emptied (the server's notice line is not sent).
void AquaNoticePanel::on_init() {
  walk(*this, [](Control& k) {
    if (auto* e = dynamic_cast<EditBox*>(&k)) e->set_text(L"");
  });
}

}  // namespace fc::ui
