// What the front-screen procs (GameStart, ServerChoice, CharChoice) need from the client session
// (W2) and the front screens (G2, fl_main/front_screens).
// fl_main/client_session implements it; procs built without one (FLApp::default_proc, the G1
// tests) do nothing.
#pragma once

#include <cstdint>

namespace fc {

class FrontEnd {
 public:
  virtual ~FrontEnd() = default;
  // connect the login socket to 127.0.0.1:4000. False on failure.
  virtual bool connect_login() = 0;
  // FLApp::SetState.
  virtual void request_state(int state) = 0;
  // FL2DUI::Broadcast.
  virtual void ui_broadcast(std::uint32_t msg, int a, int b, int c) = 0;
  // the UI state (2 Map Select, 4 character select, 7 in-game). G2.
  virtual void request_ui_state(int state) { (void)state; }
  // the frame clear colour (FLApp). G2.
  virtual void set_background_color(std::uint32_t argb) { (void)argb; }
  // +200: the background page goes away. G2.
  virtual void release_background() {}
};

}  // namespace fc
