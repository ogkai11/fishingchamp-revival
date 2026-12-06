#include "engine/core/timer.h"

#include <windows.h>

namespace fc {

FrameTimer::FrameTimer() {
  LARGE_INTEGER f{}, now{};
  if (QueryPerformanceFrequency(&f) && f.QuadPart > 0) {
    freq_ = f.QuadPart;
    QueryPerformanceCounter(&now);
    last_ = now.QuadPart;
  } else {
    freq_ = 1000;  // GetTickCount fallback, milliseconds
    last_ = static_cast<std::int64_t>(GetTickCount64());
  }
}

double FrameTimer::tick() {
  std::int64_t now = 0;
  if (freq_ == 1000) {
    now = static_cast<std::int64_t>(GetTickCount64());
  } else {
    LARGE_INTEGER n{};
    QueryPerformanceCounter(&n);
    now = n.QuadPart;
  }
  double real_dt = static_cast<double>(now - last_) / static_cast<double>(freq_);
  last_ = now;
  dt_ = fixed_dt_ > 0.0 ? fixed_dt_ : real_dt;
  total_ += dt_;
  ++frame_;
  return dt_;
}

}  // namespace fc
