#include "fl_main/fl_app.h"

#include <windows.h>

#include "engine/core/log.h"
#include "fl_main/procs/aquarium_proc.h"
#include "fl_main/procs/char_choice_proc.h"
#include "fl_main/procs/game_start_proc.h"
#include "fl_main/procs/main_game_proc.h"
#include "fl_main/procs/map_choice_proc.h"
#include "fl_main/procs/server_choice_proc.h"
#include "fl_main/procs/tutorial_proc.h"

namespace fc {

// ------------------------------------------------------------------------------ StateManager

StateManager::StateManager() : current_(&idle_), pending_(nullptr) {}

bool StateManager::request(IState* next) {
  if (current_ != next) pending_ = next;
  return true;
}

void StateManager::tick() {
  if (pending_ != nullptr) {
    current_->end();
    IState* next = pending_;
    pending_ = nullptr;
    current_ = next;
    current_->begin();
  }
  current_->update();
}

// ------------------------------------------------------------------------------------- FLApp

// One state slot + (n-1)*0x20: forwards to FLApp's callbacks for state n.
class FLApp::AppState final : public IState {
 public:
  AppState(FLApp& app, int n) : app_(app), n_(n) {}
  void begin() override { app_.begin_state(n_); }
  void update() override { app_.update_state(n_); }
  void end() override { app_.end_state(n_); }

 private:
  FLApp& app_;
  int n_;
};

const char* FLApp::state_name(int state) {
  switch (state) {
    case kGameStart: return "GameStart";
    case kServerChoice: return "ServerChoice";
    case kMapChoice: return "MapChoice";
    case kCharChoice: return "CharChoice";
    case kAquarium: return "Aquarium";
    case kTutorial: return "Tutorial";
    case kMainGame: return "MainGame";
    case kQuit: return "Quit";
    default: return "None";
  }
}

std::unique_ptr<Proc> FLApp::default_proc(int state) {
  switch (state) {
    case kGameStart: return std::make_unique<GameStartProc>();
    case kServerChoice: return std::make_unique<ServerChoiceProc>();
    case kMapChoice: return std::make_unique<MapChoiceProc>();
    case kCharChoice: return std::make_unique<CharChoiceProc>();
    case kAquarium: return std::make_unique<AquariumProc>();
    case kTutorial: return std::make_unique<TutorialProc>();
    case kMainGame: return std::make_unique<MainGameProc>();
    default: return nullptr;
  }
}

// (the parts G1 needs): state slots, ids 0, QPF timer init (FrameTimer).
FLApp::FLApp(platform::Input& input) : input_(input), proc_factory_(&FLApp::default_proc) {
  for (int i = 0; i < kStateCount; ++i) states_[i] = std::make_unique<AppState>(*this, i + 1);
}

FLApp::~FLApp() {
  if (proc_) {
    proc_->release();
    proc_.reset();
  }
}

// FLApp::SetState
void FLApp::set_state(int state) {
  const int old = state_;
  if (old == state) return;
  if (state < 1 || state > kStateCount) return;
  state_ = state;
  previous_state_ = old;
  manager_.request(states_[state - 1].get());
}

// One idle iteration FLApp::Run, after the frame time is measured.
void FLApp::frame(float dt) {
  frame_time_ = dt;                 // (Run also stores fps = 1/dt)
  if (world_) world_->tick(dt);     // PLAN §1.2 decision 5: world before the state update
  watchdog();
  manager_.tick();
  clock_.advance(frame_time_);
}

// connection watchdog.
bool FLApp::watchdog() {
  bool login_ok = true;
  bool game_ok = true;
  const bool login_alive = connections_ && connections_->login_alive();
  const bool game_alive = connections_ && connections_->game_alive();
  if (!login_alive && login_expected_ != 0) login_ok = false;
  if (!game_alive && game_expected_ != 0) game_ok = false;
  if (!login_ok && !game_ok) {
    broadcast(0x2089000, 2, 0x3a, 0);  // "You have been disconnected from the server."
    return false;
  }
  return true;
}

// message branch: VK_F4 (0x73) with keyboard IsDown(DIK_LMENU 0x38).
void FLApp::handle_key_message(platform::Dik key) {
  if (key != platform::dik::F4) return;
  if (!input_.keyboard().is_down(platform::dik::LMENU)) return;
  if (exit_globals_.suppress_next_f4 != 0) {
    exit_globals_.suppress_next_f4 = 0;
    return;
  }
  switch (state_) {
    case kGameStart:
    case kServerChoice:
    case kMapChoice:
    case kCharChoice:
      if (exit_globals_.box_mode_db56c0 == 0) {
        exit_globals_.pos_db5668[0] = 0x2d;
        exit_globals_.pos_db5668[1] = 0x1d5;
        broadcast(0x2089901, 2, 0, 0);
      } else {
        broadcast(0x2089901, 1, 0, 0);
      }
      break;
    case kAquarium: {
      int type = 1;
      if (exit_globals_.box_mode_db56c0 == 0) {
        exit_globals_.pos_db54e0[0] = 0x20;
        exit_globals_.pos_db54e0[1] = 0x131;
        type = 2;
      }
      broadcast(0x2089903, type, 0, 0);
      break;
    }
    case kMainGame: {
      // (MainGame proc) -> (local avatar) -> (busy?)
      const bool busy = main_game_ && main_game_->local_avatar_busy();
      if (!busy) {
        int type = 1;
        if (exit_globals_.box_mode_db56c0 == 0) {
          if (main_game_ && main_game_->local_avatar_flag_100()) break;
          exit_globals_.pos_db54c8[0] = 0xe;
          exit_globals_.pos_db54c8[1] = 0xe7;
          type = 2;
        }
        broadcast(0x2089902, type, 0, 0);
        break;
      }
      main_game_->system_chat_line(100);
      break;
    }
    default:
      break;
  }
}

void FLApp::broadcast(std::uint32_t msg, int a, int b, int c) {
  if (ui_) {
    ui_->broadcast(msg, a, b, c);
  } else {
    log::linef("UI message 0x{:07X} ({}, 0x{:X}, {}) - no UI yet", msg, a, b, c);
  }
}

// ------------------------------------------------------------------- state callbacks (R02 §2.3)

void FLApp::create_proc(int s) {
  proc_ = proc_factory_ ? proc_factory_(s) : nullptr;
  // S1: the procs' Init call FLSoundMgr (MainGame does it first thing).
  if (proc_) sound().on_proc_init(s);
  if (proc_ && !proc_->init()) {
    log::linef("{} init failed", proc_->name());
  }
}

// The common tail of the end callbacks: proc (Release), then delete (0).
void FLApp::release_proc() {
  if (proc_) {
    proc_->release();
    proc_.reset();
  }
}

// creates the 3D world object (0x4e4 bytes) and registers it with
// the picking/render globals; on failure logs "Initialize World FAILED!". R1/R3 fill this in.
void FLApp::create_world_scene() { world_scene_ = true; }

void FLApp::release_world_scene() { world_scene_ = false; }

void FLApp::sleep_after_release() {
  if (sleep_on_end_) Sleep(100);
}

void FLApp::begin_state(int s) {
  active_state_ = s;
  if (trace_) trace_("begin", s);
  switch (s) {
    case kGameStart:
      input_.acquire_all();
      create_world_scene();
      create_proc(s);         // new GameStartProc (0x518) -> +4
      log::line("Begin StateGameStart OK!");
      break;
    case kServerChoice:
      log::line("Begin StateServerChoice OK!");
      input_.acquire_all();
      create_proc(s);  // new ServerChoiceProc (0x128)
      break;
    case kMapChoice:
      log::line("Begin StateMapChoice OK!");
      input_.acquire_all();
      create_proc(s);  // new MapChoiceProc (0x120)
      break;
    case kCharChoice:
      input_.acquire_all();
      create_world_scene();
      create_proc(s);  // new CharChoiceProc (0x158)
      log::line("Begin StateCharChoice OK!");
      break;
    case kAquarium:  // (no log line)
      input_.acquire_all();
      create_world_scene();
      create_proc(s);  // new AquariumProc (0x8808)
      break;
    case kTutorial:  // (no log line)
      input_.acquire_all();
      create_world_scene();
      create_proc(s);  // new TutorialProc (0xa188)
      break;
    case kMainGame:
      // loading screen textures (LOADING*.BMP/TGA) and first draw [G3]
      input_.acquire_all();
      create_world_scene();
      create_proc(s);  // new MainGameProc (0x60f0); its init loads the map
      // loading screen textures released [G3]
      log::line("Begin StateMainGame OK!");
      break;
    case kQuit:
      input_.unacquire_all();
      quit_requested_ = true;  // PostQuitMessage(0)
      break;
    default:
      break;
  }
}

void FLApp::update_state(int s) {
  if (trace_) trace_("update", s);
  switch (s) {
    case kGameStart:
    case kMapChoice:
    case kTutorial:
      input_.poll();
      break;
    case kServerChoice:
    case kCharChoice:
      input_.poll();
      // PrintScreen released -> screenshot
      if (input_.keyboard().pressed(platform::dik::SYSRQ) && screenshot_) screenshot_();
      break;
    case kAquarium:
      input_.poll();
      if (auto* p = dynamic_cast<AquariumProc*>(proc_.get())) p->per_frame();
      break;
    case kMainGame:
      input_.poll();
      if (auto* p = dynamic_cast<MainGameProc*>(proc_.get())) p->per_frame();
      break;
    case kQuit:  // nop
    default:
      return;
  }
  if (proc_) proc_->update(frame_time_);
  if (proc_) sound().on_proc_update(s);   // S1: the Updates call FLSoundMgr
}

void FLApp::end_state(int s) {
  if (trace_) trace_("end", s);
  switch (s) {
    case kGameStart:
      release_proc();
      release_world_scene();
      sleep_after_release();
      log::line("End StateGameStart OK!");
      break;
    case kServerChoice:
      release_proc();
      sleep_after_release();
      log::line("End StateServerChoice OK!");
      break;
    case kMapChoice:
      release_proc();
      sleep_after_release();
      log::line("End StateMapChoice OK!");
      break;
    case kCharChoice:
      release_proc();
      release_world_scene();
      sleep_after_release();
      log::line("End StateCharChoice OK!");
      break;
    case kAquarium:  // (shared with state 6, no log line)
    case kTutorial:
      release_proc();
      release_world_scene();
      sleep_after_release();
      break;
    case kMainGame:
      release_proc();
      release_world_scene();
      sleep_after_release();
      log::line("End StateMainGame OK!");
      break;
    case kQuit:  // nop
    default:
      break;
  }
  if (active_state_ == s) active_state_ = kNone;
}

}  // namespace fc
