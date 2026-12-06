// FLApp: the application object, its 8-state machine and the body of the main loop.
//
// FLApp ctor (0x1968 bytes), Create, Run
// SetState. The state machine is a generic manager embedded
// (ctor, tick, request, is-current)
// driving 8 state objects (stride 0x20; +8 begin, update, end).
//
// Behaviour kept from the original:
//   * SetState only records the request (current/previous ids change at once); the state
//     objects switch on the next tick: end(old) -> begin(new) -> update(new), same tick.
//   * Requesting the current state again does nothing.
//   * Each state's begin/update/end does what the original callbacks do, in the same order,
//     including the log lines ("Begin StateGameStart OK!" ...), input acquire/poll, the
//     per-state proc object and the 100 ms Sleep after a proc is released.
//   * State 8 (Quit) unacquires input and posts the quit message.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "engine/platform/input.h"
#include "fl_main/app_hooks.h"
#include "fl_main/procs/proc.h"
#include "fl_main/server_clock.h"

namespace fc {

// One state of the generic state manager (the original stores a this pointer and three
// pointer-to-member callbacks per state).
class IState {
 public:
  virtual ~IState() = default;
  virtual void begin() = 0;
  virtual void update() = 0;
  virtual void end() = 0;
};

// state manager: +4 current, +8 pending, a built-in
// idle state (callbacks /880/890) that is current at start.
class StateManager {
 public:
  StateManager();
  // if `next` is not the current state, it becomes the pending one.
  // (Requesting the current state while another is pending leaves that one pending.)
  bool request(IState* next);
  // if a state is pending: current.end(), switch, new.begin(). Then
  // current.update(), every tick.
  void tick();
  bool is_current(const IState* s) const { return current_ == s; }
  IState* current() const { return current_; }
  IState* pending() const { return pending_; }
  bool idle() const { return current_ == &idle_; }

 private:
  class IdleState final : public IState {
   public:
    void begin() override {}
    void update() override {}
    void end() override {}
  };
  IdleState idle_;
  IState* current_ = nullptr;    // +4
  IState* pending_ = nullptr;    // +8
};

class FLApp {
 public:
  // The 8 states (R02 §2.3). Names follow the original log lines where they exist.
  enum State : int {
    kNone = 0,
    kGameStart = 1,
    kServerChoice = 2,
    kMapChoice = 3,
    kCharChoice = 4,
    kAquarium = 5,
    kTutorial = 6,
    kMainGame = 7,
    kQuit = 8,
  };
  static constexpr int kStateCount = 8;
  static const char* state_name(int state);

  // Builds the proc object a state's begin creates (1..7). The default builds the G1
  // skeleton procs (fl_main/procs); tests and later phases can replace it.
  using ProcFactory = std::function<std::unique_ptr<Proc>(int state)>;
  static std::unique_ptr<Proc> default_proc(int state);

  // Callback trace for tests and the debug log: ("begin" | "update" | "end", state).
  using Trace = std::function<void(const char* what, int state)>;

  explicit FLApp(platform::Input& input);
  FLApp(const FLApp&) = delete;
  FLApp& operator=(const FLApp&) = delete;
  ~FLApp();

  // --- wiring (all optional) ----------------------------------------------------------
  void set_proc_factory(ProcFactory f) { proc_factory_ = std::move(f); }
  void set_ui_bus(UiBus* ui) { ui_ = ui; }
  void set_world(WorldTickHook* world) { world_ = world; }
  void set_connections(ConnectionStatus* c) { connections_ = c; }
  void set_main_game_queries(MainGameQueries* q) { main_game_ = q; }
  // S1: FLSoundMgr. sound() is a do-nothing object until one is set.
  void set_sound(SoundHook* s) { sound_ = s; }
  SoundHook& sound() { return sound_ ? *sound_ : null_sound_; }
  void set_trace(Trace t) { trace_ = std::move(t); }
  // Sleep(100) after a proc is released in the end callbacks. Tests turn it off.
  void set_sleep_on_end(bool on) { sleep_on_end_ = on; }
  // Called when PrintScreen is released in states 2 and 4.
  void set_screenshot_handler(std::function<void()> f) { screenshot_ = std::move(f); }

  // --- state machine --------------------------------------------------------------------
  // FLApp::SetState. Values outside 1..8 are ignored (the original switch
  // has no default either: it would record the id but request no state object).
  void set_state(int state);
  // the id last requested (changes at once, before the switch happens).
  int state() const { return state_; }
  // the id before the last request ("go back").
  int previous_state() const { return previous_state_; }
  // The state whose begin has run (what the player sees); 0 before the first tick.
  int active_state() const { return active_state_; }
  // the current proc object (nullptr between end and the next begin, or in state 8).
  Proc* proc() const { return proc_.get(); }
  // Releases the current proc (then delete) without a state change: the app is
  // shutting down and the proc's resources (G2: preview avatars, UI pages) go first.
  void release_current_proc() { release_proc(); }
  // state to return to after ZoneExitReply, set by later phases.
  int return_state() const { return return_state_; }
  void set_return_state(int s) { return_state_ = s; }

  // --- main loop body ---------------------------------------------------------------------
  // One idle iteration of FLApp::Run after the frame time is known:
  //   world tick (W2) -> connection watchdog -> state tick
  //   -> clock. Rendering is done by the caller afterwards.
  void frame(float dt);
  // one state manager tick right now. The ZoneJoinReply
  // handler switches to state 7 this way, inside the network handler (W2).
  void state_tick() { manager_.tick(); }
  // FL2DUI::Broadcast through the UI bus, or a log line until U1 (W2 handlers).
  void ui_broadcast(std::uint32_t msg, int a, int b, int c) { broadcast(msg, a, b, c); }
  // The message branch of Run: called for every key-down message, before frame().
  // wParam == VK_F4 while DIK_LMENU is down -> exit prompt for the state.
  void handle_key_message(platform::Dik key);
  // PostQuitMessage was called (state 8 begin).
  bool quit_requested() const { return quit_requested_; }

  // the frame time FLApp::Run stored (float).
  float frame_time() const { return frame_time_; }

  // watchdog: true while at least one expected connection is alive.
  // "login connection expected" / "game connection expected".
  bool watchdog();
  void set_login_expected(bool on) { login_expected_ = on ? 1 : 0; }
  void set_game_expected(bool on) { game_expected_ = on ? 1 : 0; }

  ServerClock& clock() { return clock_; }
  platform::Input& input() { return input_; }

  // Globals the F4 branch reads (owned by the UI in the original; U1 sets them).
  struct ExitPromptGlobals {
    int suppress_next_f4 = 0;  // one-shot, swallows one F4 message
    int box_mode_db56c0 = 0;   // 0 -> type 2 box at a fixed position, else type 1 [?]
    int pos_db5668[2] = {0, 0};  // states 1-4 box position (0x2d, 0x1d5)
    int pos_db54e0[2] = {0, 0};  // state 5 box position (0x20, 0x131)
    int pos_db54c8[2] = {0, 0};  // state 7 box position (0xe, 0xe7)
  };
  ExitPromptGlobals& exit_prompt_globals() { return exit_globals_; }

 private:
  class AppState;

  void begin_state(int s);
  void update_state(int s);
  void end_state(int s);
  void create_proc(int s);
  void release_proc();
  void create_world_scene();
  void release_world_scene();
  void sleep_after_release();
  void broadcast(std::uint32_t msg, int a, int b, int c);

  platform::Input& input_;
  StateManager manager_;
  std::array<std::unique_ptr<AppState>, kStateCount> states_;
  int state_ = kNone;
  int previous_state_ = kNone;
  int active_state_ = kNone;
  int return_state_ = kNone;
  int login_expected_ = 0;
  int game_expected_ = 0;
  std::unique_ptr<Proc> proc_;
  bool world_scene_ = false;   // (scene object made; R1/R3 fill it in)
  bool quit_requested_ = false;
  float frame_time_ = 0.0f;
  ServerClock clock_;
  ExitPromptGlobals exit_globals_;

  ProcFactory proc_factory_;
  UiBus* ui_ = nullptr;
  WorldTickHook* world_ = nullptr;
  ConnectionStatus* connections_ = nullptr;
  MainGameQueries* main_game_ = nullptr;
  SoundHook* sound_ = nullptr;
  SoundHook null_sound_;
  Trace trace_;
  bool sleep_on_end_ = true;
  std::function<void()> screenshot_;
};

}  // namespace fc
