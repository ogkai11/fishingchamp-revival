#include <catch2/catch_test_macros.hpp>

#include <cstdlib>

#include "engine/core/msvc_rand.h"

// The first values of the MSVC CRT after srand(1) (also the state before any srand call).
TEST_CASE("unit.msvc_rand.known_sequence_seed_1", "[unit]") {
  fc::MsvcRand r;
  const int expected[] = {41, 18467, 6334, 26500, 19169, 15724, 11478, 29358, 26962, 24464};
  for (int v : expected) REQUIRE(r.rand() == v);

  fc::MsvcRand r2;
  r2.srand(1);
  REQUIRE(r2.rand() == 41);
}

// The port must match this build's CRT rand() bit for bit (same LCG as MSVCRT.dll, which the
// original imports). Tested over several seeds and many draws.
TEST_CASE("unit.msvc_rand.matches_crt_rand", "[unit]") {
  static_assert(RAND_MAX == fc::MsvcRand::kRandMax);
  const unsigned seeds[] = {0u, 1u, 2u, 12345u, 0x7FFFFFFFu, 0xDEADBEEFu, 0xFFFFFFFFu};
  for (unsigned seed : seeds) {
    std::srand(seed);
    fc::MsvcRand r(seed);
    for (int i = 0; i < 10000; ++i) {
      const int crt = std::rand();
      const int ours = r.rand();
      if (crt != ours) FAIL("seed " << seed << " draw " << i << ": crt " << crt << " ours " << ours);
    }
  }
  SUCCEED();
}

TEST_CASE("unit.msvc_rand.constexpr", "[unit]") {
  constexpr int first = [] {
    fc::MsvcRand r(1);
    return r.rand();
  }();
  STATIC_REQUIRE(first == 41);
}
