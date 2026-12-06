// G4c on the REAL install (label "assets"): dragging FlCCorkWindowFrame (GameInUI.mpd, tag
// 0x2082130; MFrame flags 5 = visible | movable) through the page's mouse routing, the clamp of
// the drop (fl_2dui/fight/fight_panels.*).
#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "fl_2dui/fight/fight_panels.h"
#include "fl_2dui/mpd_binder.h"

using namespace fc;
using namespace fc::ui;
namespace F = fc::ui::fight;

TEST_CASE("assets.g4c_cork_frame_drag", "[assets]") {
  assets::Vfs vfs;
  const auto game = config::resolve_game_dir(std::nullopt, paths::exe_dir());
  std::string err;
  REQUIRE(vfs.mount(game.path, err));
  F::register_fight_panels();
  std::unique_ptr<Page> page = Page::load(vfs, "GameInUI.mpd", UiServices{}, err);
  REQUIRE(page);
  auto* f = dynamic_cast<F::CorkWindowFramePanel*>(page->find_panel(F::kCorkFrame));
  REQUIRE(f != nullptr);
  CHECK(f->has_flag(F::CorkWindowFramePanel::kMovable));  // MPD flags 5
  F::CorkWindowFramePanel::saved_pos() = {F::kCorkFrameX, F::kCorkFrameY};
  REQUIRE(frame_root::show_at(*page->root(), F::kCorkFrame, F::CorkWindowFramePanel::saved_pos()) == f);
  CHECK(f->pos().x == 0x2E0);
  CHECK(f->pos().y == 0x70);
  std::vector<Point> drops;
  f->on_moved = [&drops](Point p) { drops.push_back(p); };

  // Grab the frame 40 px right / 8 px down of its corner, move by (-200, +90).
  CHECK(page->lbutton_down({0x2E0 + 40, 0x70 + 8}));
  CHECK(f->dragging());
  CHECK(page->capture() == f);
  page->mouse_move({0x2E0 + 40 - 100, 0x70 + 8 + 40}, 1);
  page->mouse_move({0x2E0 + 40 - 200, 0x70 + 8 + 90}, 1);
  CHECK(f->pos().x == 0x2E0 - 200);  // position + (point - grab point)
  CHECK(f->pos().y == 0x70 + 90);
  CHECK(drops.empty());              // the 3D view only moves at the drop
  f->sync_saved_pos();               // (every draw)
  CHECK(F::CorkWindowFramePanel::saved_pos().x == 0x2E0 - 200);
  CHECK(page->lbutton_up({0x2E0 + 40 - 200, 0x70 + 8 + 90}));  // routed to the capture
  REQUIRE(drops.size() == 1);
  CHECK(drops[0].x == 0x2E0 - 200);
  CHECK(drops[0].y == 0x70 + 90);
  CHECK_FALSE(f->dragging());
  CHECK(page->capture() == nullptr);

  // Dragged past the clamp (x 60..888, y 20..446): the frame follows the mouse, the saved
  // position is clamped every draw, and the drop snaps the frame onto it.
  CHECK(page->lbutton_down({f->pos().x + 10, f->pos().y + 10}));
  page->mouse_move({5, 2}, 1);
  CHECK(f->pos().x == -5);
  CHECK(f->pos().y == -8);
  f->sync_saved_pos();
  CHECK(F::CorkWindowFramePanel::saved_pos().x == 60);
  CHECK(F::CorkWindowFramePanel::saved_pos().y == 20);
  page->lbutton_up({5, 2});
  CHECK(f->pos().x == 60);
  CHECK(f->pos().y == 20);
  CHECK(drops.back().x == 60);
  CHECK(drops.back().y == 20);
  page->lbutton_down({70, 30});
  page->mouse_move({2000, 2000}, 1);
  f->sync_saved_pos();
  CHECK(F::CorkWindowFramePanel::saved_pos().x == 888);
  CHECK(F::CorkWindowFramePanel::saved_pos().y == 446);
  // A move without the left button releases the capture, no drop.
  const std::size_t n = drops.size();
  page->mouse_move({2000, 2000}, 0);
  CHECK_FALSE(f->dragging());
  CHECK(page->capture() == nullptr);
  CHECK(drops.size() == n);

  // Hidden and shown again /64.
  frame_root::hide(*page->root(), F::kCorkFrame);
  frame_root::show_at(*page->root(), F::kCorkFrame, F::CorkWindowFramePanel::saved_pos());
  CHECK(f->pos().x == 888);
  CHECK(f->pos().y == 446);
  F::CorkWindowFramePanel::saved_pos() = {F::kCorkFrameX, F::kCorkFrameY};
}
