// W2: the non-visual parts of the GameStart / ServerChoice procs and the `front` command.
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "fl_main/front_end.h"
#include "fl_main/procs/game_start_proc.h"
#include "fl_main/procs/server_choice_proc.h"
#include "fl_main/scenario_runner.h"

namespace {

struct FakeFront final : fc::FrontEnd {
  int connects = 0;
  bool connect_ok = true;
  std::vector<int> states;
  std::vector<std::pair<std::uint32_t, int>> boxes;
  bool connect_login() override {
    ++connects;
    return connect_ok;
  }
  void request_state(int s) override { states.push_back(s); }
  void ui_broadcast(std::uint32_t msg, int, int b, int) override { boxes.push_back({msg, b}); }
};

struct FakeHost final : fc::scenario::Host {
  fc::platform::Input in;
  fc::platform::Input& input() override { return in; }
  int active_state() const override { return 1; }
  void request_state(int) override {}
};

struct FakeFrontProbe final : fc::scenario::FrontProbe {
  std::vector<std::string> calls;
  bool act(std::string_view args, std::string& error) override {
    calls.emplace_back(args);
    if (args == "fail") {
      error = "nope";
      return false;
    }
    return true;
  }
};

}  // namespace

TEST_CASE("unit.game_start_proc.intro_then_login", "[unit]") {
  // three intro images (2.7 s + 1.7 s + 1.7 s), then 2.
  FakeFront front;
  fc::GameStartProc proc(&front);
  const float dt = 1.0f / 60.0f;
  int frames = 0;
  while (front.connects == 0 && frames < 2000) {
    proc.update(dt);
    ++frames;
  }
  CHECK(front.connects == 1);
  CHECK(front.states == std::vector<int>{2});
  CHECK(frames >= 364);
  CHECK(frames <= 372);  // 6.1 s at 60 fps; each image also spends its switch frame
  CHECK(proc.image_index() == 3);
  for (int i = 0; i < 600; ++i) proc.update(dt);
  CHECK(front.connects == 1);  // connected once

  // Without a session (G1 skeleton) the proc never connects; with a failing connect it retries
  // after the next fade cycle, like the original.
  fc::GameStartProc bare;
  for (int i = 0; i < 1000; ++i) bare.update(dt);
  CHECK_FALSE(bare.connected());
  FakeFront failing;
  failing.connect_ok = false;
  fc::GameStartProc retry(&failing);
  for (int i = 0; i < 1000; ++i) retry.update(dt);
  CHECK(failing.connects >= 2);
  CHECK(failing.states.empty());
}

TEST_CASE("unit.server_choice_proc.wait_timeout", "[unit]") {
  // while waiting for the game server, every 30 s box 0x2089000 text 0x3A.
  FakeFront front;
  fc::ServerChoiceProc proc(&front);
  for (int i = 0; i < 60 * 40; ++i) proc.update(1.0f / 60.0f);
  CHECK(front.boxes.empty());  // not waiting
  proc.set_waiting(1);
  for (int i = 0; i < 60 * 31; ++i) proc.update(1.0f / 60.0f);
  REQUIRE(front.boxes.size() == 1);
  CHECK(front.boxes[0].first == 0x2089000u);
  CHECK(front.boxes[0].second == 0x3A);
  proc.set_char_list_received(1);
  CHECK(proc.char_list_received() == 1);
}

TEST_CASE("unit.scenario.front_command", "[unit]") {
  fc::scenario::Script s;
  std::string err;
  REQUIRE(fc::scenario::parse("front slot 0\nfront create 1 Tester\n", s, err));
  REQUIRE(s.commands.size() == 2);
  CHECK(s.commands[0].kind == fc::scenario::Command::Kind::Front);
  CHECK(s.commands[1].text == "create 1 Tester");
  CHECK_FALSE(fc::scenario::parse("front\n", s, err));

  FakeHost host;
  FakeFrontProbe probe;
  {
    fc::scenario::Script ok;
    REQUIRE(fc::scenario::parse("front slot 3\nfront select Bob\n", ok, err));
    fc::scenario::Runner r(std::move(ok));
    fc::scenario::Probes p;
    p.front = &probe;
    r.set_probes(p);
    const auto a = r.step(host);
    CHECK_FALSE(a.failed);
    CHECK(probe.calls == std::vector<std::string>{"slot 3", "select Bob"});
  }
  {
    fc::scenario::Script bad;
    REQUIRE(fc::scenario::parse("front fail\n", bad, err));
    fc::scenario::Runner r(std::move(bad));
    fc::scenario::Probes p;
    p.front = &probe;
    r.set_probes(p);
    CHECK(r.step(host).failed);
  }
  {
    fc::scenario::Script none;
    REQUIRE(fc::scenario::parse("front slot 1\n", none, err));
    fc::scenario::Runner r(std::move(none));
    CHECK(r.step(host).failed);  // no front end wired
  }
}
