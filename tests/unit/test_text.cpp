#include <catch2/catch_test_macros.hpp>

#include <string>

#include "engine/core/text.h"

using namespace std::string_literals;

// Byte values checked with Python: '낚시'.encode('cp949') == b3 ac bd c3,
// '피싱챔프' -> c7c7 bdcc c3a8 c7c1, '똠' -> 8c63 (a UHC extension: proves cp949, not plain EUC-KR).
TEST_CASE("unit.text.cp949_to_utf8", "[unit]") {
  REQUIRE(fc::text::cp949_to_utf8("\xB3\xAC\xBD\xC3"s) == "\xEB\x82\x9A\xEC\x8B\x9C"s);  // 낚시
  REQUIRE(fc::text::cp949_to_utf8("\x8C\x63"s) == "\xEB\x98\xA0"s);                      // 똠
  REQUIRE(fc::text::cp949_to_utf8("FishingChamp 1.0") == "FishingChamp 1.0");
  REQUIRE(fc::text::cp949_to_utf8("").empty());
}

TEST_CASE("unit.text.utf8_to_cp949", "[unit]") {
  REQUIRE(fc::text::utf8_to_cp949("\xED\x94\xBC\xEC\x8B\xB1\xEC\xB1\x94\xED\x94\x84"s) ==
          "\xC7\xC7\xBD\xCC\xC3\xA8\xC7\xC1"s);  // 피싱챔프
  REQUIRE(fc::text::utf8_to_cp949("\xEB\x98\xA0"s) == "\x8C\x63"s);
  // U+1F41F (fish emoji) has no cp949 form.
  REQUIRE(fc::text::utf8_to_cp949("a\xF0\x9F\x90\x9F" "b"s).front() == 'a');
  REQUIRE(fc::text::utf8_to_cp949("a\xF0\x9F\x90\x9F" "b"s).back() == 'b');
  REQUIRE(fc::text::utf8_to_cp949("a\xF0\x9F\x90\x9F" "b"s).find('?') != std::string::npos);
}

TEST_CASE("unit.text.round_trip", "[unit]") {
  const std::string cp = "\xC0\xFA\xC0\xE5 OK!"s;  // 저장 OK!
  REQUIRE(fc::text::utf8_to_cp949(fc::text::cp949_to_utf8(cp)) == cp);
  REQUIRE(fc::text::wide_to_utf8(fc::text::utf8_to_wide("\xEB\x82\x9A"s)) == "\xEB\x82\x9A"s);
  REQUIRE(fc::text::cp949_is_lead_byte(0xB3));
  REQUIRE_FALSE(fc::text::cp949_is_lead_byte('A'));
}
