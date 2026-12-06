// Arithmetic helpers that reproduce the original x86 build's integer/float behaviour
// (PLAN §1.2 decision 3, risk 13). Header only, no dependencies.
#pragma once

#include <cmath>
#include <cstdint>

#include "engine/core/msvc_rand.h"

namespace fc::fishing::orig {

// _ftol (MSVC CRT): float -> int32 with truncation toward zero. Values the
// x87 FISTP cannot represent give the "integer indefinite" 0x80000000.
inline std::int32_t ftol(double v) {
  if (!(v > -2147483649.0 && v < 2147483648.0)) return INT32_MIN;  // also NaN
  return static_cast<std::int32_t>(v);
}

// The compiler's idiom for "rand() * k / 32768" on a signed product:
//   ((p + ((p >> 31) & 0x7FFF)) >> 15)  ==  p / 32768 truncated toward zero.
inline std::int32_t mul_rand_div32768(std::int32_t r, std::int32_t k) {
  const std::int32_t p = r * k;
  return (p + ((p >> 31) & 0x7FFF)) >> 15;
}

// "rand() & 0x80000001 with the sign fix" = rand() % 2 (rand() is never negative).
inline std::int32_t rand_mod2(std::int32_t r) { return r % 2; }

// The fight-table obfuscation (R02 §5.5): stored = (v * 100) >> 2, real = (stored << 2) / 100
// (C division, truncation toward zero).
inline std::int32_t obfuscate(std::int32_t v) { return (v * 100) >> 2; }
inline std::int32_t deobfuscate(std::int32_t stored) { return (stored << 2) / 100; }

}  // namespace fc::fishing::orig
