// The game clock object, advanced once per frame by FLApp::Run.
//
// Start(hour, minute): called by the ServerListNotify handler with
//   the tm_hour / tm_min of the server time in the message (push order).
// Reset (also the static initializer).
// Advance(dt): if running, elapsed (+8) += dt.
// Readers (time of day, sky) arrive with G6; W2 calls start().
#pragma once

namespace fc {

class ServerClock {
 public:
  void start(int hour, int minute) {
    hour_ = hour;
    minute_ = minute;
    elapsed_ = 0.0f;
    running_ = 1;
  }
  void reset() {
    elapsed_ = 0.0f;
    running_ = 0;
  }
  // (float, as the original: the elapsed time is a 32-bit float)
  void advance(float dt) {
    if (running_ != 0) elapsed_ = dt + elapsed_;
  }

  int hour() const { return hour_; }
  int minute() const { return minute_; }
  float elapsed() const { return elapsed_; }// seconds since start()
  bool running() const { return running_ != 0; }

 private:
  int hour_ = 0;
  int minute_ = 0;
  float elapsed_ = 0.0f;
  int running_ = 0;
};

}  // namespace fc
