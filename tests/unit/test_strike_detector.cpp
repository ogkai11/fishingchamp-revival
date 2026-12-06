// unit.strike_detector (PLAN G4a): the hook-set detector as a pure function.
// Window rows are the exe table (checked byte for byte by
// assets.fishing_tables_match_exe); the expected outcomes below were computed by hand from them.
#include <catch2/catch_test_macros.hpp>

#include <array>

#include "engine/core/msvc_rand.h"
#include "fl_objects/fishing/strike_detector.h"

using namespace fc::fishing;

namespace {

constexpr float kDt = 0.01f;

// Feeds one frame; returns the result.
StrikeResult frame(StrikeState& st, int x, int y, float dt, int level, float cork_frame,
                   int a = 1, int b = 1, int c = 1, bool space = false) {
  StrikeInput in;
  in.mouse_x = x;
  in.mouse_y = y;
  in.dt = dt;
  in.level = level;
  in.cork_frame = cork_frame;
  in.cork_a = a;
  in.cork_b = b;
  in.cork_c = c;
  in.space_pressed = space;
  return strike_step(st, in);
}

// A mouse flick: one arming frame of `arm_px` pixels in `kDt`, then `window_px` more pixels spread
// over the 0.1 s window. Returns the classification frame's result.
StrikeResult flick(int arm_px, int window_px, int level, float cork_frame, int a = 1, int b = 1,
                   int c = 1) {
  StrikeState st;
  st.prev_x = 500;
  st.prev_y = 400;
  StrikeResult r = frame(st, 500, 400 - arm_px, kDt, level, cork_frame, a, b, c);
  if (r.outcome != StrikeOutcome::kArmed) return r;
  // From the arming point the displacement grows linearly; 2 frames of 0.05 s = 0.1 s exactly
  // in float (the window closes when the accumulator reaches 0.1f).
  for (int i = 1; i <= 2; ++i) {
    r = frame(st, 500, 400 - arm_px - window_px * i / 2, 0.05f, level, cork_frame, a, b, c);
    if (r.outcome != StrikeOutcome::kNone) return r;
  }
  return r;
}

}  // namespace

TEST_CASE("unit.strike_detector", "[unit][fishing]") {
  SECTION("window table rows read from the exe (0x0089BBB4, index ((A*3+B)*7+C))") {
    CHECK(strike_window(1, 1, 1).min == 15);  // Cork_111
    CHECK(strike_window(1, 1, 1).max == 29);
    CHECK(strike_window(1, 1, 4).min == 45);  // Cork_114
    CHECK(strike_window(1, 1, 4).max == 105);
    CHECK(strike_window(2, 1, 4).min == 19);  // Cork_214
    CHECK(strike_window(2, 1, 4).max == 79);
    CHECK(strike_window(1, 2, 1).min == 35);  // Cork_121 (kind 2)
    CHECK(strike_window(1, 2, 1).max == 60);
    CHECK(strike_window(1, 3, 1).min == 16);  // Cork_131
    CHECK(strike_window(3, 3, 1).max == 60);
    CHECK(strike_window(0, 1, 1).min == -1);  // nibble clips have no window
    CHECK(strike_window(1, 2, 2).min == -1);
  }

  SECTION("under 700 px/s nothing happens") {
    StrikeState st;
    st.prev_x = 0;
    for (int i = 1; i <= 100; ++i) {  // 6 px per 0.01 s = 600 px/s
      const StrikeResult r = frame(st, 6 * i, 0, kDt, 30, 20.0f);
      REQUIRE(r.outcome == StrikeOutcome::kNone);
    }
    CHECK(st.mode == 0);
    // Exactly 700 px/s does not arm either (strictly greater).
    StrikeState st2;
    CHECK(frame(st2, 175, 0, 0.25f, 30, 20.0f).outcome == StrikeOutcome::kNone);  // 700.0 exactly
    CHECK(frame(st2, 375, 0, 0.25f, 30, 20.0f).outcome == StrikeOutcome::kArmed);  // 800 px/s
  }

  SECTION("armed but the 0.1 s window shows < 700 px/s: stays armed") {
    const StrikeResult r = flick(10, 60, 30, 20.0f);  // 60 px / 0.1 s = 600 px/s
    CHECK(r.outcome == StrikeOutcome::kNone);
    CHECK(r.speed < 700.0f);
  }

  SECTION("700..1000 px/s: level < 11 waits (retry), level >= 11 fails (result 3)") {
    const StrikeResult low = flick(10, 85, 10, 20.0f);  // 850 px/s
    CHECK(low.outcome == StrikeOutcome::kRetry);
    CHECK(low.speed >= 700.0f);
    CHECK(low.speed < 1000.0f);
    const StrikeResult l11 = flick(10, 85, 11, 20.0f);
    CHECK(l11.outcome == StrikeOutcome::kFail);
    CHECK_FALSE(l11.strong);
  }

  SECTION(">= 1000 px/s: hook (2) inside the window, fail (3) outside, retry below level 11") {
    CHECK(flick(10, 120, 30, 20.0f).outcome == StrikeOutcome::kHook);   // 15 < 20 < 29
    CHECK(flick(10, 120, 30, 15.0f).outcome == StrikeOutcome::kFail);   // bounds are exclusive
    CHECK(flick(10, 120, 30, 29.0f).outcome == StrikeOutcome::kFail);
    CHECK(flick(10, 120, 30, 40.0f).outcome == StrikeOutcome::kFail);
    CHECK(flick(10, 120, 5, 40.0f).outcome == StrikeOutcome::kRetry);
    // Fail hints for levels 11..20: 2 = late (frame >= min), 1 = early.
    CHECK(flick(10, 120, 15, 40.0f).fail_hint == 2);
    CHECK(flick(10, 120, 15, 5.0f).fail_hint == 1);
    CHECK(flick(10, 120, 25, 40.0f).fail_hint == 0);
    // A nibble clip (A = 0) never hooks.
    CHECK(flick(10, 120, 30, 20.0f, 0, 1, 1).outcome == StrikeOutcome::kFail);
  }

  SECTION("Space is a 1000 px/s strike decided in the same frame") {
    StrikeState st;
    StrikeResult r = frame(st, 0, 0, kDt, 30, 22.0f, 1, 1, 1, true);
    CHECK(r.outcome == StrikeOutcome::kHook);
    CHECK(r.speed == 1000.0f);
    CHECK(st.mode == 2);
    StrikeState st2;
    r = frame(st2, 0, 0, kDt, 30, 50.0f, 1, 1, 1, true);
    CHECK(r.outcome == StrikeOutcome::kFail);
    CHECK(st2.mode == 3);
    // Decided (mode 3): mouse movement does nothing more. (Space would re-arm the pure detector;
    // the FSM stops calling it by clearing.)
    CHECK(frame(st2, 999, 999, kDt, 30, 22.0f).outcome == StrikeOutcome::kNone);
    CHECK(st2.mode == 3);
  }

  SECTION("fixed msvc_rand seed: cork frames vs the rows (15,29) and (19,79)") {
    // MsvcRand(12345).rand() % 121 = 82 46 22 103 20 52 10 89 32 51 76 38 (computed by hand).
    fc::MsvcRand rng(12345);
    constexpr std::array<int, 12> kFrames = {82, 46, 22, 103, 20, 52, 10, 89, 32, 51, 76, 38};
    constexpr std::array<bool, 12> kHook111 = {false, false, true, false, true, false,
                                               false, false, false, false, false, false};
    constexpr std::array<bool, 12> kHook214 = {false, true, true, false, true, true,
                                               false, false, true, true, true, true};
    for (std::size_t i = 0; i < kFrames.size(); ++i) {
      const int f = rng.rand() % 121;
      REQUIRE(f == kFrames[i]);
      StrikeState a, b;
      const auto ra = frame(a, 0, 0, kDt, 30, static_cast<float>(f), 1, 1, 1, true);
      const auto rb = frame(b, 0, 0, kDt, 30, static_cast<float>(f), 2, 1, 4, true);
      CHECK((ra.outcome == StrikeOutcome::kHook) == kHook111[i]);
      CHECK((rb.outcome == StrikeOutcome::kHook) == kHook214[i]);
      CHECK((ra.outcome == StrikeOutcome::kHook || ra.outcome == StrikeOutcome::kFail));
    }
  }
}
