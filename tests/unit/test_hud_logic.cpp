// HUD logic without game files: the chat log and the word
// filters on hand-made lists.
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "engine/assets/igd_stream.h"
#include "fl_2dui/managers/chat_log.h"
#include "fl_2dui/panels/word_filter.h"

using namespace fc::ui;

namespace {
fc::assets::IgdStream stream(const std::string& text) {
  return fc::assets::IgdStream(std::vector<std::uint8_t>(text.begin(), text.end()));
}
}  // namespace

TEST_CASE("unit.hud_chat_log: lines go to their type's tab, system lines to the current tab", "[unit]") {
  ChatLog log;
  log.add(0, "general", 0);
  log.add(1, "club", 0);
  log.add(3, "notice", 0);
  log.add(6, "notice6", 0);
  log.add(8, "trade", 0);
  REQUIRE(log.lines(0).size() == 1);
  REQUIRE(log.lines(1).size() == 1);
  REQUIRE(log.lines(3).size() == 2);
  REQUIRE(log.lines(8).size() == 1);
  // a whisper outside tab 4 is copied into the current tab, and always into tab 4
  log.add(4, "whisper", 0);
  REQUIRE(log.lines(0).size() == 2);
  REQUIRE(log.lines(4).size() == 1);
  log.add(9, "whisper9", 4);  // in tab 4: only once
  REQUIRE(log.lines(4).size() == 2);
  // type 100 = system line: the current tab only
  log.add(100, "system", 8);
  REQUIRE(log.lines(8).size() == 2);
  REQUIRE(log.lines(0).size() == 2);
  // emotes (10..16) are not stored
  log.add(10, "emote", 0);
  REQUIRE(log.lines(0).size() == 2);
  REQUIRE(log.lines(0).back().type == 4);
  log.clear(3);
  REQUIRE(log.lines(3).empty());
}

TEST_CASE("unit.hud_chat_log: at most 255 lines per tab, the oldest goes first", "[unit]") {
  ChatLog log;
  for (int i = 0; i < 300; ++i) log.add(0, std::to_string(i), 0);
  REQUIRE(log.lines(0).size() == 255);
  REQUIRE(log.lines(0).front().text_cp949 == "45");
  REQUIRE(log.lines(0).back().text_cp949 == "299");
  // char[0x100]: longer texts are cut to 255 bytes
  log.add(1, std::string(400, 'x'), 0);
  REQUIRE(log.lines(1).back().text_cp949.size() == 255);
}

TEST_CASE("unit.hud_chat_log: row colours of 0x4B6160", "[unit]") {
  REQUIRE(ChatLog::row_color(0, 0, 1) == 0xFFFFFF99);
  REQUIRE(ChatLog::row_color(0, 100, 1) == 0xFFFF9900);
  REQUIRE(ChatLog::row_color(0, 200, 1) == 0xFFFF0000);
  REQUIRE(ChatLog::row_color(0, 4, 1) == 0xFF00FFFF);
  REQUIRE(ChatLog::row_color(3, 3, 1) == 0xFFFFFF71);
  REQUIRE(ChatLog::row_color(3, 6, 1) == 0xFFFF00C3);
  REQUIRE(ChatLog::row_color(8, 8, 1) == 0xFF48FFC2);
  REQUIRE(ChatLog::row_color(1, 0, 7) == 7);  // no colour for that type in tab 1: the caller's
}

TEST_CASE("unit.hud_word_filter: ABUSE quirks (first run per letter, last word, last char)", "[unit]") {
  WordFilter f;
  // lines lose their last character; "Bad" and "bad" form two runs, the second 'B' run is lost
  REQUIRE(f.load_abuse(stream("Bad\r\nBig\r\nbad\r\nBoo\r\nzzz\r\nlast\r\n")));
  REQUIRE(f.abuse_words().size() == 6);
  REQUIRE(f.abuse_words()[0] == L"Bad");
  CHECK(f.is_abusive("you are Bad"));
  CHECK(f.is_abusive("Big one"));
  CHECK(f.is_abusive("so bad"));
  CHECK_FALSE(f.is_abusive("Boo"));    // the second 'B' run is never reached
  CHECK(f.is_abusive("zzz"));
  CHECK_FALSE(f.is_abusive("last"));   // the last word is never tested (loop bound count-1)
  CHECK_FALSE(f.is_abusive("hello"));
  // a file without a final newline loses a real letter
  WordFilter g;
  REQUIRE(g.load_abuse(stream("aa\r\nPUSSY")));
  REQUIRE(g.abuse_words()[1] == L"PUSS");
}

TEST_CASE("unit.hud_word_filter: CHATWORD motions", "[unit]") {
  WordFilter f;
  REQUIRE(f.load_chatword(stream("chatmotion\tmotionnumber\r\nbye\t1\r\nhi\t1\r\nhaha\t2\r\nsorry\t6\r\nwow\t9\r\n")));
  REQUIRE(f.chat_words().size() == 5);
  REQUIRE(f.chat_motion("hi") == 0x2F);
  REQUIRE(f.chat_motion("haha") == 0x30);
  REQUIRE(f.chat_motion("sorry") == 0x34);
  REQUIRE(f.chat_motion("wow") == 9);          // outside 1..7: the raw number
  REQUIRE_FALSE(f.chat_motion("hi there"));    // longer than 6 bytes
  REQUIRE_FALSE(f.chat_motion("hello"));
  REQUIRE_FALSE(f.chat_motion("bye!"));        // whole-string compare
}
