// Millisecond clock for the network layer.
//
// The original send limiter reads timeGetTime(), a 32-bit millisecond counter
// that wraps; differences are taken in unsigned 32-bit arithmetic. Tests use FakeClock.
#pragma once

#include <cstdint>

namespace fc::net {

class Clock {
 public:
  virtual ~Clock() = default;
  virtual std::uint32_t now_ms() const = 0;
};

// Milliseconds since the first call, from std::chrono::steady_clock (timeGetTime stand-in).
class SystemClock final : public Clock {
 public:
  std::uint32_t now_ms() const override;
  static const SystemClock& instance();
};

class FakeClock final : public Clock {
 public:
  explicit FakeClock(std::uint32_t start_ms = 0) : now_(start_ms) {}
  std::uint32_t now_ms() const override { return now_; }
  void set(std::uint32_t ms) { now_ = ms; }
  void advance(std::uint32_t ms) { now_ += ms; }

 private:
  std::uint32_t now_;
};

}  // namespace fc::net
