// Test harness for the headless fishing core: a frame loop with the stand-in animator, message
// recording, and scripted players (strike on the cork window, reelers for both schemes).
#pragma once

#include <cmath>
#include <cstring>
#include <functional>
#include <variant>
#include <string>
#include <vector>

#include "fl_data/fighting_data.h"
#include "fl_data/item_manager.h"
#include "fl_objects/fishing/fishing_core.h"
#include "fl_objects/fishing/strike_detector.h"

namespace fc::test {

// FIGHTINGDATA.TXT values (Interface.IGD; R02 §5.5, verified by assets.fl_data tests) in the form
// fl_data stores them (columns 6..12 scaled by 0.01f).
inline data::FightingData fighting_data_reference() {
  data::FightingData fd;
  fd.reply_keyboard = 43.96f;
  fd.reply_mouse = 0.0004f;
  fd.opposition = 0.004f;
  fd.left = 1.9f;
  fd.right = 1.0f;
  fd.w_fish_speed = 2.0f;
  fd.w_heal = 0.5f;
  fd.heal1 = 0.7f;
  fd.heal2 = 0.9f;
  fd.heal3 = 0.5f;
  fd.pp2 = 0.3f;
  fd.pp3 = 1.2f;
  fd.reply_speed2 = -1.0f;
  fd.reply_speed3 = -3.0f;
  fd.max_opposition = 0.04f;
  fd.min_opposition = 0.003f;
  fd.right_x = 1.0f;
  return fd;
}

inline std::uint32_t float_bits(float f) {
  std::uint32_t u;
  std::memcpy(&u, &f, 4);
  return u;
}

struct FishingRun {
  fishing::HeadlessAnimator anim;
  fishing::FishingCore core;
  fishing::Events ev;                       // this frame
  std::vector<fishing::OutMsg> sent;        // everything sent so far
  std::vector<std::string> log;             // "name" per message, in order
  float t = 0.0f;
  float dt = 1.0f / 60.0f;
  int cursor_x = 512, cursor_y = 400;
  std::uint32_t wall = 1700000000u;

  FishingRun(const fishing::FishingConfig& cfg, std::uint32_t seed) : core(cfg, anim, seed) {
    anim.set_char_type(cfg.char_type);
  }

  // One frame with the given extra input; records messages.
  void step(const std::function<void(fishing::FrameInput&)>& fill = nullptr) {
    fishing::FrameInput in;
    in.dt = dt;
    in.cursor_x = cursor_x;
    in.cursor_y = cursor_y;
    in.wall_time = wall + static_cast<std::uint32_t>(t);
    if (fill) fill(in);
    ev.clear();
    core.update(in, ev);
    anim.advance(dt);
    t += dt;
    for (auto& m : ev.messages) {
      sent.push_back(m);
      log.push_back(fishing::out_msg_name(m));
    }
  }
  void frames(int n) {
    for (int i = 0; i < n; ++i) step();
  }
  template <class M>
  const M* last() const {
    for (auto it = sent.rbegin(); it != sent.rend(); ++it) {
      if (const M* m = std::get_if<M>(&*it)) return m;
    }
    return nullptr;
  }
  template <class M>
  int count() const {
    int n = 0;
    for (const auto& m : sent) n += std::holds_alternative<M>(m) ? 1 : 0;
    return n;
  }
  bool cork_in_window() const {
    const auto& ck = core.cork();
    if (ck.a == 0) return false;
    const auto w = fishing::strike_window(ck.a, ck.b, ck.c);
    const float f = anim.cork_frame();
    return w.min >= 0 && f > static_cast<float>(w.min) + 1.0f && f < static_cast<float>(w.max) - 1.0f &&
           anim.cork_playing();
  }
};

// The scripted reeler. `good`: reel in the direction that hits the fish's current side.
//   keyboard (scheme 0): hold LEFT (direction 0, hits side 1) or RIGHT (direction 1, hits side 0);
//   mouse (scheme 1): one cursor circle every `period` seconds, clockwise for direction 0.
struct Reeler {
  int scheme = 0;
  float period = 0.25f;  // one turn per 0.25 s (PLAN G4b)
  float radius = 60.0f;
  float phase = 0.0f;
  void apply(FishingRun& run, fishing::FrameInput& in) {
    const int side = run.core.tension().arrow.side_;
    const int want_dir = (side == 1) ? 0 : 1;
    if (scheme == 0) {
      in.key_down.set(want_dir == 0 ? fishing::dik::kLeft : fishing::dik::kRight);
      return;
    }
    // Clockwise on screen (y down) = quadrant order 0 -> 1 -> 2 -> 3 0.
    const float w = 6.2831853f / period * (want_dir == 0 ? 1.0f : -1.0f);
    phase += w * in.dt;
    in.cursor_x = 512 + static_cast<int>(std::lround(radius * std::cos(phase)));
    in.cursor_y = 400 + static_cast<int>(std::lround(radius * std::sin(phase)));
    run.cursor_x = in.cursor_x;
    run.cursor_y = in.cursor_y;
  }
};

// FIX4: a realistic keyboard player (the default scheme 0). It holds the arrow key that hits the
// fish's side (LEFT for side 1, RIGHT for side 0, like the blinking key hint) and
// follows a side change only after `reaction` seconds; at the fight start it reacts the same way.
// The reel turns at Reply_Kebord 43.96 rad/s, 7 revolutions per second; the keyboard turn
// detector counts two turns per revolution (about 13.5 per second, A-FIX4-01).
struct HumanKeyboardReeler {
  float reaction = 0.25f;
  int seen_side = -1;   // the side the player has noticed
  int held_side = -1;   // the side the held key hits (-1: no key yet)
  float since_seen = 0.0f;
  void apply(FishingRun& run, fishing::FrameInput& in) {
    const int side = run.core.tension().arrow.side_;
    if (side != seen_side) {
      seen_side = side;
      since_seen = 0.0f;
    } else {
      since_seen += in.dt;
    }
    if (held_side != seen_side && since_seen >= reaction) held_side = seen_side;
    if (held_side < 0) return;
    in.key_down.set(held_side == 1 ? fishing::dik::kLeft : fishing::dik::kRight);
  }
};

// FIX5: a careless keyboard player. Like HumanKeyboardReeler, but it notices a side change only
// after `reaction` seconds and lets go of the key for `pause` seconds out of every `cycle` (it
// looks away, or rests the hand).
struct CarelessKeyboardReeler {
  HumanKeyboardReeler keys{0.8f};
  float cycle = 3.0f;
  float pause = 1.0f;
  float t = 0.0f;
  void apply(FishingRun& run, fishing::FrameInput& in) {
    fishing::FrameInput probe = in;
    keys.apply(run, probe);  // keeps its side tracking running while the key is up
    t += in.dt;
    if (std::fmod(t, cycle) < cycle - pause) in.key_down = probe.key_down;
  }
};

// The arrow's signed angle on the dial, positive in the direction side 0 pulls
// rotates (0, 120) by +angle for side 0: x = -120 sin a, y = 120 cos a.
inline float arrow_dial_angle(const tension::TensionArrow& a) { return std::atan2(-a.vx_, a.vy_); }

// FIX5: a skilled keyboard player. It watches the arrow (seen `reaction` seconds late) and holds
// the key of the fish's side only while the arrow leans toward that side's pull by more than
// `deadband` rad; otherwise it lets go, so the hits never swing the arrow past the top of the dial
// into the danger zone on the other side.
struct SkilledKeyboardReeler {
  float reaction = 0.25f;
  float deadband = 0.15f;
  struct Seen {
    float t;
    int side;
    float angle;
  };
  std::vector<Seen> seen;  // observations, oldest first
  float t = 0.0f;
  void apply(FishingRun& run, fishing::FrameInput& in) {
    const auto& a = run.core.tension().arrow;
    seen.push_back({t, a.side_, arrow_dial_angle(a)});
    t += in.dt;
    // The newest observation at least `reaction` old.
    std::size_t k = 0;
    while (k + 1 < seen.size() && seen[k + 1].t <= t - reaction) ++k;
    if (k > 0) seen.erase(seen.begin(), seen.begin() + static_cast<std::ptrdiff_t>(k));
    if (seen.front().t > t - reaction) return;  // nothing seen yet
    const Seen& s = seen.front();
    const float lean = s.side == 0 ? s.angle : -s.angle;  // toward the current pull
    if (lean <= deadband) return;
    in.key_down.set(s.side == 1 ? fishing::dik::kLeft : fishing::dik::kRight);
  }
};

}  // namespace fc::test
