// G4b: the tension HUD geometry (fl_2dui/fight/tension_view.*) from the original's quad builders.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>

#include "fl_2dui/fight/tension_view.h"

using Catch::Matchers::WithinAbs;
using fc::ui::fight::TensionSnapshot;
using fc::ui::fight::TensionView;

namespace {
TensionSnapshot running() {
  TensionSnapshot s;
  s.running = s.enabled = s.visible = true;
  s.status_enabled = s.status_visible = s.bar_enabled = s.bar_visible = true;
  s.round_enabled = s.round_visible = s.arrow_active = s.arrow_visible = true;
  s.face_enabled = s.face_visible = s.combo_enabled = s.combo_visible = true;
  s.status_wobble_t = 0.01f;  // not a wobble frame
  s.face_wobble_t = 0.01f;
  s.arrow_x = 497;  // (0, 120) + (520 - 23, 120 + 244)
  s.arrow_y = 484;
  return s;
}
}  // namespace

TEST_CASE("unit.g4b_tension_quads", "[unit]") {
  TensionView v;
  v.generate(running());
  // Status: base [512, 640], mirror [384, 512] with u swapped.
  CHECK(v.status_quad()[1].x == 512.0f);
  CHECK(v.status_quad()[1].y == 256.0f);
  CHECK(v.status_quad()[2].x == 640.0f);
  CHECK(v.status_mirror()[1].x == 384.0f);
  CHECK(v.status_mirror()[1].u == 1.0f);
  CHECK(v.status_mirror()[2].u == 0.0f);
  // Face: centred 184 x 184 (420, 292) when no wobble frame fired.
  CHECK(v.face_quad()[1].x == 420.0f);
  CHECK(v.face_quad()[1].y == 292.0f);
  // Arrow 45 x 45 at its HUD position; the combo ring at progress 0: 128 - 0.1 * 83, arrow - 0.9 * 42.
  CHECK(v.arrow_quad()[1].x == 497.0f);
  CHECK_THAT(v.combo_quad()[2].x - v.combo_quad()[1].x, WithinAbs(119.7, 1e-3));
  CHECK_THAT(v.combo_quad()[1].x, WithinAbs(497.0 - 37.8, 1e-3));
  // A wobble frame of the status uses the table.
  TensionSnapshot s = running();
  s.status_wobble_t = 0.0f;
  s.status_wobble_frame = 1;
  v.generate(s);
  CHECK(v.status_quad()[1].x == 512.0f);
  CHECK(v.status_quad()[1].y == 253.0f);
}

TEST_CASE("unit.g4b_round_knob_turns_in_place", "[unit]") {
  TensionView v;
  v.generate(running());
  const double q = 3.14159265358979 / 2;
  v.animate(0.016f, q);  // corner (-128, 0) -> (0, -128) about (512, 384)
  CHECK_THAT(v.round_quad()[0].x, WithinAbs(512.0, 1e-3));
  CHECK_THAT(v.round_quad()[0].y, WithinAbs(256.0, 1e-3));
  v.animate(0.016f, q);  // cumulative (writes the local corners back)
  CHECK_THAT(v.round_quad()[0].x, WithinAbs(640.0, 1e-3));
  CHECK_THAT(v.round_quad()[0].y, WithinAbs(384.0, 1e-3));
  v.reset_round();
  CHECK(v.round_quad()[0].x == 384.0f);
}

TEST_CASE("unit.g4b_combo_spark", "[unit]") {
  TensionView v;
  v.combo(3);  // count < 6 -> 2 gee
  v.generate(running());
  auto ev = v.animate(0.0f, 0.0);
  CHECK(ev.combo_text);
  CHECK(v.sparks() == 1);
  int bursts = 0;
  float gee = 0;
  for (int i = 0; i < 70; ++i) {
    v.generate(running());
    ev = v.animate(1.0f / 60.0f, 0.0);
    if (v.bursts() > 0) bursts = 1;
    for (float g : ev.gee_arrivals) gee += g;
  }
  CHECK(bursts == 1);   // the 64 x 64 burst from 0.9 s
  CHECK(gee == 2.0f);   // at 1 s
  CHECK(v.sparks() == 0);
}
