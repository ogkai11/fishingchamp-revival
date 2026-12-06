// G2 front screens: the pure pieces (name check, channel load, the create
// screen's stat tables, the CharChoice proc's modes/camera). The screens themselves are
// tested end to end by the scenarios g2_new_profile / g2_existing_profile / g2_delete.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "fl_2dui/panels/common_panels.h"
#include "fl_2dui/panels/front_panels.h"
#include "fl_2dui/fight/fight_panels.h"
#include "fl_2dui/managers/game_in_control.h"
#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/panels/aqua_panels.h"
#include "fl_2dui/panels/game_in_items.h"
#include "fl_2dui/panels/panel.h"
#include "fl_2dui/panels/system_menu.h"
#include "fl_main/procs/char_choice_proc.h"

using fc::ui::char_name_chars_ok;
using fc::ui::zone_load_frame;

TEST_CASE("unit.g2_name_check: ORIG 0x5021A0 character rules", "[unit][g2]") {
  CHECK(char_name_chars_ok("Tester"));
  CHECK(char_name_chars_ok("abcXYZ0189"));
  CHECK_FALSE(char_name_chars_ok("Te ster"));   // space
  CHECK_FALSE(char_name_chars_ok("a_b"));       // '_' (0x5F)
  CHECK_FALSE(char_name_chars_ok("a@b"));       // '@' (0x40)
  CHECK_FALSE(char_name_chars_ok("a[b"));       // '[' (0x5B)
  CHECK_FALSE(char_name_chars_ok("a`b"));       // '`' (0x60)
  CHECK(char_name_chars_ok("\xB0\xA1"));        // cp949 0xB0A1 (Hangul GA)
  CHECK(char_name_chars_ok("\xC7\xD1\xB1\xDB"));// cp949 "Hangeul"
  CHECK(char_name_chars_ok("\xA1\x41"));        // lead 0xA1 (< 199) with a letter trail
  CHECK(char_name_chars_ok("\x81\x41"));        // lead 0x81..0xA0 with a letter trail
  CHECK(char_name_chars_ok("\x81\x81"));        // lead 0x81..0xA0, trail >= 0x81
  CHECK_FALSE(char_name_chars_ok("\x81\x30"));  // trail below 0x81 and not a letter
  CHECK_FALSE(char_name_chars_ok("\x80"));      // 0x80: no lead byte
  CHECK_FALSE(char_name_chars_ok("\xFF\xA1"));  // 0xFF
  CHECK_FALSE(char_name_chars_ok("\xA5\x30"));  // lead 0xA1..0xAF needs a letter / 0x81..0xA0 trail
  CHECK(char_name_chars_ok("\xB0\x41"));        // 0xB0 < 199 with a letter trail: accepted
  CHECK_FALSE(char_name_chars_ok("\xC8\x41"));  // 0xC8 >= 199: the trail must be >= 0xA1
  CHECK_FALSE(char_name_chars_ok("\xB0\xFF"));  // trail 0xFF
}

TEST_CASE("unit.g2_zone_load: ORIG 0x4E8580 buckets", "[unit][g2]") {
  CHECK(zone_load_frame(0, 1) == 0);
  CHECK(zone_load_frame(1, 10) == 1);
  CHECK(zone_load_frame(3, 10) == 2);
  CHECK(zone_load_frame(5, 10) == 3);
  CHECK(zone_load_frame(7, 10) == 4);
  CHECK(zone_load_frame(9, 10) == 5);
  CHECK(zone_load_frame(10, 10) == 6);
  CHECK(zone_load_frame(20, 10) == 6);
  CHECK(zone_load_frame(-3, 10) == 0);
  CHECK(zone_load_frame(0, 0) == 5);  // 0/0 = NaN: every test fails
  CHECK(zone_load_frame(1, 0) == 6);  // +inf
}

TEST_CASE("unit.g2_create_stats: ORIG 0x4E5FC0 tables", "[unit][g2]") {
  using P = fc::ui::CharCreateChoicePanel;
  // Cory (avatar 0) as RE\delayed_mychar.png shows it: 001 / 000 / 100 / 020.
  CHECK(P::kStrength[0] == 1);
  CHECK(P::kLuck[0] == 0);
  CHECK(P::kFocusPower[0] == 100);
  CHECK(P::kFocusRate[0] == 20);
  CHECK(P::kStrength[1] == 1);
  CHECK(P::kFocusRate[2] == 25);
  CHECK(P::kStrength[4] == 9);
  CHECK(P::kLuck[5] == 14);
  CHECK(P::kFocusPower[5] == 70);
  CHECK(P::kFocusRate[4] == 64);
}

TEST_CASE("unit.g2_charchoice_proc: modes, selection, rotation (ORIG 0x40C020/0x40BE90/0x411560)", "[unit][g2]") {
  fc::CharChoiceProc p;  // headless: no models, no globals
  REQUIRE(p.init());
  CHECK(p.mode() == 0);
  CHECK(p.rotation() == 2);  // always sets rotation mode 2
  p.select(1);               // select mode: position only
  CHECK(p.selected() == 0xFF);
  p.set_mode(1);
  CHECK(p.selected() == 0xFF);
  p.select(1);               // create mode
  CHECK(p.selected() == 1);
  p.set_rotation(0);
  CHECK(p.rotation() == 0);
  p.set_mode(1);             // re-entering create mode clears the pick
  CHECK(p.selected() == 0xFF);
  CHECK(p.rotation() == 2);
}

TEST_CASE("unit.g2_charchoice_camera: ORIG 0x40C170 eye (0, 0.8, -6) looking down +Z, FOV pi/4", "[unit][g2]") {
  const fc::render::Matrix v = fc::CharChoiceProc::view_matrix();
  // the eye maps to the origin
  const float ex = 0.0f, ey = 0.8f, ez = -6.0f;
  const float x = ex * v.m[0][0] + ey * v.m[1][0] + ez * v.m[2][0] + v.m[3][0];
  const float y = ex * v.m[0][1] + ey * v.m[1][1] + ez * v.m[2][1] + v.m[3][1];
  const float z = ex * v.m[0][2] + ey * v.m[1][2] + ez * v.m[2][2] + v.m[3][2];
  CHECK_THAT(x, Catch::Matchers::WithinAbs(0.0, 1e-5));
  CHECK_THAT(y, Catch::Matchers::WithinAbs(0.0, 1e-5));
  CHECK_THAT(z, Catch::Matchers::WithinAbs(0.0, 1e-5));
  const fc::render::Matrix p = fc::CharChoiceProc::projection_matrix(1024.0f / 768.0f);
  CHECK_THAT(p.m[1][1], Catch::Matchers::WithinAbs(2.4142135, 1e-4));            // cot(pi/8)
  CHECK_THAT(p.m[0][0], Catch::Matchers::WithinAbs(2.4142135 * 0.75, 1e-4));
  CHECK_THAT(p.m[2][2], Catch::Matchers::WithinAbs(150.0 / (150.0 - 0.1), 1e-5));
}

// FIX2: the three system menus of common.mpd have panel classes (the user's bug: 0x2089901 had
// none, so its buttons did nothing). With FC_DUMP_PANEL_TAGS set the test prints every registered
// tag (the input of the clickable-control sweep in docs/assumptions.md, A-FIX2).
TEST_CASE("unit.fix2_system_menus: FlCMapSystemMenu / FlCGameSystemMenu / FlCAquaSystemMenu registered", "[unit][fix2]") {
  fc::ui::register_builtin_panels();
  fc::ui::register_game_in_panels();
  fc::ui::register_aqua_panels();
  fc::ui::register_system_menu_panels();
  fc::ui::items::register_item_panels();
  fc::ui::fight::register_fight_panels();
  const std::vector<std::uint32_t> tags = fc::ui::registered_panel_tags();
  auto has = [&tags](std::uint32_t t) { return std::find(tags.begin(), tags.end(), t) != tags.end(); };
  CHECK(has(0x2089901));
  CHECK(has(0x2089902));
  CHECK(has(0x2089903));
  if (std::getenv("FC_DUMP_PANEL_TAGS") != nullptr) {
    for (std::uint32_t t : tags) std::printf("panel-tag %07X\n", t);
  }
}
