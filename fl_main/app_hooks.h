// Interfaces FLApp calls into, filled by later phases. Each has a do-nothing default so the
// app skeleton (G1) runs on its own.
#pragma once

#include <cstdint>
#include <string>

namespace fc {

// The in-process world service (W2). PLAN §1.2 decision 5: it is ticked inside the main loop,
// before the state update, so a frame sees the replies the world produced for it.
class WorldTickHook {
 public:
  virtual ~WorldTickHook() = default;
  virtual void tick(float dt) = 0;
};

// The two client connections (W1/W2). "connection alive" on the login and the
// game connection objects, used by the watchdog.
class ConnectionStatus {
 public:
  virtual ~ConnectionStatus() = default;
  virtual bool login_alive() const = 0;
  virtual bool game_alive() const = 0;
};

// FL2DUI message bus (U1). FL2DUI::Broadcast(msg, a, b, c): forwards to the
// active UI manager, the in-game UI and the sub UI. Message ids used by FLApp:
//   0x2089000 info box (a = 2, b = GAMEINMESSAGE text id; 0x3a = disconnected)
//   0x2089901 / 0x2089902 / 0x2089903 exit prompt (states 1-4 / state 7 / state 5)
class UiBus {
 public:
  virtual ~UiBus() = default;
  virtual void broadcast(std::uint32_t msg, int a, int b, int c) = 0;
};

// FLSoundMgr (S1, fl_main/sound_mgr.h; FL_MAIN\FLSoundMgr.cpp).
// Everything does nothing by default, so code may call it before audio exists. Get it with
// FLApp::sound(). The game calls (ids are the original slot numbers, see sound_mgr.h):
//   play_effect(slot, loop) slot 0..4 GameEffect01-05, 5..0x22 FishingEffect01-30,
//                                      0x23/0x24 the two BGM streams; e.g. UI click = slot 1
//   stop_effect(slot)
//   play_sfx(i) SFX<i+1>.wav, e.g. level up = 6, grade up = 0xB
//   play_fighting(i, loop) FightingEffect<i+1>.wav (after load_fighting)
class SoundHook {
 public:
  virtual ~SoundHook() = default;
  // FLApp wiring: a proc's Init / Update ran (they call in the original).
  virtual void on_proc_init(int app_state) { (void)app_state; }
  virtual void on_proc_update(int app_state) { (void)app_state; }
  virtual bool set_sound_state(int state) { (void)state; return false; }
  virtual void play_effect(int slot, bool loop) { (void)slot; (void)loop; }
  virtual void stop_effect(int slot) { (void)slot; }
  virtual void play_stream_exclusive(int slot) { (void)slot; }
  virtual void play_sfx(int index) { (void)index; }
  virtual void load_fighting() {}
  virtual void release_fighting() {}
  virtual void play_fighting(int index, bool loop) { (void)index; (void)loop; }
  virtual void stop_fighting(int index) { (void)index; }
  virtual void bgm_fade_out() {}      // (cast start)
  virtual void on_game_hour(int hour) { (void)hour; }
  virtual void update_ambient(float game_hour) { (void)game_hour; }
  // G4b: DirectSound's Play on a buffer that is still playing changes nothing; the fight code
  // calls Play every frame for its loops (danger 0x15, fight sound 0xE, ...), so the caller asks.
  virtual bool effect_playing(int slot) const { (void)slot; return false; }
  virtual bool fighting_playing(int index) const { (void)index; return false; }
};

// What FLApp::Run needs from the main game for its F4 branch (G3/G4).
class MainGameQueries {
 public:
  virtual ~MainGameQueries() = default;
  // the local avatar exists and is busy (fishing FSM running), so
  // the exit prompt is refused.
  virtual bool local_avatar_busy() const = 0;
  // avatar (same flag tests first) [I].
  virtual bool local_avatar_flag_100() const = 0;
  // adds a system line to the chat window.
  virtual void system_chat_line(int type) = 0;
};

}  // namespace fc
