#include "fl_2dui/panels/system_menu.h"
#include "fl_2dui/panels/tmt_panels.h"

#include "fl_2dui/front_game.h"
#include "fl_2dui/managers/managers.h"
#include "fl_2dui/panels/options_panel.h"
#include "fl_2dui/ui_root.h"

namespace fc::ui {

namespace {
constexpr std::uint32_t kMsgBoxTwo = 0x2089100;

int app_state_of(const UiRoot& root) {
  const FrontGame* g = root.game();
  return g ? g->app_state() : 0;
}

// [0x37] != 0 -> +200: the background page goes.
void release_background(UiRoot& root) {
  if (root.bg().loaded()) root.bg().release();
}
}  // namespace

// ---------------------------------------------------------------- FlCMapSystemMenu

// buttons 1..6 enabled, then per FLApp
//   2 -> 1 and 2 disabled, then (falls through) 3 disabled;  3 -> 3 disabled;  4 -> 3 disabled.
// A disabled button shows its "Disable" picture (a 1x1 blank in common.mpd) and takes no click.
void MapSystemMenuPanel::on_show() {
  for (std::uint32_t id = 1; id <= 6; ++id) {
    if (Control* c = find_by_id(id)) c->set_enabled(true);
  }
  const UiRoot* r = ui();
  const int state = r ? app_state_of(*r) : 0;
  auto off = [this](std::uint32_t id) {
    if (Control* c = find_by_id(id)) c->set_enabled(false);
  };
  switch (state) {
    case 2:
      off(1);
      off(2);
      off(3);
      break;
    case 3:
    case 4:
      off(3);
      break;
    default:
      break;
  }
}

bool MapSystemMenuPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  UiRoot* r = ui();
  if (!r) return false;
  const std::uint32_t id = src.control_id();
  if (id < 1 || id > 6) return false;
  r->broadcast(kMapSystemMenuTag, 1, 0, 0);
  if (FrontGame* g = r->game()) g->ui_sound(1);
  switch (id) {
    case 1: system_map_select(*r); break;
    case 2: system_aquarium(*r); break;
    case 3: system_char_select(*r); break;
    case 4: system_options(*r); break;
    case 5: system_game_exit(*r); break;
    default: break;                         // 6: the X only closes
  }
  return true;
}

// ---------------------------------------------------------------- the shared actions

// nothing in state 2; else the background goes, the game side (club resets in
// state 7, CheckOutReq) and every common.mpd panel hidden. The way
// back to Map Select is CheckOutReply -> login reconnect -> CheckInReply -> state 2.
void system_map_select(UiRoot& root) {
  if (app_state_of(root) == 2) return;
  if (app_state_of(root) == 7) tmt::zone_leave_reset();  // L4c (A-FIX2-10)
  release_background(root);
  if (FrontGame* g = root.game()) g->leave_to_map_select();
  root.broadcast(0, 0xfe, 0, 0);
}

// only in states 7 and 4.
void system_aquarium(UiRoot& root) {
  const int state = app_state_of(root);
  if (state != 7 && state != 4) return;
  if (state == 7) tmt::zone_leave_reset();  // L4c (A-FIX2-10)
  release_background(root);
  FrontGame* g = root.game();
  if (g) g->leave_to_aquarium();
  if (state == 7) root.broadcast(0, 0xfe, 0, 0);
}

// nothing in state 4.
void system_char_select(UiRoot& root) {
  if (app_state_of(root) == 4) return;
  if (app_state_of(root) == 7) tmt::zone_leave_reset();  // L4c (A-FIX2-10)
  release_background(root);
  if (FrontGame* g = root.game()) g->leave_to_char_select();
  root.broadcast(0, 0xfe, 0, 0);
}

// (the options page FLCSoundOption, L9).
void system_options(UiRoot& root) { open_options(root); }

// "Do you wish to end Fishing Champ?" (OK: logout, state 8).
void system_game_exit(UiRoot& root) { root.broadcast(kMsgBoxTwo, 2, 0x37, 0); }

void register_system_menu_panels() {
  static bool done = false;
  if (done) return;
  done = true;
  register_panel(kMapSystemMenuTag, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<MapSystemMenuPanel>(p, n);
  });
}

}  // namespace fc::ui
