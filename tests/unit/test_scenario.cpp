#include <catch2/catch_test_macros.hpp>

#include <map>

#include "engine/platform/input.h"
#include "fl_main/scenario_runner.h"

using fc::scenario::Command;
using fc::platform::MouseButton;
namespace dik = fc::platform::dik;

namespace {

// A host without the app: records state requests and exposes a real Input.
struct FakeHost final : fc::scenario::Host {
  fc::platform::Input in;
  int active = 0;
  std::vector<int> requested;
  fc::platform::Input& input() override { return in; }
  int active_state() const override { return active; }
  void request_state(int s) override { requested.push_back(s); }
};

fc::scenario::Runner make(const char* text) {
  fc::scenario::Script s;
  std::string err;
  INFO(err);
  REQUIRE(fc::scenario::parse(text, s, err));
  return fc::scenario::Runner(std::move(s));
}

struct FakeUi final : fc::scenario::UiProbe {
  std::map<std::string, bool, std::less<>> visible;
  std::vector<std::string> shown;
  std::optional<bool> control_visible(std::string_view c) override {
    auto it = visible.find(c);
    if (it == visible.end()) return std::nullopt;
    return it->second;
  }
  std::optional<fc::scenario::Point> control_center(std::string_view c) override {
    if (visible.find(c) == visible.end()) return std::nullopt;
    return fc::scenario::Point{300, 200};
  }
  bool show_screen(std::string_view s, std::string& error) override {
    if (s == "Missing") {
      error = "no such screen";
      return false;
    }
    shown.emplace_back(s);
    return true;
  }
};

struct FakeWorld final : fc::scenario::WorldProbe {
  nlohmann::json state = {{"char", {{"gold", 1000}, {"name", "Tester"}, {"keepnet", {{"count", 0}}}}}};
  std::optional<nlohmann::json> query(std::string_view ptr) override {
    nlohmann::json::json_pointer p{std::string(ptr)};
    if (!state.contains(p)) return std::nullopt;
    return state[p];
  }
};

struct FakeMessages final : fc::scenario::MessageProbe {
  std::map<std::string, std::uint64_t, std::less<>> counts{{"ZoneJoinReply", 0}, {"MoveReq", 0}};
  bool known(std::string_view n) const override { return counts.find(n) != counts.end(); }
  std::uint64_t count(std::string_view n) const override {
    auto it = counts.find(n);
    return it == counts.end() ? 0 : it->second;
  }
};

struct FakeFsm final : fc::scenario::FsmProbe {
  std::optional<int> s;
  std::optional<int> local_avatar_state() const override { return s; }
};

struct FakeChairs final : fc::scenario::ChairProbe {
  std::optional<fc::scenario::Point> chair_screen_pos(int n) override {
    if (n == 3) return fc::scenario::Point{640, 480};
    return std::nullopt;
  }
};

// Polls the input like the state update does after the runner step.
void poll(FakeHost& h) {
  h.in.acquire_all();
  h.in.poll();
}

}  // namespace

TEST_CASE("unit.scenario.parse", "[unit]") {
  fc::scenario::Script s;
  std::string err;
  REQUIRE(fc::scenario::parse("# comment\r\nwait 3\r\n\r\n  shot p0_clear   # trailing\nquit", s, err));
  REQUIRE(s.commands.size() == 3);
  REQUIRE(s.commands[0].kind == Command::Kind::Wait);
  REQUIRE(s.commands[0].frames == 3);
  REQUIRE(s.commands[0].line == 2);
  REQUIRE(s.commands[1].kind == Command::Kind::Shot);
  REQUIRE(s.commands[1].name == "p0_clear");
  REQUIRE(s.commands[1].line == 4);
  REQUIRE(s.commands[2].kind == Command::Kind::Quit);
  REQUIRE(s.commands[2].line == 5);

  REQUIRE(fc::scenario::parse("", s, err));
  REQUIRE(s.commands.empty());
}

TEST_CASE("unit.scenario.parse_all_commands", "[unit]") {
  fc::scenario::Script s;
  std::string err;
  const char* text =
      "wait 1\n"
      "waitstate 4 300\n"
      "waitmsg ZoneJoinReply\n"
      "move 10 20\n"
      "click 30 40 right\n"
      "key DIK_SPACE\n"
      "key lalt down\n"
      "type Tester One\n"
      "circle 512 400 60 2.5 600\n"
      "flick -5 120 6\n"
      "ui click FlCMapSelectReady\n"
      "ui show MapSelect\n"
      "chair 3 left\n"
      "state 7\n"
      "expect state 7\n"
      "expect ui FlCInventory hidden\n"
      "expect world /char/gold >= 100\n"
      "expect world /char/name == \"Tester\"\n"
      "expect fsm 2\n"
      "shot a\n"
      "quit\n";
  INFO(err);
  REQUIRE(fc::scenario::parse(text, s, err));
  REQUIRE(s.commands.size() == 21);
  const auto& c = s.commands;
  REQUIRE(c[1].kind == Command::Kind::WaitState);
  REQUIRE(c[1].n == 4);
  REQUIRE(c[1].timeout == 300);
  REQUIRE(c[2].timeout == fc::scenario::kDefaultTimeoutFrames);
  REQUIRE(c[4].button == MouseButton::Right);
  REQUIRE(c[5].key == dik::SPACE);
  REQUIRE(c[5].key_action == Command::KeyAction::Tap);
  REQUIRE(c[6].key == dik::LMENU);
  REQUIRE(c[6].key_action == Command::KeyAction::Down);
  REQUIRE(c[7].text == "Tester One");
  REQUIRE(c[8].radius == 60.0);
  REQUIRE(c[8].turns == 2.5);
  REQUIRE(c[8].frames == 600);
  REQUIRE(c[9].x == -5);
  REQUIRE(c[10].kind == Command::Kind::UiClick);
  REQUIRE(c[11].kind == Command::Kind::UiShow);
  REQUIRE(c[12].n == 3);
  REQUIRE(c[16].op == fc::scenario::Compare::Ge);
  REQUIRE(c[16].name == "/char/gold");
  REQUIRE(c[16].text == "100");
  REQUIRE(c[17].text == "\"Tester\"");
}

TEST_CASE("unit.scenario.parse_errors", "[unit]") {
  fc::scenario::Script s;
  std::string err;
  REQUIRE_FALSE(fc::scenario::parse("wait\n", s, err));
  REQUIRE(err.starts_with("line 1:"));
  REQUIRE_FALSE(fc::scenario::parse("wait -1", s, err));
  REQUIRE_FALSE(fc::scenario::parse("wait 3x", s, err));
  REQUIRE_FALSE(fc::scenario::parse("shot ../evil", s, err));
  REQUIRE_FALSE(fc::scenario::parse("quit now", s, err));
  REQUIRE_FALSE(fc::scenario::parse("wait 1\nfrobnicate 10 10", s, err));
  REQUIRE(err.starts_with("line 2: unknown command 'frobnicate'"));
  REQUIRE_FALSE(fc::scenario::parse("key DIK_NOPE", s, err));
  REQUIRE(err.find("unknown key") != std::string::npos);
  REQUIRE_FALSE(fc::scenario::parse("key DIK_SPACE sideways", s, err));
  REQUIRE_FALSE(fc::scenario::parse("state 9", s, err));
  REQUIRE_FALSE(fc::scenario::parse("state 0", s, err));
  REQUIRE_FALSE(fc::scenario::parse("waitstate 2 0", s, err));
  REQUIRE_FALSE(fc::scenario::parse("click 1 2 sideways", s, err));
  REQUIRE_FALSE(fc::scenario::parse("circle 1 2 3 4 0", s, err));
  REQUIRE_FALSE(fc::scenario::parse("expect world char/gold == 1", s, err));
  REQUIRE(err.find("JSON pointer") != std::string::npos);
  REQUIRE_FALSE(fc::scenario::parse("expect world /char/gold ~ 1", s, err));
  REQUIRE_FALSE(fc::scenario::parse("expect ui X shown", s, err));
  REQUIRE_FALSE(fc::scenario::parse("expect banana 1", s, err));
  REQUIRE_FALSE(fc::scenario::parse("ui poke X", s, err));
  REQUIRE_FALSE(fc::scenario::parse("type", s, err));
}

// `wait N` lets exactly N frames pass; the next command runs on frame N.
TEST_CASE("unit.scenario.runner_frames", "[unit]") {
  FakeHost h;
  auto r = make("wait 2\nshot a\nshot b\nwait 1\nquit\nshot never");
  auto f0 = r.step(h);
  REQUIRE(f0.shots.empty());
  REQUIRE_FALSE(f0.quit);
  auto f1 = r.step(h);
  REQUIRE(f1.shots.empty());
  auto f2 = r.step(h);
  REQUIRE(f2.shots == std::vector<std::string>{"a", "b"});
  REQUIRE_FALSE(f2.quit);
  auto f3 = r.step(h);
  REQUIRE(f3.shots.empty());
  REQUIRE(f3.quit);
  REQUIRE(r.finished());
}

TEST_CASE("unit.scenario.shot_then_quit_same_frame", "[unit]") {
  FakeHost h;
  auto r = make("shot x\nquit");
  auto f0 = r.step(h);
  REQUIRE(f0.shots == std::vector<std::string>{"x"});
  REQUIRE(f0.quit);
}

TEST_CASE("unit.scenario.state_waitstate_expect", "[unit]") {
  FakeHost h;
  h.active = 1;
  auto r = make("expect state 1\nstate 2\nwaitstate 2 5\nexpect state 2\nshot done");
  auto f0 = r.step(h);  // expect ok, state 2 requested, waitstate blocks
  REQUIRE_FALSE(f0.failed);
  REQUIRE(h.requested == std::vector<int>{2});
  REQUIRE(f0.log.size() == 3);
  REQUIRE(f0.log[1] == "Scenario line 2: state 2 (frame 0)");
  auto f1 = r.step(h);
  REQUIRE(f1.shots.empty());
  h.active = 2;  // the app's tick switched states
  auto f2 = r.step(h);
  REQUIRE_FALSE(f2.failed);
  REQUIRE(f2.shots == std::vector<std::string>{"done"});
  REQUIRE(r.finished());
}

TEST_CASE("unit.scenario.waitstate_timeout_fails", "[unit]") {
  FakeHost h;
  h.active = 1;
  auto r = make("waitstate 4 3\nquit");
  for (int i = 0; i < 3; ++i) REQUIRE_FALSE(r.step(h).failed);
  auto f = r.step(h);
  REQUIRE(f.failed);
  REQUIRE(f.error.find("timeout after 3 frames") != std::string::npos);
  REQUIRE(f.error.starts_with("line 1:"));
  REQUIRE(r.failed());
}

TEST_CASE("unit.scenario.expect_state_failure", "[unit]") {
  FakeHost h;
  h.active = 2;
  auto r = make("expect state 4\nquit");
  auto f = r.step(h);
  REQUIRE(f.failed);
  REQUIRE_FALSE(f.quit);
  REQUIRE(f.error.find("active state is 2, expected 4") != std::string::npos);
}

TEST_CASE("unit.scenario.key_tap_and_hold", "[unit]") {
  FakeHost h;
  auto r = make("key DIK_SPACE\nkey DIK_LALT down\nwait 1\nkey DIK_LALT up\nquit");
  r.step(h);  // frame 0: space down
  poll(h);
  REQUIRE(h.in.keyboard().is_down(dik::SPACE));
  REQUIRE_FALSE(h.in.keyboard().pressed(dik::SPACE));  // still down: no edge yet
  r.step(h);  // frame 1: space up
  poll(h);
  REQUIRE_FALSE(h.in.keyboard().is_down(dik::SPACE));
  REQUIRE(h.in.keyboard().pressed(dik::SPACE));  // release edge
  REQUIRE_FALSE(h.in.keyboard().pressed(dik::SPACE));
  auto msgs = h.in.take_key_messages();
  REQUIRE(msgs.size() == 1);
  REQUIRE(msgs[0] == dik::SPACE);
  r.step(h);  // frame 2: alt down + wait
  poll(h);
  REQUIRE(h.in.keyboard().is_down(dik::LMENU));
  auto f3 = r.step(h);  // frame 3: alt up + quit
  poll(h);
  REQUIRE_FALSE(h.in.keyboard().is_down(dik::LMENU));
  REQUIRE(f3.quit);
}

TEST_CASE("unit.scenario.move_click", "[unit]") {
  FakeHost h;
  h.in.mouse().set_bounds(0, 0, 1024, 768, 0, 1000);
  auto r = make("move 100 50\nclick 110 70\nshot after");
  r.step(h);  // frame 0: move
  poll(h);
  REQUIRE(h.in.cursor_x() == 100);
  REQUIRE(h.in.mouse().x() == 100);
  REQUIRE(h.in.mouse().dx() == 100);
  REQUIRE(h.in.mouse().dy() == 50);
  r.step(h);  // frame 1: click down at (110, 70)
  poll(h);
  REQUIRE(h.in.mouse().button(MouseButton::Left) == 0x80);
  REQUIRE(h.in.mouse().dx() == 10);
  REQUIRE_FALSE(h.in.mouse().clicked(MouseButton::Left));
  auto f2 = r.step(h);  // frame 2: button up
  poll(h);
  REQUIRE(h.in.mouse().button(MouseButton::Left) == 0);
  REQUIRE(h.in.mouse().clicked(MouseButton::Left));
  REQUIRE(f2.shots.empty());
  auto f3 = r.step(h);  // frame 3: next command
  REQUIRE(f3.shots == std::vector<std::string>{"after"});
}

TEST_CASE("unit.scenario.circle_and_flick", "[unit]") {
  FakeHost h;
  h.in.mouse().set_bounds(-10000, -10000, 10000, 10000, 0, 1000);
  auto r = make("move 160 100\ncircle 100 100 60 1 4\nflick 0 40 4\nquit");
  r.step(h);  // move to angle 0 of the circle
  poll(h);
  // one turn in 4 frames, clockwise on screen (y down): (100,160) (40,100) (100,40) (160,100)
  const int want[4][2] = {{100, 160}, {40, 100}, {100, 40}, {160, 100}};
  for (auto& p : want) {
    r.step(h);
    poll(h);
    REQUIRE(h.in.cursor_x() == p[0]);
    REQUIRE(h.in.cursor_y() == p[1]);
  }
  REQUIRE(h.in.mouse().x() == 160);  // DirectInput position followed the relative motion
  for (int i = 1; i <= 4; ++i) {
    r.step(h);
    poll(h);
    REQUIRE(h.in.cursor_y() == 100 + 10 * i);
    REQUIRE(h.in.mouse().dy() == 10);
  }
  REQUIRE(r.step(h).quit);
}

TEST_CASE("unit.scenario.type_one_char_per_frame", "[unit]") {
  FakeHost h;
  auto r = make("type Hi \xED\x95\x9C\nquit");  // "Hi 한"
  r.step(h);
  REQUIRE(h.in.take_text() == "H");
  r.step(h);
  REQUIRE(h.in.take_text() == "i");
  r.step(h);
  REQUIRE(h.in.take_text() == " ");
  r.step(h);
  REQUIRE(h.in.take_text() == "\xED\x95\x9C");
  REQUIRE(r.step(h).quit);
}

TEST_CASE("unit.scenario.probes_missing_fail_cleanly", "[unit]") {
  const char* cmds[] = {"expect ui X visible", "expect world /a == 1", "expect fsm 2",
                        "waitmsg ZoneJoinReply", "ui click X", "ui show MapSelect", "chair 1"};
  for (const char* c : cmds) {
    FakeHost h;
    auto r = make(c);
    auto f = r.step(h);
    INFO(c);
    REQUIRE(f.failed);
    REQUIRE(f.error.find("not available yet") != std::string::npos);
  }
}

TEST_CASE("unit.scenario.probes_wired", "[unit]") {
  FakeHost h;
  FakeUi ui;
  ui.visible = {{"FlCInventory", false}, {"FlCMainPannel", true}};
  FakeWorld world;
  FakeMessages msgs;
  FakeFsm fsm;
  fsm.s = 2;
  FakeChairs chairs;
  fc::scenario::Probes p;
  p.ui = &ui;
  p.world = &world;
  p.messages = &msgs;
  p.fsm = &fsm;
  p.chairs = &chairs;

  auto r = make(
      "ui show MapSelect\n"
      "expect ui FlCInventory hidden\n"
      "expect ui FlCMainPannel visible\n"
      "expect world /char/gold > 999\n"
      "expect world /char/gold == 1000\n"
      "expect world /char/name == Tester\n"
      "expect world /char/keepnet/count < 1\n"
      "expect fsm 2\n"
      "ui click FlCMainPannel\n"
      "chair 3\n"
      "waitmsg ZoneJoinReply 10\n"
      "shot ok");
  r.set_probes(p);
  auto f0 = r.step(h);  // through `ui click` (busy 2 frames)
  INFO(f0.error);
  REQUIRE_FALSE(f0.failed);
  REQUIRE(ui.shown == std::vector<std::string>{"MapSelect"});
  REQUIRE(h.in.cursor_x() == 300);
  r.step(h);            // ui click: button up
  auto f2 = r.step(h);  // chair 3: click at (640, 480)
  REQUIRE(h.in.cursor_x() == 640);
  REQUIRE(f2.log.back() == "Scenario: chair 3 at (640, 480)");
  r.step(h);            // chair: button up
  auto f4 = r.step(h);  // waitmsg blocks
  REQUIRE(f4.shots.empty());
  msgs.counts["ZoneJoinReply"] = 1;
  auto f5 = r.step(h);
  REQUIRE(f5.shots == std::vector<std::string>{"ok"});

  // A message that arrived before `waitmsg` started still counts (not yet consumed),
  // but each arrival satisfies only one waitmsg.
  FakeHost h2;
  msgs.counts["MoveReq"] = 1;
  auto r2 = make("waitmsg MoveReq\nshot first\nwaitmsg MoveReq 2\nshot second");
  r2.set_probes(p);
  REQUIRE(r2.step(h2).shots == std::vector<std::string>{"first"});  // second waitmsg starts
  REQUIRE_FALSE(r2.step(h2).failed);                                 // waited 1 frame
  REQUIRE(r2.step(h2).failed);  // waited 2 frames: timeout, no second MoveReq

  FakeHost h3;
  auto r3 = make("expect world /char/gold < 5");
  r3.set_probes(p);
  auto f = r3.step(h3);
  REQUIRE(f.failed);
  REQUIRE(f.error.find("/char/gold is 1000, expected < 5") != std::string::npos);
  auto r4 = make("expect world /char/missing == 1");
  r4.set_probes(p);
  REQUIRE(r4.step(h3).failed);
  auto r5 = make("ui show Missing");
  r5.set_probes(p);
  REQUIRE(r5.step(h3).error.find("no such screen") != std::string::npos);
}

TEST_CASE("unit.scenario.finish_after_app_quit", "[unit]") {
  {
    FakeHost h;
    h.active = 7;
    auto r = make("state 8\nwaitstate 8\nexpect state 8\nquit");
    r.step(h);  // requests 8, blocks
    h.active = 8;
    auto fin = r.finish_after_app_quit(h);
    REQUIRE_FALSE(fin.failed);
    REQUIRE(fin.quit);
  }
  {
    FakeHost h;
    h.active = 7;
    auto r = make("state 8\nwaitstate 8\nshot never");
    r.step(h);
    h.active = 8;
    auto fin = r.finish_after_app_quit(h);
    REQUIRE(fin.failed);
    REQUIRE(fin.error.find("quit before this command ran") != std::string::npos);
  }
  {
    FakeHost h;
    h.active = 7;
    auto r = make("wait 100");
    r.step(h);
    REQUIRE(r.finish_after_app_quit(h).failed);
  }
}

// Q1: `repeat <n> ... end` (nested, 0 = forever) and `circle ... until <MessageName>`.
TEST_CASE("unit.scenario.repeat_blocks", "[unit]") {
  fc::scenario::Script s;
  std::string err;
  REQUIRE_FALSE(fc::scenario::parse("repeat 2\nwait 1\n", s, err));
  REQUIRE(err.find("without end") != std::string::npos);
  REQUIRE_FALSE(fc::scenario::parse("end\n", s, err));
  REQUIRE_FALSE(fc::scenario::parse("repeat -1\nend\n", s, err));

  FakeHost h;
  auto r = make("repeat 2\nshot a\nrepeat 3\nshot b\nend\nend\nshot c\nquit");
  auto f = r.step(h);  // all D = 0: one frame
  REQUIRE(f.shots == std::vector<std::string>{"a", "b", "b", "b", "a", "b", "b", "b", "c"});
  REQUIRE(f.quit);

  // repeat 0 runs until something else ends the run (here: 5 frames of `wait 1`).
  FakeHost h2;
  auto r2 = make("repeat 0\nwait 1\nshot x\nend\nquit");
  int shots = 0;
  for (int i = 0; i < 5; ++i) shots += static_cast<int>(r2.step(h2).shots.size());
  REQUIRE(shots == 4);
  REQUIRE_FALSE(r2.finished());
}

TEST_CASE("unit.scenario.circle_until_message", "[unit]") {
  FakeHost h;
  h.in.mouse().set_bounds(-10000, -10000, 10000, 10000, 0, 1000);
  FakeMessages msgs;
  fc::scenario::Probes p;
  p.messages = &msgs;
  fc::scenario::Script s;
  std::string err;
  REQUIRE_FALSE(fc::scenario::parse("circle 1 2 3 4 5 until", s, err));
  REQUIRE_FALSE(fc::scenario::parse("circle 1 2 3 4 5 when MoveReq", s, err));
  auto r = make("circle 100 100 60 100 1000 until MoveReq\nwaitmsg MoveReq 1\nshot done");
  r.set_probes(p);
  for (int i = 0; i < 10; ++i) REQUIRE(r.step(h).shots.empty());
  msgs.counts["MoveReq"] = 1;  // arrives: the circle ends, waitmsg consumes the same arrival
  auto f = r.step(h);
  REQUIRE_FALSE(f.failed);
  REQUIRE(f.shots == std::vector<std::string>{"done"});
}

TEST_CASE("unit.scenario.if_blocks", "[unit]") {
  fc::scenario::Script s;
  std::string err;
  REQUIRE_FALSE(fc::scenario::parse("if /char/gold > 1\nshot a\n", s, err));
  REQUIRE_FALSE(fc::scenario::parse("if char/gold > 1\nend\n", s, err));
  REQUIRE_FALSE(fc::scenario::parse("if /char/gold ~ 1\nend\n", s, err));
  FakeHost h;
  FakeWorld world;
  fc::scenario::Probes p;
  p.world = &world;
  auto r = make(
      "repeat 2\n"
      "if /char/gold > 999\nshot rich\nif /char/name == \"Tester\"\nshot named\nend\nend\n"
      "if /char/gold < 5\nshot poor\nend\n"
      "if /char/missing == 1\nshot never\nend\n"
      "end\nquit");
  r.set_probes(p);
  auto f = r.step(h);
  REQUIRE_FALSE(f.failed);
  REQUIRE(f.shots == std::vector<std::string>{"rich", "named", "rich", "named"});
  REQUIRE(f.quit);
}
