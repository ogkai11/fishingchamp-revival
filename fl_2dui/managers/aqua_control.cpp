#include "fl_2dui/managers/aqua_control.h"

#include <format>

#include "fl_2dui/aqua_game.h"
#include "fl_2dui/panels/aqua_panels.h"
#include "fl_2dui/ui_root.h"

namespace fc::ui {

namespace {
constexpr int kVkEscape = 0x1B;
}  // namespace

// ---------------------------------------------------------------- pages

bool AquaControl::load_into(const char* file, int slot, std::string& error) {
  Page* p = root_.load_page(file, slot, error);
  if (!p) {
    root_.logf(std::format("{} Load Failed!: {}", file, error));  // "%s Load Failed!!"
    return false;
  }
  return true;
}

// The page root's (hide every panel) + (OnInit of every panel): each "show the
// panels of a page" function starts with both.
static void reset_panels(Control* r) {
  if (!r) return;
  frame_root::hide_all(*r);
  frame_root::init_all(*r);
}

Control* AquaControl::root_of_current() const { return cur_ ? cur_->root() : nullptr; }

void AquaControl::show_hide(int a, int x, int y, std::uint32_t tag) {
  Control* r = root_of_current();
  if (!r) return;
  if (a == 1) frame_root::hide(*r, tag);
  else if (a == 2) frame_root::show_at(*r, tag, {x, y});
}

// AquaSelect.mpd in slot 3, the select panels, AquaBG, the common page's panels
// hidden, DIEFISH.TGA (the host loads it: AquaGame::dead_fish_icon).
bool AquaControl::init(std::string& error) {
  root_.box_mode() = 0;
  cur_slot_ = 3;
  if (!load_into("AquaSelect.mpd", 3, error)) return false;
  cur_ = root_.page(3);
  show_select_panels();
  root_.logf("AquaSelect.mpd Load OK!!");  // "%s Load OK!!"
  root_.bg().release();
  std::string e;
  if (root_.bg().load(aqua::kAquaBg, e)) root_.bg().message(aqua::kAquaBg, 2, 0, 0);
  if (Page* common = root_.common().page(); common && common->root()) frame_root::hide_all(*common->root());
  return true;
}

// slot 3 (AquaSelect), the slot-1 page, the background.
void AquaControl::release() {
  for (int slot : {3, 1, 4}) {
    if (root_.page(slot)) {
      root_.release_page(slot);
      root_.logf(slot == 3 ? "AquaSelect.mpd Release" : "Aqua page Release");
    }
  }
  cur_ = prev_ = select_ = nullptr;
  cur_slot_ = prev_slot_ = select_slot_ = 0;
  root_.bg().release();
}

// only the page at +4 draws.
void AquaControl::render(UiRenderer& r) {
  if (cur_) cur_->draw(r);
}

void AquaControl::update(float dt) {
  if (cur_) cur_->update(dt);
}

std::vector<Page*> AquaControl::pages() const { return {cur_}; }

// no input while a shop machine animates; Escape released
// opens the system menu unless a page switch is under way. The app delivers key downs.
bool AquaControl::input(const UiInput& in) {
  if (anim_upgrade != 0 || anim_buy != 0 || anim_box != 0) return false;
  if (!cur_) return false;
  if (in.kind == UiInput::Kind::KeyDown && in.vk == kVkEscape) {
    if (!leaving) system_menu();
    return true;
  }
  return dispatch(cur_, in);
}

void AquaControl::show_select_panels() {
  if (!root_of_current()) return;
  reset_panels(root_of_current());
  for (std::uint32_t t : {aqua::kSelectState, aqua::kSelectNet, aqua::kSelectFish, aqua::kSelectCondition,
                          aqua::kSelectCheck, aqua::kSelectList}) {
    message(t, 2, 0, 0);
  }
}

void AquaControl::show_main_panels() {
  if (Control* r = root_of_current()) {
    reset_panels(r);
    message(aqua::kMainLower, 2, 0, 0);
    message(aqua::kMainFunctional, 2, 0, 0);
  }
  if (game_) game_->set_proc_mode(6);
}

void AquaControl::show_shop_panels() {
  if (Control* r = root_of_current()) {
    reset_panels(r);
    for (std::uint32_t t : {aqua::kShopLower, aqua::kShopBuy, aqua::kShopUpgrade, aqua::kShopState, aqua::kShopPurse,
                            aqua::kShopBox1}) {
      message(t, 2, 0, 0);
    }
  }
}

void AquaControl::show_exhibit_panels() {
  if (Control* r = root_of_current()) {
    reset_panels(r);
    for (std::uint32_t t : {aqua::kExhibitTop, aqua::kFavourites, aqua::kLatest, aqua::kUnity, aqua::kWeek}) {
      message(t, 2, 0, 0);
    }
  }
  if (game_) game_->set_proc_mode(4);
}

// the page underneath (+8) goes (unless it is the parked select page),
// then the page. The original loads every page into slot 1 and keeps
// the one it replaces alive; here a page opened from a slot-1 page (the visited aquarium's tank
// view over the public room) uses slot 4 (A-L1C-03).
bool AquaControl::go_page(int n) {
  if (prev_ && prev_ != select_ && prev_slot_ != 3) {
    root_.release_page(prev_slot_);
    root_.logf("Aqua page Release");  // "%s Release"
  }
  prev_ = nullptr;
  prev_slot_ = 0;
  root_.box_mode() = 0;
  std::string err;
  const char* file = n == 1 ? "AquaMain.mpd" : n == 2 ? "AquaShop.mpd" : n == 3 ? "AquaExhibit.mpd" : nullptr;
  if (!file) return true;
  const int slot = cur_slot_ == 1 ? 4 : 1;
  Page* old = cur_;
  const int old_slot = cur_slot_;
  if (!load_into(file, slot, err)) {
    // "Go AquaMain Failed!!" / "Go GoAquaExhibit Failed!!"
    root_.logf(n == 1 ? "Go AquaMain Failed!!" : n == 3 ? "Go GoAquaExhibit Failed!!" : "Go AquaShop Failed!!");
    return false;
  }
  if (n == 3) {  // the select page parks
    select_ = old;
    select_slot_ = old_slot;
  } else {
    prev_ = old;
    prev_slot_ = old_slot;
  }
  cur_ = root_.page(slot);
  cur_slot_ = slot;
  switch (n) {
    case 1:
      show_main_panels();
      root_.logf("Go AquaMain OK!!");
      break;
    case 2:
      show_shop_panels();
      root_.logf("AquaShop.mpd Load OK!!");
      break;
    case 3:
      // the player's aquarium bag is saved and cleared; the visited
      // aquarium fills it (AquaViewReply).
      if (game_) {
        game_->save_aqua_bag();
        game_->clear_aqua_bag();
        game_->set_exhibit(1);
      }
      show_exhibit_panels();
      root_.logf("Go GoAquaExhibit OK!!");
      break;
    default: break;
  }
  return true;
}

// the page underneath comes back. Leaving the public room (from = 2) its
// page (and a visited aquarium's tank view) go, the select page and the player's bag return.
void AquaControl::back(int from) {
  if (from == 2 || (prev_ == nullptr && select_ != nullptr)) {
    for (int slot : {cur_slot_, prev_slot_}) {
      if (slot == 1 || slot == 4) {
        root_.release_page(slot);
        root_.logf("AquaExhibit.mpd Release");
      }
    }
    cur_ = select_;
    cur_slot_ = select_slot_;
    prev_ = select_ = nullptr;
    prev_slot_ = select_slot_ = 0;
    if (game_) {
      game_->restore_aqua_bag();
      game_->set_exhibit(0);
    }
  } else {
    std::swap(cur_, prev_);
    std::swap(cur_slot_, prev_slot_);
  }
  leaving = false;
  if (!cur_) {
    root_.logf("Go AquaSelect Failed!!");
    return;
  }
  if (select_ != nullptr && cur_ != select_) {  // back from a visited aquarium: the public room
    show_exhibit_panels();
    return;
  }
  show_select_panels();
  root_.logf("Go AquaSelect OK!!");
  if (game_) game_->set_proc_mode(1);
}

void AquaControl::system_menu() {
  if (root_.popup_up() != 0) {
    root_.popup_up() = 0;
    return;
  }
  if (root_.box_mode() != 0) {
    root_.broadcast(aqua::kSystemMenu, 1, 0, 0);
    return;
  }
  root_.set_exit_pos(aqua::kSystemMenu, {0x20, 0x131});
  root_.broadcast(aqua::kSystemMenu, 2, 0, 0);
}

// ---------------------------------------------------------------- messages

bool AquaControl::message(std::uint32_t msg, int a, int b, int c) {
  (void)b;
  (void)c;
  switch (msg) {
    // (AquaSelect)
    case aqua::kSelectState: show_hide(a, 0x28, 0x44, msg); return true;
    case aqua::kSelectNet: show_hide(a, 0x3D, 0x19F, msg); return true;
    case aqua::kSelectFish: show_hide(a, 0x1AF, 0x1A2, msg); return true;
    case aqua::kSelectTop: show_hide(a, 0x14C, 0x17, msg); return true;
    case aqua::kSelectCondition: show_hide(a, 0x193, 0x44, msg); return true;
    case aqua::kSelectCheck: show_hide(a, 0x1AF, 0x1A2, msg); return true;
    case aqua::kSelectList: {
      Control* r = root_of_current();
      if (!r) return true;
      if (a == 1) {
        frame_root::hide(*r, msg);
        return true;
      }
      if (a == 2) {
        frame_root::show_at(*r, msg, {0x2DC, 0x5C});
        // the list box takes the number of my aquariums (with)
        on_list_changed();
      }
      return true;
    }
    // (AquaMain)
    case aqua::kMainTop: show_hide(a, 0x14C, 0x17, msg); return true;
    case aqua::kMainLower:
      lower_shown = a == 2;
      show_hide(a, 0, 0x2D0, msg);
      return true;
    case aqua::kMainCondAqua: show_hide(a, 0x2A9, 0x28, msg); return true;
    case aqua::kMainCondFish: show_hide(a, 0x2A9, 0x86, msg); return true;
    case aqua::kMainFunctional: show_hide(a, 0x15, 0x1E, msg); return true;
    case aqua::kMainFeed: show_hide(a, 6, 0x24A, msg); return true;
    // (AquaShop)
    case aqua::kShopBox1: show_hide(a, 0x8E, 0x27A, msg); return true;
    case aqua::kShopPurse: show_hide(a, 0x22C, 0x1BC, msg); return true;
    case aqua::kShopState: show_hide(a, 0x2AC, 0x1BA, msg); return true;
    case aqua::kShopBuy: show_hide(a, 0x5A, 0xC1, msg); return true;
    case aqua::kShopUpgrade: show_hide(a, 0x13C, 0xC1, msg); return true;
    case aqua::kShopLower: show_hide(a, 0x276, 0x2CD, msg); return true;
    case aqua::kShopTop: show_hide(a, 0x152, 0x1C, msg); return true;
    // (AquaExhibit)
    case aqua::kExhibitTop: show_hide(a, 0x37, 0x50, msg); return true;
    case aqua::kFavourites: show_hide(a, 0x1AC, 0x1AA, msg); return true;
    case aqua::kLatest: show_hide(a, 0x42, 0x1AA, msg); return true;
    case aqua::kUnity: show_hide(a, 0x42, 0x99, msg); return true;
    case aqua::kWeek: show_hide(a, 0x1AC, 0x99, msg); return true;
    default: return true;
  }
}

void AquaControl::on_list_changed() {
  if (!cur_) return;
  if (auto* p = dynamic_cast<AquaSelectListPanel*>(cur_->find_panel(aqua::kSelectList)); p && p->list) {
    p->list->clear();
    const int n = game_ ? game_->tank_count() : 0;
    for (int i = 0; i < n; ++i) p->list->add_row({L""});  // rows are drawn
  }
}

// ---------------------------------------------------------------- handler refreshes

void AquaControl::on_status_reply() {
  refresh_status();
  show_status_page(game_ ? game_->page() : 0);
}

void AquaControl::on_feed_reply() {
  status_check(6);
  if (game_ && game_->page() != 6) show_status_page(game_->page());
}

void AquaControl::on_water_reply() {
  status_check(2);
  if (game_ && game_->page() != 2) show_status_page(game_->page());
}

void AquaControl::on_upgrade_reply() {
  // the upgraded tank's next item becomes the shop's preview.
  if (!cur_) return;
  if (auto* p = dynamic_cast<AquaShopStatePanel*>(cur_->find_panel(aqua::kShopState))) p->source = upgrade_index;
}

// ---------------------------------------------------------------- status pages

void AquaControl::show_status_page(int page) {
  fish_status.fill(0);  // 10 dwords
  if (game_) game_->set_page(page);
  if (page != 0) status_check(page);
}

void AquaControl::refresh_status() {
  for (int p = 1; p <= 8; ++p) status_check(p);  // the table
}

void AquaControl::toggle_status_page(int page) {
  if (!game_) return;
  if (page == game_->page()) {
    game_->set_page(0);
    return;
  }
  game_->set_page(page);
  status_check(page);
}

// The eight checks table of the ctor
// Each fills (per fish: a status icon number or
// 100 = none) and one of the flags; a page whose check finds nothing closes.
void AquaControl::status_check(int page) {
  if (!game_) return;
  AquaGame& g = *game_;
  const int tank_item = g.list_index() >= 0 && g.list_index() < g.tank_count() ? g.tank(g.list_index()).tank_item : 0;
  auto close_if = [&](int p) {
    if (g.page() == p) g.set_page(0);
  };
  // the filled aquarium slots in order (the `for ` walks)
  std::vector<int> filled;
  for (int s = 0; s < aqua::kBagSlots && static_cast<int>(filled.size()) < g.aqua_count(); ++s) {
    if (!g.aqua_fish(s).empty()) filled.push_back(s);
  }
  switch (page) {
    case 1: {  // crowding (the fish count against the capacity)
      const int cap = g.aqua_capacity();
      if (cap - cap / 10 <= g.aqua_count()) {
        for (int i = 0; i < aqua::kGridSlots; ++i) fish_status[i] = g.aqua_fish(i).freshness <= 0 ? 100 : 5;
        status_on[0] = 1;
        return;
      }
      status_on[0] = 0;
      close_if(1);
      return;
    }
    case 2: {  // water (pollution band against the fish's FISH tolerance)
      const float w = g.list_index() >= 0 && g.list_index() < g.tank_count() ? g.tank(g.list_index()).water : 0.0f;
      unsigned band = 0;
      if (w <= 20.0f) band = 1;
      else if (w >= 21.0f && w <= 40.0f) band = 2;
      else if (w >= 41.0f && w <= 70.0f) band = 3;
      else if (w >= 71.0f && w <= 100.0f) band = 4;
      int hits = 0;
      for (std::size_t i = 0; i < filled.size() && i < fish_status.size(); ++i) {
        const AquaFishView f = g.aqua_fish(filled[i]);
        const unsigned tol = static_cast<unsigned>(g.fish_f5112(f.fish_id));
        if (f.freshness <= 0.0f || band <= tol) {
          fish_status[i] = 100;
        } else {
          ++hits;
          const unsigned d = band - tol;
          fish_status[i] = static_cast<std::int16_t>(d == 1 ? 7 : d == 2 ? 8 : 9);
        }
      }
      status_on[1] = hits != 0;
      if (hits == 0) close_if(2);
      return;
    }
    case 3:    // temperature (Basic Tank .. Waterweed 9)
    case 4: {  // oxygen (Basic Tank .. Waterweed 7)
      const int span = page == 3 ? 9 : 7;
      const unsigned rel = static_cast<unsigned>(tank_item - 0xE0009);
      for (int i = 0; i < aqua::kGridSlots; ++i) {
        fish_status[i] = (g.aqua_fish(i).freshness <= 0.0f || rel > static_cast<unsigned>(span))
                             ? std::int16_t{100}
                             : std::int16_t(page == 3 ? 10 : 6);
      }
      status_on[page - 1] = rel < static_cast<unsigned>(span + 1);
      return;
    }
    case 5: {  // fish longer than the tank allows
      int hits = 0;
      for (int i = 0; i < g.aqua_capacity() && i < aqua::kGridSlots; ++i) {
        const AquaFishView f = g.aqua_fish(i);
        if (f.empty() || f.freshness <= 0.0f || f.length_cm < static_cast<float>(max_length)) {
          fish_status[i] = 100;
        } else {
          fish_status[i] = 0xC;
          ++hits;
        }
      }
      status_on[4] = hits != 0;
      if (hits == 0) close_if(5);
      return;
    }
    case 6: {  // hunger (food 0 = 2, 1..50 = 0, 51..90 = 3, 90..100 = 1)
      int hits = 0;
      for (std::size_t i = 0; i < filled.size() && i < fish_status.size(); ++i) {
        const AquaFishView f = g.aqua_fish(filled[i]);
        if (f.freshness > 0.0f) {
          if (f.food == 0.0f) {
            fish_status[i] = 2;
            ++hits;
          } else if (f.food >= 1.0f && f.food <= 50.0f) {
            fish_status[i] = 0;
          } else if (f.food >= 51.0f && f.food <= 90.0f) {
            fish_status[i] = 3;
          } else if (f.food >= 90.0f && f.food <= 100.0f) {
            fish_status[i] = 1;
            ++hits;
          }
        } else {
          fish_status[i] = 100;
        }
      }
      status_on[5] = hits != 0;
      if (hits == 0) close_if(6);
      return;
    }
    case 7: {  // diet (FISH: 1 carnivore, 2 herbivore); both kinds = conflict
      has_carnivore = has_herbivore = 0;
      for (std::size_t i = 0; i < filled.size() && i < fish_status.size(); ++i) {
        const AquaFishView f = g.aqua_fish(filled[i]);
        if (f.freshness > 0.0f) {
          const int d = g.fish_f5111(f.fish_id);
          if (d == 1) {
            has_carnivore = 1;
            fish_status[i] = 0xD;
          } else if (d == 2) {
            has_herbivore = 1;
            fish_status[i] = 0xB;
          }
        } else {
          fish_status[i] = 100;
        }
      }
      status_on[6] = has_carnivore != 0 && has_herbivore != 0;
      if (!status_on[6]) close_if(7);
      return;
    }
    case 8: {  // disease (>= 70)
      int hits = 0;
      for (int i = 0; i < g.aqua_capacity() && i < aqua::kGridSlots; ++i) {
        const AquaFishView f = g.aqua_fish(i);
        if (f.empty() || f.freshness <= 0.0f || f.f1c < 70.0f) {
          fish_status[i] = 100;
        } else {
          ++hits;
          fish_status[i] = 4;
        }
      }
      status_on[7] = hits != 0;
      if (hits == 0) close_if(8);
      return;
    }
    default: return;
  }
}

}  // namespace fc::ui
