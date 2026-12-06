// State 2 procedure. Map Select screen, MapSelect.mpd (phase G2). Init, Update.
//
// ctor (0x128 bytes).
// W2 ports the connection bookkeeping: the slot click sets "waiting for the game
// server"; Update counts while waiting and shows "You have been
// disconnected" (box 0x2089000, text 0x3A) every 30 s without an answer. MyCharListNotify sets
// after which a second click does not reconnect.
// G2: Init switches the UI to state 2 (Map Select); the cursor
// G3 and the BGM (S1) belong to other phases.
#pragma once

#include "fl_main/procs/proc.h"

namespace fc {

class FrontEnd;

class ServerChoiceProc final : public Proc {
 public:
  ServerChoiceProc() = default;
  explicit ServerChoiceProc(FrontEnd* front) : front_(front) {}
  const char* name() const override { return "ServerChoiceProc"; }
  bool init() override;
  void update(float dt) override;

  void set_waiting(int on) { waiting_ = on; }
  void set_char_list_received(int on) { char_list_ = on; }
  int char_list_received() const { return char_list_; }
  int waiting() const { return waiting_; }
  float wait_time() const { return wait_time_; }

 private:
  FrontEnd* front_ = nullptr;
  float wait_time_ = 0.0f;
  int waiting_ = 0;
  int char_list_ = 0;
};

}  // namespace fc
