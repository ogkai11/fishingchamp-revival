#include <catch2/catch_test_macros.hpp>

#include "engine/core/log.h"
#include "test_support.h"

namespace {
std::tm sample_time() {
  // Sunday, May 17, 2026 10:51:01 -- the start time in the original client's Log.txt.
  std::tm t{};
  t.tm_year = 2026 - 1900;
  t.tm_mon = 4;
  t.tm_mday = 17;
  t.tm_wday = 0;
  t.tm_hour = 10;
  t.tm_min = 51;
  t.tm_sec = 1;
  return t;
}
}  // namespace

// Byte-exact against the first 6 lines of the original Log.txt.
TEST_CASE("unit.log.header_matches_original", "[unit]") {
  REQUIRE(fc::log::format_header(sample_time()) ==
          "Copyright(c) 2007 Beto Interactive Co.,Ltd.\r\n"
          "Logging Started.\r\n"
          "\r\n"
          "Sunday, May 17, 2026\r\n"
          "10:51:1\r\n"
          "\r\n");
}

// Byte-exact against the end of the original Log.txt ("...\r\n" + this).
TEST_CASE("unit.log.footer_matches_original", "[unit]") {
  std::tm t = sample_time();
  t.tm_min = 52;
  t.tm_sec = 15;
  REQUIRE(fc::log::format_footer(t) == "\r\n\r\n10:52:15\r\nLogging Finished.\r\n\r\n\r\n");
}

TEST_CASE("unit.log.file_lines", "[unit]") {
  fc::test::TempDir tmp;
  const auto file = tmp.path / L"sub" / L"Log.txt";
  fc::log::set_echo(false);
  REQUIRE(fc::log::open(file));
  REQUIRE(fc::log::path() == file);
  fc::log::line("Application Start!");
  fc::log::linef("{} DATA READ OK!!", "FISH");
  fc::log::close();
  fc::log::set_echo(true);

  const std::string text = fc::test::read_file(file);
  REQUIRE(text.starts_with("Copyright(c) 2007 Beto Interactive Co.,Ltd.\r\nLogging Started.\r\n"));
  REQUIRE(text.find("\r\nApplication Start!\r\nFISH DATA READ OK!!\r\n") != std::string::npos);
  REQUIRE(text.ends_with("Logging Finished.\r\n\r\n\r\n"));
}
