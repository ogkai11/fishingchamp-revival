// Scenario files (.fcs): a tiny per-frame automation script (PLAN §2.1).
//
// One command per line; '#' starts a comment; blank lines are ignored. Numbers are
// decimal. Coordinates are window pixels (1024x768). Timeouts are in frames.
//
// Timing rule: a command that takes D frames occupies frames k .. k+D-1; the next command
// runs on frame k+D. Commands with D = 0 run back to back in the same frame. The runner is
// stepped at the start of every frame, before input is polled and before the state tick.
//
//   wait <frames>                       D = frames
//   waitstate <n> [timeout=600]         blocks until the active state is n (FLApp begin ran)
//   waitmsg <MessageName> [timeout=600] blocks until a message with that name was seen that
//                                       no earlier `waitmsg` of the same name consumed
//   move <x> <y>                        D = 1   cursor to (x,y); DirectInput sees the motion
//   click <x> <y> [left|right|middle]   D = 2   move + button down, then button up
//   key <DIK_NAME> [down|up|tap]        tap (default): D = 2 (down, then up); down/up: D = 0
//   button <left|right|middle> down|up  D = 0   hold / release a mouse button (with move /
//                                       flick: drags, e.g. the right-drag camera turn)   [G3]
//   type <text>                         D = one frame per character (text input, UTF-8)
//   circle <cx> <cy> <r> <turns> <frames>  D = frames; cursor runs `turns` times round the
//                                       circle (clockwise on screen; negative = counter-
//                                       clockwise), starting at angle 0 = (cx+r, cy)
//   circle ... <frames> until <MessageName>   (Q1) the same, but it ends early on the frame a
//                                       message with that name arrives that no `waitmsg` has
//                                       consumed yet (the next `waitmsg` then consumes it)
//   flick <dx> <dy> <frames>            D = frames; cursor moves by (dx,dy) in equal steps
//   repeat <n> ... end                  (Q1) run the lines between n times (0 = forever, the
//                                       --autoplay-fishing loop); blocks may nest
//   if <json-pointer> <op> <value> ... end   (Q1) run the lines between only when the world
//                                       value holds (as `expect world`; a missing value = false)
//   ui click <ControlName> [button]     D = 2   click at the control's centre      [U1]
//   ui show <ScreenName>                D = 0   debug: show an MPD screen          [U1]
//   ui msg <id> <a> <b> [c] D = 0 debug: FL2DUI::Broadcast(id, a, b, c)
//                                       numbers decimal or 0x-hex, e.g. ui msg 0x2089000 2 0x3a [U1]
//   Control names (ui click / expect ui): an instance name ("Ready"), a class name
//   ("FlCServerFrame") or "Class/ControlID" ("FlCServerFrame/11"); visible controls win.
//   chair <n> [button]                  D = 2   click chair n of the current map    [G3]
//   state <n>                           D = 0   debug: FLApp::SetState(n)
//   front <verb> [args...]              D = 0   headless front end (no UI yet): what a
//                                       screen would do, through the real messages [W2]
//                                         front slot <0..10>       Map Select tile + Ready
//                                         front create <1..4> <name>  CharCreate OK
//                                         front select <name>      CharSelect Enter
//                                         front fish ...           fishing requests [W4]
//                                         front quest talk | pick <row> | accept <quest> | open |
//                                           finish | giveup | close | button <id>   [L2]
//   sound <verb> [args...] D = 0 debug: FLSoundMgr: sfx <i> |
//                                       effect <slot> [loop] | stop <slot> | state <n> | fade | hour <h>
//   expect state <n>                    active state == n
//   expect ui <ControlName> visible|hidden                                         [U1]
//   expect ui <ControlName> enabled|disabled the enabled flag [FIX2]
//   expect world <json-pointer> <op> <value>   op: == != < <= > >=               [W2]
//   expect fsm <n>                      local avatar fishing FSM state == n         [G3]
//   shot <name>                         save this frame as <shot-dir>/<name>.png
//   quit                                end the program with exit code 0
//
// A failed expect, a timeout, or a command whose probe does not exist yet ends the run
// with exit code 2 and a "Scenario FAILED" log line. An unknown command or bad argument is
// a parse error (exit 2 before the window opens).
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "engine/platform/input.h"
#include "fl_main/scenario_probes.h"

namespace fc::scenario {

inline constexpr int kDefaultTimeoutFrames = 600;  // 10 s at 60 fps

enum class Compare { Eq, Ne, Lt, Le, Gt, Ge };

struct Command {
  enum class Kind {
    Wait, WaitState, WaitMsg, Move, Click, Key, Type, Circle, Flick,
    UiClick, UiShow, UiMsg, Chair, Button, State, Front, Sound, ExpectState, ExpectUi, ExpectWorld, ExpectFsm, Shot, Quit,
    WaitWorld,  // G4a: waitworld <timeout-frames> <json-pointer> <op> <value>
    Repeat, End,  // Q1: repeat <n> ... end (n in `n`; End's `n` = the index of its Repeat, -1 after an if)
    If,           // Q1: if <json-pointer> <op> <value> ... end (`n` = the index of its End)
  };
  enum class KeyAction { Tap, Down, Up };

  Kind kind = Kind::Quit;
  int line = 0;        // 1-based source line, for messages
  std::string source;  // the command text (comments stripped), for logs

  int frames = 0;      // Wait, Circle, Flick
  int n = 0;           // WaitState/State/ExpectState/ExpectFsm state, Chair index
  int timeout = kDefaultTimeoutFrames;  // WaitState, WaitMsg
  int x = 0, y = 0;    // Move, Click (Flick: dx, dy)
  double radius = 0, turns = 0;  // Circle (center in x, y)
  platform::MouseButton button = platform::MouseButton::Left;
  platform::Dik key = 0;
  KeyAction key_action = KeyAction::Tap;
  bool expect_visible = true;  // ExpectUi
  Compare op = Compare::Eq;    // ExpectWorld
  std::string name;            // Shot name, WaitMsg message, Ui control/screen, ExpectWorld pointer,
                               // Circle `until` message (empty = none)
  std::string text;            // Type text, ExpectWorld value text, Front arguments
  std::uint32_t msg = 0;       // UiMsg id (a, b, c in x, y, n)
};

struct Script {
  std::vector<Command> commands;
};

// Parses scenario text. On error returns false and sets `error` to "line N: ...".
bool parse(std::string_view text, Script& out, std::string& error);
bool load(const std::filesystem::path& file, Script& out, std::string& error);

// The parts of the app the runner drives directly.
class Host {
 public:
  virtual ~Host() = default;
  virtual platform::Input& input() = 0;
  virtual int active_state() const = 0;
  virtual void request_state(int state) = 0;
};

// What the scenario asks for in the current frame.
struct FrameActions {
  std::vector<std::string> shots;  // shot names to capture this frame
  std::vector<std::string> log;    // lines for Log.txt (one per command run)
  bool quit = false;
  bool failed = false;
  std::string error;               // "line N: ..." when failed
};

class Runner {
 public:
  Runner() = default;
  explicit Runner(Script script) : script_(std::move(script)) {}

  void set_probes(const Probes& probes) { probes_ = probes; }
  const Probes& probes() const { return probes_; }
  bool has_script() const { return !script_.commands.empty(); }

  // Call once at the start of every frame (before input polling and the state tick).
  FrameActions step(Host& host);

  // The app quit by itself (state 8 / PostQuitMessage). A run blocked on `waitstate n`
  // whose state is now active counts as satisfied; the remaining commands may only be
  // `expect state|world|fsm` (checked against the final state) and `quit`.
  // Returns the final verdict: failed=false means exit code 0.
  FrameActions finish_after_app_quit(Host& host);

  // True once every command ran (or quit was reached).
  bool finished() const { return quit_ || failed_ || (pc_ >= script_.commands.size() && !busy_); }
  bool failed() const { return failed_; }
  std::uint64_t frame() const { return frame_; }

 private:
  // A command that spans frames.
  struct Busy {
    const Command* cmd = nullptr;
    int frame = 0;  // frames of this command already done
  };

  // Runs one command at the start of its first frame. Returns true when it is complete
  // (D = 0), false when it became busy.
  bool start(const Command& cmd, Host& host, FrameActions& out);
  // Continues the busy command for this frame. Returns true when it completed *before*
  // using this frame (so the next command runs now).
  bool continue_busy(Host& host, FrameActions& out);
  bool check_expect(const Command& cmd, Host& host, std::string& why);
  void fail(const Command& cmd, const std::string& why, FrameActions& out);
  void click_at(Host& host, int x, int y, platform::MouseButton b);

  Script script_;
  Probes probes_;
  size_t pc_ = 0;
  bool busy_ = false;
  Busy cur_;
  bool quit_ = false;
  bool failed_ = false;
  std::uint64_t frame_ = 0;           // frames stepped so far
  // waitmsg consumption counters, by message name
  std::vector<std::pair<std::string, std::uint64_t>> consumed_;
  // click/ui click/chair target, computed when the command starts
  int click_x_ = 0, click_y_ = 0;
  // circle/flick start point
  double start_x_ = 0, start_y_ = 0;
  // Q1: open repeat blocks: (index of the Repeat command, passes left; -1 = forever)
  std::vector<std::pair<size_t, long long>> loops_;
  // The consumption counter of a waitmsg name (created at 0).
  std::uint64_t& consumed(const std::string& name);
};

}  // namespace fc::scenario
