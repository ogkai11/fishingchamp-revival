// What the scenario runner may ask the rest of the game. Each probe is optional: a script
// that uses a command whose probe is missing fails with "... not available yet (phase X)".
// Later phases implement these and hand them to scenario::Runner::set_probes().
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace fc::scenario {

struct Point {
  int x = 0;
  int y = 0;
};

// The UI toolkit (U1): MPD screens and controls found by name.
class UiProbe {
 public:
  virtual ~UiProbe() = default;
  // nullopt when no loaded screen has a control with that name.
  virtual std::optional<bool> control_visible(std::string_view control) = 0;
  // FIX2 `expect ui <Control> enabled|disabled`: the control's enabled flag.
  virtual std::optional<bool> control_enabled(std::string_view control) {
    (void)control;
    return std::nullopt;
  }
  // Centre of the control in window pixels (where `ui click` clicks); nullopt if not found.
  virtual std::optional<Point> control_center(std::string_view control) = 0;
  // Debug command `ui show <Screen>`: load and show an MPD screen. False + error on failure.
  virtual bool show_screen(std::string_view screen, std::string& error) = 0;
  // Debug command `ui msg <id> <a> <b> [c]`: FL2DUI::Broadcast.
  virtual bool broadcast(std::uint32_t msg, int a, int b, int c, std::string& error) {
    (void)msg;
    (void)a;
    (void)b;
    (void)c;
    error = "ui msg is not supported by this UI";
    return false;
  }
};

// The world service state (W2+), addressed by JSON pointer (e.g. /char/gold).
class WorldProbe {
 public:
  virtual ~WorldProbe() = default;
  // nullopt when the pointer does not resolve.
  virtual std::optional<nlohmann::json> query(std::string_view json_pointer) = 0;
};

// Messages seen on the client links, sent or received (W1/W2). Names are the message names
// of messages.json (e.g. "ZoneJoinReply").
class MessageProbe {
 public:
  virtual ~MessageProbe() = default;
  virtual bool known(std::string_view name) const = 0;
  // How many messages with that name were seen since start.
  virtual std::uint64_t count(std::string_view name) const = 0;
};

// The local avatar's fishing state machine (G3/G4): FLMyAvatar FSM state table at
// e.g. 2 = seated, 6 = fight.
class FsmProbe {
 public:
  virtual ~FsmProbe() = default;
  virtual std::optional<int> local_avatar_state() const = 0;
};

// Chairs of the current map (G3): screen position of chair n, for `chair <n>`.
class ChairProbe {
 public:
  virtual ~ChairProbe() = default;
  virtual std::optional<Point> chair_screen_pos(int chair) = 0;
};

// The headless front end (W2): the actions the front screens perform (Map Select click,
// character create / select), done through the same Send* calls, for runs without the UI.
// `args` is the text after "front" ("slot 0", "create 1 Tester", "select Tester").
class FrontProbe {
 public:
  virtual ~FrontProbe() = default;
  virtual bool act(std::string_view args, std::string& error) = 0;
};

// The sound manager (S1): debug command `sound <verb> [args...]` (`args` = the text after
// "sound"): "sfx 6", "effect 1 [loop]", "stop 36", "state 2", "fade", "hour 5".
class SoundProbe {
 public:
  virtual ~SoundProbe() = default;
  virtual bool act(std::string_view args, std::string& error) = 0;
};

struct Probes {
  UiProbe* ui = nullptr;
  SoundProbe* sound = nullptr;
  WorldProbe* world = nullptr;
  MessageProbe* messages = nullptr;
  FsmProbe* fsm = nullptr;
  ChairProbe* chairs = nullptr;
  FrontProbe* front = nullptr;
};

}  // namespace fc::scenario
