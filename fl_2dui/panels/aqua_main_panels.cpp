// AquaMain.mpd: the bars over the 3D tank view (proc mode 6). Class/address table: aqua_panels.h.
#include <algorithm>
#include <format>

#include "fl_2dui/aqua_game.h"
#include "fl_2dui/managers/aqua_control.h"
#include "fl_2dui/panels/aqua_panels.h"
#include "fl_2dui/ui_root.h"

namespace fc::ui {

// ---------------------------------------------------------------- FLCAqua_Main_Lower

// the camera picture (id 1, frame 0), the camera text (id 2), the buttons
// 0x11..0x19, the REC button 0x21 and its gauge 0x22 (value 0).
void AquaMainLowerPanel::on_init() {
  see_ = find_by_id(1);
  if (see_) see_->set_frame(0);
  camera_text_ = find_by_id_as<EditBox>(2);
  if (camera_text_) camera_text_->set_text(L"");
  if (auto* p = find_by_id_as<ProgressBar>(0x22)) p->set_value(0);
  // The view arrows around the camera picture (0x11 / 0x12) and the fish-condition button (0x18)
  // are not on the original's bar (oracle_aquarium_tank.png; A-L1C-07): hidden.
  for (std::uint32_t id : {0x11u, 0x12u, 0x18u}) {
    if (Control* k = find_by_id(id)) k->set_visible(false);
  }
  camera = 0;
  feed_open_ = false;
}

// "<STRINGDATA 18> <n>" for the preset cameras ("Camera 1"); a camera that
// follows a fish shows "<fish> <length>Cm" instead (not reachable without picking).
void AquaMainLowerPanel::draw(UiRenderer& r, int ox, int oy) {
  if (UiRoot* root = ui(); root && camera_text_) {
    camera_text_->set_text_cp949(std::format("{} {}", root->string_text(18), camera + 1));  // "%s %d"
  }
  Panel::draw(r, ox, oy);
}

// the previous / next camera preset, wrapping on the control's.
void AquaMainLowerPanel::camera_step(int d) {
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (!c || !g) return;
  const int n = std::max<int>(1, g->camera_count());
  camera += d;
  if (g->aqua_count() == 0) camera = 0;
  if (camera < 0) camera = n - 1;
  if (camera >= n) camera = 0;
  if (see_) see_->set_frame(std::min(camera, 2));
  g->set_camera(camera);
}

bool AquaMainLowerPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (!c || !g) return true;
  const std::uint32_t id = src.control_id();
  if ((id > 0x15 && id < 0x18) || id == 0x21) g->sound(2);
  switch (id) {
    case 0x11: camera_step(-1); return true;
    case 0x12: camera_step(+1); return true;
    case 0x13:
    case 0x14: camera_step(id == 0x13 ? -1 : +1); return true;  // the detail views (A-L1C-07)
    case 0x15:                                // EXIT: back to the select page
      c->back(1);
      return true;
    case 0x16:  // change the water: 100 ping at least, then box 0x67 (1000 ping, OK)
      if (g->gold() < 100) box(0x0A);
      else if (!g->waiting()) box(0x67, true);
      return true;
    case 0x17:  // the feeding panel on/off
      feed_open_ = !feed_open_;
      ui()->broadcast(aqua::kMainFeed, feed_open_ ? 2 : 1, 0, 0);
      return true;
    case 0x21:  // REC: AVI capture (LeAviVFW) is dropped (PLAN L1)
      if (UiRoot* root = ui()) root->logf("Aquarium REC: AVI capture is not part of the rewrite");
      return true;
    default: return false;
  }
}

// ---------------------------------------------------------------- FLCAqua_Main_Feed

// the prices "<5|5|10><STRINGDATA 23>" in the boxes 1..3; amounts 4..6.
void AquaMainFeedPanel::on_init() {
  for (int i = 0; i < 6; ++i) edits_[i] = find_by_id_as<EditBox>(static_cast<std::uint32_t>(i + 1));
  UiRoot* root = ui();
  for (int i = 0; i < 3; ++i) {
    if (edits_[i] && root) edits_[i]->set_text_cp949(std::format("{}{}", i == 2 ? 10 : 5, root->string_text(0x17)));
  }
}

// the amounts are shown only for the diets the aquarium holds (control
// carnivores, herbivores; mixed food for either); the others read 0.
void AquaMainFeedPanel::draw(UiRenderer& r, int ox, int oy) {
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (c && g) {
    auto show = [&](int i, bool on) {
      if (!on) g->set_feed(i, 0);
      if (edits_[3 + i]) edits_[3 + i]->set_text_cp949(on ? std::format("{}", g->feed(i)) : std::string());
    };
    show(0, c->has_carnivore != 0);
    show(1, c->has_herbivore != 0);
    show(2, c->has_carnivore != 0 || c->has_herbivore != 0);
  }
  Panel::draw(r, ox, oy);
}

// 0x11..0x16 lower/raise the three amounts (0..20); 0x17 OK: the price
// (a + b + 2c) * 5 -> box 0x0A when the ping is short, else box 0x3E9 (OK -> AquaFeedReq).
bool AquaMainFeedPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  AquaControl* c = ctl();
  AquaGame* g = game();
  if (!c || !g) return true;
  const std::uint32_t id = src.control_id();
  if (id >= 0x11 && id <= 0x16) {
    const int i = static_cast<int>(id - 0x11) / 2;
    const int v = g->feed(i) + ((id - 0x11) % 2 == 0 ? -1 : +1);
    g->set_feed(i, std::clamp(v, 0, 20));
    return true;
  }
  if (id != 0x17) return false;
  if (g->waiting()) return true;
  c->feed_cost = (g->feed(1) + g->feed(2) * 2 + g->feed(0)) * 5;
  if (c->feed_cost == 0) return true;
  if (g->gold() < c->feed_cost) box(0x0A);
  else box(0x3E9, true);
  return true;
}

// ---------------------------------------------------------------- FLCAqua_Main_Functional

// buttons 1..4, the edit boxes 5..9 emptied, the labels 0x11..0x13.
void AquaMainFunctionalPanel::on_init() {
  for (int i = 0; i < 4; ++i) buttons_[i] = find_by_id(static_cast<std::uint32_t>(i + 1));
  for (int i = 0; i < 5; ++i) {
    edits_[i] = find_by_id_as<EditBox>(static_cast<std::uint32_t>(i + 5));
    if (edits_[i]) edits_[i]->set_text(L"");
  }
  for (int i = 0; i < 2; ++i) statics_[i] = find_by_id(static_cast<std::uint32_t>(0x11 + i));
}

// the size axes ("%0.2fm" of the tank height, depth, width: 0.64m / 1.20m /
// 3.00m for AQ_ST01), then the visited aquarium's address and recommendation count with their
// labels and the favourite / recommend buttons; in the player's own aquarium no address,
// those are hidden (A-L1C-03).
void AquaMainFunctionalPanel::draw(UiRenderer& r, int ox, int oy) {
  AquaGame* g = game();
  auto set = [](EditBox* e, const std::string& s) {
    if (e) e->set_text_cp949(s);
  };
  set(edits_[0], std::format("{:.2f}m", size_z));  // "%0.2fm"
  set(edits_[1], std::format("{:.2f}m", size_y));
  set(edits_[2], std::format("{:.2f}m", size_x));
  const bool visiting = g && g->exhibit() != 0;
  for (int i = 0; i < 2; ++i) {
    if (buttons_[i]) buttons_[i]->set_visible(visiting);
    if (statics_[i]) statics_[i]->set_visible(visiting);
    if (edits_[3 + i]) edits_[3 + i]->set_visible(visiting);
  }
  if (visiting) {
    // the address "<aquarium>@<owner>" (STRINGDATA 15's shape) of the visited aquarium, found in
    // the lists it was picked from, and its recommendation count
    std::string address = std::format("{}", g->viewed_key());
    for (int i = 0; i < g->ranking_count(); ++i) {
      const AquaTankView t = g->ranking(i);
      if (t.key == g->viewed_key()) address = std::format("{}@{}", t.name_cp949, t.owner_cp949);
    }
    for (int i = 0; i < g->favourite_count(); ++i) {
      const AquaTankView t = g->favourite(i);
      if (t.key == g->viewed_key()) address = std::format("{}@{}", t.name_cp949, t.owner_cp949);
    }
    set(edits_[3], address);
    set(edits_[4], std::format("{}", g->viewed_recommends()));
  }
  Panel::draw(r, ox, oy);
}

// 1 favourite (box 99), 2 recommend (box 0x65), 3 / 4 open the aquarium / fish
// status windows (their button hides).
bool AquaMainFunctionalPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  AquaGame* g = game();
  if (!g) return true;
  const std::uint32_t id = src.control_id();
  if (id >= 1 && id <= 4) g->sound(2);
  switch (id) {
    case 1:
      if (!g->waiting()) box(99, true);
      return true;
    case 2:
      if (!g->waiting()) box(0x65, true);
      return true;
    case 3:
      if (buttons_[2]) buttons_[2]->set_visible(false);
      ui()->broadcast(aqua::kMainCondAqua, 2, 0, 0);
      return true;
    case 4:
      if (buttons_[3]) buttons_[3]->set_visible(false);
      ui()->broadcast(aqua::kMainCondFish, 2, 0, 0);
      return true;
    default: return false;
  }
}

// ---------------------------------------------------------------- condition windows

// the status buttons start disabled (state "Disable" is their dim
// picture); the draw lights the ones whose check found something.
void AquaMainConditionPanel::on_init() {
  for (std::uint32_t id = 2; id <= 6; ++id) {
    if (auto* b = find_by_id_as<Button>(id)) b->set_enabled(false);
  }
}

void AquaMainConditionPanel::draw(UiRenderer& r, int ox, int oy) {
  if (AquaControl* c = ctl()) {
    // aquarium: 2 crowding (page 1), 3 water (2), 4 temperature (3), 5 oxygen (4)
    // fish:     2 space (5), 3 hunger (6), 4 diet (7), 5 disease (8), 6 death
    const bool aqua_window = tag() == aqua::kMainCondAqua;
    static constexpr int kAquaPages[5] = {1, 2, 3, 4, 0};
    static constexpr int kFishPages[5] = {5, 6, 7, 8, 0};
    for (int i = 0; i < 5; ++i) {
      const int page = aqua_window ? kAquaPages[i] : kFishPages[i];
      if (auto* b = find_by_id_as<Button>(static_cast<std::uint32_t>(i + 2))) {
        bool on = page != 0 && c->status_on[static_cast<std::size_t>(page - 1)] != 0;
        if (!aqua_window && i == 4 && c->game()) on = false;  // death: set by the scene load
        b->set_enabled(on);
      }
    }
  }
  Panel::draw(r, ox, oy);
}

// 1 closes the window (the Functional button comes back), 2..5 open the
// status page of that check.
bool AquaMainConditionPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  AquaControl* c = ctl();
  if (!c) return true;
  const std::uint32_t id = src.control_id();
  const bool aqua_window = tag() == aqua::kMainCondAqua;
  if (id == 1) {
    ui()->broadcast(tag(), 1, 0, 0);
    if (Page* p = c->current()) {
      if (Panel* f = p->find_panel(aqua::kMainFunctional)) {
        if (Control* b = f->find_by_id(aqua_window ? 3 : 4)) b->set_visible(true);
      }
    }
    return true;
  }
  if (id >= 2 && id <= 5) {
    c->toggle_status_page(static_cast<int>(id - 1) + (aqua_window ? 0 : 4));
    return true;
  }
  return false;
}

}  // namespace fc::ui
