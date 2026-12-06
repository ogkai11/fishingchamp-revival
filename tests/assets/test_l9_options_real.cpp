// L9 on the REAL install (label "assets"): the options page FLCSoundOption (common.mpd 0x2088100)
// and its sliders (MScrollBar value interface, mouse),
// the volume ladders, and options.json (fl_main/game_options).
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/panels/options_panel.h"
#include "fl_main/game_options.h"

using namespace fc;
using namespace fc::ui;

TEST_CASE("unit.l9_volume_ladders", "[unit]") {
  CHECK(option_slider_to_volume(0) == -10000);
  CHECK(option_slider_to_volume(1) == -4000);
  CHECK(option_slider_to_volume(4) == -2500);
  CHECK(option_slider_to_volume(9) == 0);
  CHECK(option_volume_to_slider(0) == 9);
  CHECK(option_volume_to_slider(-499) == 9);
  CHECK(option_volume_to_slider(-500) == 8);
  CHECK(option_volume_to_slider(-4499) == 1);
  CHECK(option_volume_to_slider(-4500) == 0);
  CHECK(option_volume_to_slider(-10000) == 0);
  for (int pos = 0; pos < 10; ++pos) CHECK(option_volume_to_slider(option_slider_to_volume(pos)) == pos);
}

TEST_CASE("unit.l9_options_json", "[unit]") {
  const std::filesystem::path dir = std::filesystem::temp_directory_path() / "fc_l9_options_test";
  std::filesystem::remove_all(dir);
  const std::filesystem::path f = dir / "options.json";
  GameOptions o;
  std::string err;
  // Missing file: the defaults (FishingPoll 1, 2; bMotor 1; the rest 0).
  REQUIRE(load_game_options(f, o, err));
  CHECK_FALSE(o.stream_volume.has_value());
  CHECK(o.map_option == 0);
  CHECK(o.reel_scheme == 0);
  CHECK(o.fishing_poll[0] == 1);
  CHECK(o.fishing_poll[1] == 2);
  CHECK(o.motor == 1);
  // Round trip with the original value names.
  o.stream_volume = -2500;
  o.effect_volume = -10000;
  o.map_option = 1;
  o.reel_scheme = 1;
  REQUIRE(save_game_options(f, o, err));
  std::ifstream in(f);
  const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  for (const char* key : {"\"StreamVolum\": -2500", "\"EffectVolum\": -10000", "\"MapOption\": 1", "\"bUsePoll\": 1",
                          "\"FishingPoll\"", "\"bMotor\": 1"}) {
    INFO(key);
    CHECK(text.find(key) != std::string::npos);
  }
  in.close();
  GameOptions back;
  REQUIRE(load_game_options(f, back, err));
  CHECK(back.stream_volume == -2500);
  CHECK(back.effect_volume == -10000);
  CHECK(back.map_option == 1);
  CHECK(back.reel_scheme == 1);
  // Out-of-range values fall back to the defaults; a broken file reports an error.
  {
    std::ofstream out(f, std::ios::trunc);
    out << R"({"StreamVolum": 5, "bUsePoll": 2, "MapOption": 7})";
  }
  REQUIRE(load_game_options(f, back, err));
  CHECK_FALSE(back.stream_volume.has_value());
  CHECK(back.reel_scheme == 0);
  CHECK(back.map_option == 0);
  {
    std::ofstream out(f, std::ios::trunc);
    out << "not json";
  }
  CHECK_FALSE(load_game_options(f, back, err));
  CHECK_FALSE(err.empty());
  std::filesystem::remove_all(dir);
}

TEST_CASE("assets.l9_options_page_sliders", "[assets]") {
  assets::Vfs vfs;
  const auto game = config::resolve_game_dir(std::nullopt, paths::exe_dir());
  std::string err;
  REQUIRE(vfs.mount(game.path, err));
  register_options_panels();
  Point cursor{0, 0};
  UiServices sv;
  sv.cursor = [&cursor] { return cursor; };
  std::unique_ptr<Page> page = Page::load(vfs, "common.mpd", sv, err);
  REQUIRE(page);
  auto* o = dynamic_cast<OptionsPanel*>(page->find_panel(kOptionsFrame));
  REQUIRE(o != nullptr);
  frame_root::hide_all(*page->root());
  frame_root::init_all(*page->root());
  REQUIRE(frame_root::show_aligned(*page->root(), kOptionsFrame, 0, {1024, 768}) == o);
  CHECK(o->pos().x == 371);  // centred (the oracle capture oracle_options_sound.png agrees)
  CHECK(o->pos().y == 277);
  ScrollBar* bgm = o->slider(0);
  REQUIRE(bgm != nullptr);
  REQUIRE(bgm->thumb() != nullptr);
  CHECK(bgm->count() == 10);
  CHECK(bgm->pos() == 0);
  CHECK(bgm->thumb()->pos().x == 0);  // track = 142 - 30 = 112
  bgm->set_pos(9);
  CHECK(bgm->thumb()->pos().x == 111);  // min(112 * 9 / 9, 112 - 1)
  bgm->set_pos(4);
  CHECK(bgm->thumb()->pos().x == 49);  // 112 * 4 / 9
  bgm->set_pos(42);
  CHECK(bgm->pos() == 9);  // clamped to count - 1

  // The tabs: 3 radios, the Sound tab first; the Controls tab shows the two choices.
  o->on_show();
  CHECK(o->tab() == 0);
  CHECK(o->scheme_check(0) != nullptr);
  CHECK_FALSE(o->scheme_check(0)->visible());

  // Drag the thumb from 9 to the left by 56 px: offset 55 -> 55 * 10 / 111 = 4.
  bgm->set_pos(9);
  const Rect tr = bgm->thumb()->screen_rect();
  cursor = {tr.left + 15, tr.top + 6};
  CHECK(page->lbutton_down(cursor));
  CHECK(page->capture() == bgm->thumb());
  page->update(0.016f);  // the drag starts
  cursor.x -= 56;
  page->mouse_move(cursor, 1);
  page->update(0.016f);
  CHECK(bgm->pos() == 4);
  CHECK(bgm->thumb()->pos().x == 111 - 56);
  CHECK(page->lbutton_up(cursor));
  page->update(0.016f);

  // A press on the bar left of the thumb pages by 2.
  const Rect br = bgm->screen_rect();
  cursor = {br.left + 3, br.top + 6};
  CHECK(page->lbutton_down(cursor));
  CHECK(bgm->pos() == 2);
  page->lbutton_up(cursor);
}
