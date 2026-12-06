// FIX3 on the REAL install (label "assets"): the Fish viewer (FlCRecentFishPannel, GameInUI.mpd tag
// 0x2082102) through the page's mouse routing with five catches: the cells show the newest three,
// up (5) / down (6) scroll within the list, a press on a cell picks that entry's keep-net
// fish and fills the card's record.
#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/panels/fish_viewer_panels.h"
#include "fl_2dui/panels/item_ui.h"

using namespace fc;
using namespace fc::ui;
namespace V = fc::ui::fishview;
namespace I = fc::ui::items;

namespace {

// Five catches in keep-net slots 0..4 (fish 10, 11, 12, 13, 14).
class FakeState final : public I::ItemState {
 public:
  I::ItemView item(int, int) const override { return {}; }
  int capacity(int) const override { return 20; }
  I::FishView fish(int slot) const override {
    I::FishView f;
    if (slot >= 0 && slot < 5) {
      f.fish_id = 10 + slot;
      f.length_cm = 20.0f + static_cast<float>(slot);
      f.date = "2026-11-16";
    }
    return f;
  }
  std::int64_t gold() const override { return 0; }
  std::int64_t cash() const override { return 0; }
  int level() const override { return 1; }
  int selected_char() const override { return 0; }
  int map_index() const override { return 0; }
  int catch_count() const override { return 5; }
  I::CatchView catch_entry(int i) const override {
    if (i == -1) return {0, 0};
    if (i < 0 || i >= 5) return {-1, 0};
    return {10 + i, i};
  }
};

Point centre(const Control& c) {
  const Rect r = c.screen_rect();
  return {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
}

void press(Page& p, Point pt) {
  p.lbutton_down(pt);
  p.lbutton_up(pt);
}

}  // namespace

TEST_CASE("assets.fix3_fish_viewer", "[assets]") {
  assets::Vfs vfs;
  const auto game = config::resolve_game_dir(std::nullopt, paths::exe_dir());
  std::string err;
  REQUIRE(vfs.mount(game.path, err));
  register_fish_viewer_panels();
  FakeState state;
  I::ItemUi iu(&vfs, nullptr);
  iu.bind(&state, nullptr);
  I::ItemUi::set(&iu);
  std::unique_ptr<Page> page = Page::load(vfs, "GameInUI.mpd", UiServices{}, err);
  REQUIRE(page);
  frame_root::init_all(*page->root());
  auto* v = dynamic_cast<V::RecentFishPanel*>(page->find_panel(V::kTagRecentFish));
  REQUIRE(v != nullptr);
  REQUIRE(frame_root::show_at(*page->root(), V::kTagRecentFish, {0x39A, 0x221}) == v);  // TakeChairReply 1
  CHECK(v->scroll() == 0);
  // Newest first: cells 7 / 8 / 9 = entries 4, 3, 2.
  CHECK(v->entry_of_cell(0) == 4);
  CHECK(v->entry_of_cell(1) == 3);
  CHECK(v->entry_of_cell(2) == 2);

  Control* up = v->find_by_id(5);
  Control* down = v->find_by_id(6);
  REQUIRE(up);
  REQUIRE(down);
  press(*page, centre(*down));  // already the newest: nothing (count <= scroll + count)
  CHECK(v->scroll() == 0);
  press(*page, centre(*up));    // older: scroll - 1
  CHECK(v->scroll() == -1);
  CHECK(v->entry_of_cell(0) == 3);
  press(*page, centre(*up));
  CHECK(v->scroll() == -2);
  CHECK(v->entry_of_cell(2) == 0);  // the oldest is at the bottom
  press(*page, centre(*up));        // nothing older below: refused (scroll - 3 + count < 1)
  CHECK(v->scroll() == -2);
  press(*page, centre(*down));
  CHECK(v->scroll() == -1);

  // A press on the middle cell (entry 2 at scroll -1): pick keep-net slot 2, the card's record.
  Control* cell8 = v->find_by_id(8);
  REQUIRE(cell8);
  page->lbutton_down(centre(*cell8));
  page->lbutton_up(centre(*cell8));
  CHECK(v->clicks() == 1);
  CHECK(iu.picked().container == I::kKeepNet);
  CHECK(iu.picked().slot == 2);
  CHECK(iu.picked().item.key == 12);
  CHECK(iu.fish_info().fish_id == 12);
  CHECK(iu.fish_info().slot == 2);
  CHECK(iu.fish_info().length_cm == 22.0f);
  CHECK(iu.fish_info().date == "2026-11-16");

  // OnShow again (the next TakeChairReply): back to the newest.
  frame_root::hide(*page->root(), V::kTagRecentFish);
  frame_root::show_at(*page->root(), V::kTagRecentFish, {0x39A, 0x221});
  CHECK(v->scroll() == 0);
  I::ItemUi::set(nullptr);
}
