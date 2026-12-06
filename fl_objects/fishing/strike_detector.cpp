#include "fl_objects/fishing/strike_detector.h"

#include <cmath>
#include <cstdlib>

namespace fc::fishing {

tables::WindowRaw strike_window(int a, int b, int c) {
  const int idx = tables::strike_window_index(a, b, c);
  if (idx < 0 || idx >= tables::kStrikeWindowCount) return {-1, -1};
  return tables::kStrikeWindow[static_cast<std::size_t>(idx)];
}

// FLMyAvatar strike check (body after the cork-clip prelude).
StrikeResult strike_step(StrikeState& st, const StrikeInput& in) {
  StrikeResult res;
  float v = 0.0f;
  bool forced = false;  // Space or the tutorial button (v = 1000, decided this frame)

  // tutorial button (only reachable in the tutorial).
  if (in.tutorial_button) {
    forced = true;
    v = tables::kStrikeStrong;
    st.mode = 1;
    st.acc = tables::kStrikeWindowTime;
  }
  // Space "pressed" (DIK 0x39).
  if (in.space_pressed) {
    forced = true;
    v = tables::kStrikeStrong;
    st.mode = 1;
    st.acc = tables::kStrikeWindowTime;
  }

  if (st.mode == 0) {
    // per-frame speed from the cursor; strictly greater than 700 arms.
    const float ax = std::fabs(static_cast<float>(in.mouse_x - st.prev_x));
    float m = std::fabs(static_cast<float>(in.mouse_y - st.prev_y));
    if (m < ax) m = ax;
    if (in.dt > 0.0f && static_cast<double>(m) / static_cast<double>(in.dt) >
                            static_cast<double>(tables::kStrikeWeak)) {
      st.mode = 1;
      res.outcome = StrikeOutcome::kArmed;
    }
    st.prev_x = in.mouse_x;
    st.prev_y = in.mouse_y;
    return res;
  }
  if (st.mode != 1) return res;

  st.acc = st.acc + in.dt;
  if (st.acc < tables::kStrikeWindowTime) return res;

  if (!forced) {
    // Displacement since arming (are not updated while armed).
    float ax = std::fabs(static_cast<float>(in.mouse_x - st.prev_x));
    const float ay = std::fabs(static_cast<float>(in.mouse_y - st.prev_y));
    if (ax <= ay) ax = ay;
    v = ax / st.acc;
  }
  res.speed = v;

  if (v < tables::kStrikeWeak) {  // stay armed, new window
    st.mode = 1;
    st.acc = 0.0f;
    return res;
  }
  if (v < tables::kStrikeStrong) {  // weak strike
    if (in.level < 11) {
      st.mode = 0;
      st.acc = 0.0f;
      res.outcome = StrikeOutcome::kRetry;
      return res;
    }
    st.mode = 3;
    st.acc = 0.0f;
    res.outcome = StrikeOutcome::kFail;
    return res;
  }

  // Strong strike: compare the cork clip frame with the window row.
  res.strong = true;
  const float f = in.cork_frame;
  st.strike_frame = f;
  const tables::WindowRaw w = strike_window(in.cork_a, in.cork_b, in.cork_c);
  res.window_min = static_cast<float>(w.min);
  res.window_max = static_cast<float>(w.max);
  if (f > res.window_min && f < res.window_max) {
    st.mode = 2;
    st.acc = 0.0f;
    res.outcome = StrikeOutcome::kHook;
    return res;
  }
  // Outside the window. The FlCCorkWindowFrame lookup is assumed to succeed.
  if (in.level < 11) {
    st.mode = 0;
    st.acc = 0.0f;
    res.outcome = StrikeOutcome::kRetry;
    return res;
  }
  st.mode = 3;
  st.acc = 0.0f;
  res.outcome = StrikeOutcome::kFail;
  // levels 11..20 in the main game get a hint.
  if (in.level <= 20) {
    res.fail_hint = (res.window_min <= f && res.window_min != tables::kMinusOne) ? 2 : 1;
  }
  return res;
}

}  // namespace fc::fishing
