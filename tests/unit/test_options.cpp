#include <catch2/catch_test_macros.hpp>

#include "fl_main/options.h"

TEST_CASE("unit.options.parse", "[unit]") {
  fc::Options o;
  std::string err;
  REQUIRE(fc::parse_options({L"--warp", L"--frames", L"5", L"--shot-dir", L"out/shots/p0", L"--scenario",
                             L"tests/scenarios/p0_window.fcs", L"--fixed-dt", L"0.0166667", L"--seed",
                             L"7", L"--clear-color", L"#336699", L"--hidden"},
                            o, err));
  REQUIRE(o.warp);
  REQUIRE(o.hidden);
  REQUIRE(o.frames == 5u);
  REQUIRE(o.shot_dir == std::filesystem::path(L"out/shots/p0"));
  REQUIRE(o.scenario == std::filesystem::path(L"tests/scenarios/p0_window.fcs"));
  REQUIRE(o.fixed_dt > 0.0166);
  REQUIRE(o.seed == 7u);
  REQUIRE(o.clear_argb == 0xFF336699u);
  REQUIRE(o.automated());
}

TEST_CASE("unit.options.errors", "[unit]") {
  fc::Options o;
  std::string err;
  REQUIRE_FALSE(fc::parse_options({L"--frames"}, o, err));
  REQUIRE_FALSE(fc::parse_options({L"--frames", L"abc"}, o, err));
  REQUIRE_FALSE(fc::parse_options({L"--bogus"}, o, err));
  REQUIRE_FALSE(fc::parse_options({L"--clear-color", L"red"}, o, err));
}

TEST_CASE("unit.options.color", "[unit]") {
  std::uint32_t c = 0;
  REQUIRE(fc::parse_color("#000000", c));
  REQUIRE(c == 0xFF000000u);
  REQUIRE(fc::parse_color("0x80102030", c));
  REQUIRE(c == 0x80102030u);
  REQUIRE(fc::parse_color("A0B0C0", c));
  REQUIRE(c == 0xFFA0B0C0u);
  REQUIRE_FALSE(fc::parse_color("#12345", c));
}
