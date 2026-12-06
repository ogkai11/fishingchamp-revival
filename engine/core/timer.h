// Frame timer with the original loop's timing model.
//
// FLApp::Run (R02 §2.2): each idle iteration reads
// QueryPerformanceCounter (GetTickCount fallback), dt = (now - last) / freq,
// fps = 1 / dt. With a fixed step (--fixed-dt) every frame reports the same dt,
// which makes scenario runs reproducible.
#pragma once

#include <cstdint>

namespace fc {

class FrameTimer {
 public:
  FrameTimer();

  // A fixed step in seconds; 0 means "use the real clock".
  void set_fixed_dt(double seconds) { fixed_dt_ = seconds; }

  // Call once per frame; returns the seconds since the previous call.
  double tick();

  double dt() const { return dt_; }
  double fps() const { return dt_ > 0.0 ? 1.0 / dt_ : 0.0; }
  double total() const { return total_; }
  std::uint64_t frame() const { return frame_; }

 private:
  std::int64_t freq_ = 0;
  std::int64_t last_ = 0;
  double fixed_dt_ = 0.0;
  double dt_ = 0.0;
  double total_ = 0.0;
  std::uint64_t frame_ = 0;
};

}  // namespace fc
