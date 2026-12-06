#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "engine/core/log.h"
#include "fl_main/fl_app.h"

namespace dik = fc::platform::dik;
using fc::FLApp;

namespace {

using Events = std::vector<std::string>;

struct RecState final : fc::IState {
  RecState(Events& e, std::string n) : ev(e), name(std::move(n)) {}
  void begin() override { ev.push_back("begin " + name); }
  void update() override { ev.push_back("update " + name); }
  void end() override { ev.push_back("end " + name); }
  Events& ev;
  std::string name;
};

struct RecProc final : fc::Proc {
  RecProc(Events& e, int s) : ev(e), state(s) {}
  bool init() override {
    ev.push_back("init " + std::to_string(state));
    return true;
  }
  void update(float dt) override {
    ev.push_back("proc update " + std::to_string(state));
    last_dt = dt;
  }
  void release() override { ev.push_back("release " + std::to_string(state)); }
  const char* name() const override { return "RecProc"; }
  Events& ev;
  int state;
  float last_dt = 0;
};

struct RecUi final : fc::UiBus {
  struct Msg {
    std::uint32_t id;
    int a, b, c;
  };
  std::vector<Msg> msgs;
  void broadcast(std::uint32_t id, int a, int b, int c) override { msgs.push_back({id, a, b, c}); }
};

struct FakeConn final : fc::ConnectionStatus {
  bool login = false, game = false;
  bool login_alive() const override { return login; }
  bool game_alive() const override { return game; }
};

struct FakeMain final : fc::MainGameQueries {
  bool busy = false;
  bool flag100 = false;
  std::vector<int> chat;
  bool local_avatar_busy() const override { return busy; }
  bool local_avatar_flag_100() const override { return flag100; }
  void system_chat_line(int type) override { chat.push_back(type); }
};

struct World final : fc::WorldTickHook {
  Events& ev;
  explicit World(Events& e) : ev(e) {}
  void tick(float) override { ev.push_back("world tick"); }
};

// An FLApp with a recording trace and recording procs, no Sleep(100).
struct Rig {
  Events ev;
  fc::platform::Input input;
  FLApp app{input};
  Rig() {
    fc::log::set_echo(false);
    app.set_sleep_on_end(false);
    app.set_trace([this](const char* what, int s) {
      if (std::string(what) != "update") ev.push_back(std::string(what) + " state " + std::to_string(s));
    });
    app.set_proc_factory([this](int s) { return std::make_unique<RecProc>(ev, s); });
  }
};

}  // namespace

// The generic manager: a request switches on the NEXT tick, in the
// order end(old) -> begin(new) -> update(new).
TEST_CASE("unit.state_machine", "[unit]") {
  Events ev;
  RecState a(ev, "A"), b(ev, "B");
  fc::StateManager sm;
  REQUIRE(sm.idle());

  sm.request(&a);
  REQUIRE(ev.empty());  // nothing happens on request
  REQUIRE(sm.pending() == &a);
  sm.tick();
  REQUIRE(ev == Events{"begin A", "update A"});  // the idle state's end is a no-op
  ev.clear();

  sm.tick();
  REQUIRE(ev == Events{"update A"});
  ev.clear();

  sm.request(&b);
  REQUIRE(sm.is_current(&a));
  REQUIRE(ev.empty());
  sm.tick();
  REQUIRE(ev == Events{"end A", "begin B", "update B"});
  REQUIRE(sm.is_current(&b));
  ev.clear();

  // Requesting the current state does nothing.
  sm.request(&b);
  REQUIRE(sm.pending() == nullptr);
  sm.tick();
  REQUIRE(ev == Events{"update B"});
}

// FLApp::SetState + the per-state callbacks.
TEST_CASE("unit.state_machine.flapp_order", "[unit]") {
  Rig r;
  World world(r.ev);
  r.app.set_world(&world);
  REQUIRE(r.app.state() == 0);
  r.app.set_state(1);
  REQUIRE(r.app.state() == 1);         // changes at once
  REQUIRE(r.app.active_state() == 0);  // ...but nothing began yet
  REQUIRE(r.ev.empty());

  r.app.frame(0.25f);
  REQUIRE(r.ev == Events{"world tick", "begin state 1", "init 1", "proc update 1"});
  REQUIRE(r.app.active_state() == 1);
  REQUIRE(static_cast<RecProc*>(r.app.proc())->last_dt == 0.25f);
  REQUIRE(r.input.keyboard().acquired());  // in begin
  r.ev.clear();

  r.app.set_state(2);
  REQUIRE(r.app.state() == 2);
  REQUIRE(r.app.previous_state() == 1);
  REQUIRE(r.app.active_state() == 1);
  r.app.frame(0.1f);
  REQUIRE(r.ev == Events{"world tick", "end state 1", "release 1", "begin state 2", "init 2", "proc update 2"});
  REQUIRE(r.app.active_state() == 2);
  r.ev.clear();

  r.app.set_state(2);  // same state: ignored
  REQUIRE(r.app.previous_state() == 1);
  r.app.frame(0.1f);
  REQUIRE(r.ev == Events{"world tick", "proc update 2"});
  r.ev.clear();

  // 2 -> 4 -> 7 -> 8, as g1_states.fcs does through the debug command.
  for (int s : {4, 7}) {
    r.app.set_state(s);
    r.app.frame(0.1f);
    REQUIRE(r.app.active_state() == s);
  }
  REQUIRE(r.app.previous_state() == 4);
  r.ev.clear();
  r.app.set_state(8);
  r.app.frame(0.1f);
  REQUIRE(r.ev == Events{"world tick", "end state 7", "release 7", "begin state 8"});
  REQUIRE(r.app.active_state() == 8);
  REQUIRE(r.app.proc() == nullptr);
  REQUIRE(r.app.quit_requested());                // PostQuitMessage
  REQUIRE_FALSE(r.input.keyboard().acquired());
}

TEST_CASE("unit.state_machine.two_requests_in_one_frame", "[unit]") {
  Rig r;
  r.app.set_state(1);
  r.app.frame(0.1f);
  r.ev.clear();
  // Only the last request is switched to; the previous id is the one in between.
  r.app.set_state(2);
  r.app.set_state(4);
  REQUIRE(r.app.previous_state() == 2);
  r.app.frame(0.1f);
  REQUIRE(r.ev == Events{"end state 1", "release 1", "begin state 4", "init 4", "proc update 4"});
}

TEST_CASE("unit.state_machine.default_procs", "[unit]") {
  for (int s = 1; s <= 7; ++s) {
    auto p = FLApp::default_proc(s);
    REQUIRE(p != nullptr);
    REQUIRE(p->init());
  }
  REQUIRE(FLApp::default_proc(8) == nullptr);
  REQUIRE(std::string(FLApp::default_proc(7)->name()) == "MainGameProc");
}

TEST_CASE("unit.state_machine.clock_and_watchdog", "[unit]") {
  Rig r;
  RecUi ui;
  FakeConn conn;
  r.app.set_ui_bus(&ui);
  r.app.set_connections(&conn);

  // Clock only runs after Start (ServerListNotify).
  r.app.frame(0.5f);
  REQUIRE(r.app.clock().elapsed() == 0.0f);
  r.app.clock().start(13, 45);
  r.app.frame(0.5f);
  r.app.frame(0.25f);
  REQUIRE(r.app.clock().elapsed() == 0.75f);
  REQUIRE(r.app.clock().hour() == 13);

  // Watchdog: fires only when BOTH expected connections are down.
  REQUIRE(r.app.watchdog());
  r.app.set_login_expected(true);
  REQUIRE(r.app.watchdog());  // game side not expected -> still fine
  r.app.set_game_expected(true);
  conn.game = true;
  REQUIRE(r.app.watchdog());
  conn.game = false;
  REQUIRE_FALSE(r.app.watchdog());
  REQUIRE(ui.msgs.size() == 1);
  REQUIRE(ui.msgs[0].id == 0x2089000);
  REQUIRE(ui.msgs[0].a == 2);
  REQUIRE(ui.msgs[0].b == 0x3a);
}

// The F4 branch of FLApp::Run.
TEST_CASE("unit.state_machine.alt_f4_prompt", "[unit]") {
  Rig r;
  RecUi ui;
  FakeMain mg;
  r.app.set_ui_bus(&ui);
  r.app.set_main_game_queries(&mg);
  r.app.set_state(1);
  r.app.frame(0.1f);

  // F4 alone: nothing (Alt must be down in the polled keyboard state).
  r.app.handle_key_message(dik::F4);
  REQUIRE(ui.msgs.empty());

  r.input.inject_key(dik::LMENU, true);
  r.app.frame(0.1f);  // state update polls the keyboard
  r.app.handle_key_message(dik::F4);
  REQUIRE(ui.msgs.size() == 1);
  REQUIRE(ui.msgs[0].id == 0x2089901);
  REQUIRE(ui.msgs[0].a == 2);
  REQUIRE(r.app.exit_prompt_globals().pos_db5668[1] == 0x1d5);

  r.app.exit_prompt_globals().suppress_next_f4 = 1;  // swallows one
  r.app.handle_key_message(dik::F4);
  REQUIRE(ui.msgs.size() == 1);
  REQUIRE(r.app.exit_prompt_globals().suppress_next_f4 == 0);

  r.app.set_state(5);
  r.app.frame(0.1f);
  r.app.exit_prompt_globals().box_mode_db56c0 = 1;
  r.app.handle_key_message(dik::F4);
  REQUIRE(ui.msgs.back().id == 0x2089903);
  REQUIRE(ui.msgs.back().a == 1);
  r.app.exit_prompt_globals().box_mode_db56c0 = 0;

  r.app.set_state(7);
  r.app.frame(0.1f);
  r.app.handle_key_message(dik::F4);
  REQUIRE(ui.msgs.back().id == 0x2089902);
  REQUIRE(ui.msgs.back().a == 2);
  const size_t n = ui.msgs.size();
  mg.busy = true;  // fishing: chat line instead of the prompt
  r.app.handle_key_message(dik::F4);
  REQUIRE(ui.msgs.size() == n);
  REQUIRE(mg.chat == std::vector<int>{100});
}
