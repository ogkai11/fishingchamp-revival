#include "fl_network/net_clock.h"

#include <chrono>

namespace fc::net {

std::uint32_t SystemClock::now_ms() const {
  static const auto start = std::chrono::steady_clock::now();
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now() - start).count();
  return static_cast<std::uint32_t>(ms);
}

const SystemClock& SystemClock::instance() {
  static const SystemClock c;
  return c;
}

}  // namespace fc::net
