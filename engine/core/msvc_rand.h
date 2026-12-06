// Port of the C runtime rand()/srand() the original client uses.
//
// FishingChamp.exe imports `rand` and `srand` from MSVCRT.dll (import table,
// RE\imports.txt lines 319/394). That CRT keeps a per-thread 32-bit seed
// (initially 1) and steps it with the linear congruential generator
//     seed = seed * 214013 + 2531011;   return (seed >> 16) & 0x7FFF;
// Gameplay code that calls rand() is ported against this class, so a given
// seed reproduces the original sequence on any compiler or CRT.
#pragma once

#include <cstdint>

namespace fc {

class MsvcRand {
 public:
  static constexpr int kRandMax = 0x7FFF;  // RAND_MAX of the MSVC CRT

  constexpr MsvcRand() = default;
  constexpr explicit MsvcRand(std::uint32_t seed) : state_(seed) {}

  constexpr void srand(std::uint32_t seed) { state_ = seed; }

  // Next value in [0, 0x7FFF].
  constexpr int rand() {
    state_ = state_ * 214013u + 2531011u;
    return static_cast<int>((state_ >> 16) & 0x7FFFu);
  }

  constexpr std::uint32_t state() const { return state_; }

 private:
  std::uint32_t state_ = 1;  // the CRT's initial seed, as if srand(1)
};

}  // namespace fc
