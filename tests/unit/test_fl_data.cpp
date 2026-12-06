// A2 unit tests: the ported loader quirks on hand-made inputs (no game files).
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <vector>

#include "engine/assets/igd_stream.h"
#include "fl_data/crt.h"
#include "fl_data/fighting_data.h"
#include "fl_data/item_manager.h"
#include "fl_data/quest_data.h"
#include "fl_data/sound_log.h"
#include "fl_data/str_data.h"
#include "fl_data/txt_data.h"

using fc::assets::IgdStream;

namespace {

IgdStream text(const std::string& s) { return IgdStream(std::vector<std::uint8_t>(s.begin(), s.end())); }

// Chunk builder: [u16 id][u32 size incl. header][body].
struct Chunk {
  std::vector<std::uint8_t> b;
  Chunk(std::uint16_t id, const std::vector<std::uint8_t>& body) {
    const std::uint32_t size = static_cast<std::uint32_t>(body.size() + 6);
    b = {static_cast<std::uint8_t>(id), static_cast<std::uint8_t>(id >> 8),
         static_cast<std::uint8_t>(size), static_cast<std::uint8_t>(size >> 8),
         static_cast<std::uint8_t>(size >> 16), static_cast<std::uint8_t>(size >> 24)};
    b.insert(b.end(), body.begin(), body.end());
  }
};
std::vector<std::uint8_t> cat(std::initializer_list<std::vector<std::uint8_t>> parts) {
  std::vector<std::uint8_t> out;
  for (const auto& p : parts) out.insert(out.end(), p.begin(), p.end());
  return out;
}
std::vector<std::uint8_t> u16v(std::uint16_t v) { return {static_cast<std::uint8_t>(v), static_cast<std::uint8_t>(v >> 8)}; }
std::vector<std::uint8_t> u32v(std::uint32_t v) {
  return {static_cast<std::uint8_t>(v), static_cast<std::uint8_t>(v >> 8), static_cast<std::uint8_t>(v >> 16),
          static_cast<std::uint8_t>(v >> 24)};
}
std::vector<std::uint8_t> xstr(const std::string& s, std::uint8_t key) {
  std::vector<std::uint8_t> out = u16v(static_cast<std::uint16_t>(s.size()));
  for (char c : s) out.push_back(static_cast<std::uint8_t>(c) ^ key);
  return out;
}

}  // namespace

TEST_CASE("fl_data.strtok_atoi", "[unit]") {
  fc::data::StrTok t("\ta\t\tb\t\n");
  REQUIRE(t.next("\t") == "a");
  REQUIRE(t.next("\t") == "b");       // empty field collapsed
  REQUIRE(t.next("\t") == "\n");      // the line end stays in the last token
  REQUIRE(!t.next("\t").has_value());
  fc::data::StrTok z(std::string("x\0y", 3));
  REQUIRE(z.next(",") == "x");        // C string: nothing after the NUL
  REQUIRE(!z.next(",").has_value());
  REQUIRE(fc::data::c_atoi(std::string_view("  -12cm")) == -12);
  REQUIRE(fc::data::c_atoi(std::string_view("NPCE")) == 0);
  REQUIRE(fc::data::atoi_tok(std::nullopt) == 0);
  REQUIRE(fc::data::c_ftol(-2.9) == -2);
}

TEST_CASE("fl_data.character_chunks", "[unit]") {
  constexpr std::uint8_t k = fc::data::FobKeys::kCharacterString;
  const auto header = Chunk(0xA000, cat({Chunk(0xA001, u32v(0x05660547)).b, Chunk(0xA002, u32v(0x20030819)).b})).b;
  const auto rec = Chunk(0x3100, cat({Chunk(0x3101, u16v(1)).b, Chunk(0x3102, xstr("C01", k)).b,
                                      Chunk(0x3999, {1, 2, 3}).b,  // unknown child: skipped
                                      Chunk(0x3103, xstr("C01_0001.i3d", k)).b})).b;
  const auto chars = Chunk(0x3000, cat({u16v(2), rec})).b;
  const auto parts = Chunk(0x7000, cat({u16v(1), Chunk(0x7700, cat({Chunk(0x7701, u16v(5)).b,
                                                                 Chunk(0x7703, u32v(0x42B40000u ^ 0x07990604u)).b})).b})).b;
  fc::data::CharacterTable t;
  fc::data::LoadLog log;
  REQUIRE(fc::data::load_character_fob(IgdStream(cat({header, chars, parts})), t, log));
  REQUIRE(log.lines == std::vector<std::string>{"CHARACTER DATA READ OK!!"});
  REQUIRE(t.characters.size() == 2);  // declared count; the second record stays default
  REQUIRE(t.characters[0].code == "C01");
  REQUIRE(t.characters[0].body == "C01_0001.i3d");
  REQUIRE(t.characters[1].id == 0);
  REQUIRE(t.parts[0].id == 5);
  REQUIRE(t.parts[0].value() == 90.0f);

  // Wrong magic fails the load; a zero-length string fails it too (Read(0) returns 0).
  const auto bad = Chunk(0xA000, Chunk(0xA001, u32v(1)).b).b;
  REQUIRE(!fc::data::load_character_fob(IgdStream(cat({bad, chars, parts})), t, log));
  const auto empty_str = Chunk(0x3000, cat({u16v(1), Chunk(0x3100, Chunk(0x3102, u16v(0)).b).b})).b;
  REQUIRE(!fc::data::load_character_fob(IgdStream(cat({header, empty_str, parts})), t, log));
}

TEST_CASE("fl_data.txt_list", "[unit]") {
  auto s = text(";c\r\n\r\n3\r\nA b, C,D,\r\n;x\r\n2\r\nlong name here,y,\r\n");
  std::vector<std::string> out;
  REQUIRE(fc::data::read_txt_list(s, 0x20, out));
  REQUIRE(out == std::vector<std::string>{"A b", "C", "D"});
  REQUIRE(!fc::data::read_txt_list(s, 4, out));  // "long name here" does not fit 4 bytes
  auto wrong = text("2\r\na,b,c,\r\n");          // comma count must equal the count
  REQUIRE(!fc::data::read_txt_list(wrong, 0x20, out));
  auto zero = text("0\r\n,\r\n");
  REQUIRE(!fc::data::read_txt_list(zero, 0x20, out));
}

TEST_CASE("fl_data.quest_rows", "[unit]") {
  std::vector<fc::data::QuestRow> q;
  REQUIRE(fc::data::read_quest_data(
      text("hdr\r\n7\tName here\t3\t1\t2\t60\t1,2\t5\t10,0\t4\t0,0,0\t0,0,0\r\nEND\r\n9\tx\r\n"), q));
  REQUIRE(q.size() == 1);
  REQUIRE(q[0].number == 7);
  REQUIRE(q[0].name == "Name here");
  REQUIRE(q[0].time_limit == 60);
  REQUIRE(q[0].reward == std::array<std::int32_t, 5>{1, 2, 0, 0, 0});  // missing values -> 0
  REQUIRE(q[0].request_fish == std::array<std::int32_t, 2>{5, 0});
  REQUIRE(q[0].a4 == 1);
}

TEST_CASE("fl_data.soundlog_overlap", "[unit]") {
  fc::data::SoundLog s;
  fc::data::LoadLog log;
  REQUIRE(fc::data::read_sound_log(text("2\r\nS07 :  7, 70000,11,100,0, 0,1,1,0\r\nS08 : 8,0,24,1,1,0,0,1,0\r\n"), s, log));
  REQUIRE(s.entries.size() == 2);
  // v2 = 70000 (0x11170): only its low 16 bits survive at +4; v3 = 11 lands at +6/+8.
  REQUIRE(s.entries[0].w04 == static_cast<std::uint16_t>(70000 & 0xFFFF));
  REQUIRE(s.entries[0].w06 == 11);
  REQUIRE(s.entries[0].w08 == 100);
  REQUIRE(s.entries[1].w08 == 0);
  REQUIRE(s.entries[1].w0a == 1);
  REQUIRE(fc::data::npc_effect_wav(8) == "Models/Sounds/NPCEffect/NPCE08.wav");
  REQUIRE(std::string(fc::data::map_sound_list_file(9)) == "PARADISE.TXT");
  REQUIRE(std::string(fc::data::map_sound_list_file(5)) == "BLUEDRAGON.TXT");
}

TEST_CASE("fl_data.fightingdata_and_messages", "[unit]") {
  fc::data::FightingData f;
  fc::data::LoadLog log;
  REQUIRE(fc::data::read_fighting_data(text("h\r\n"), f, log));  // no value line: returns 1
  REQUIRE(log.lines == std::vector<std::string>{"FightingData.txt Read ERROR!!"});
  REQUIRE(f.reply_keyboard == 0.0f);
  fc::data::MessageTable m;
  // Split on LF only: a blank CRLF line is the token CR and keeps its id; only two bare LFs in a
  // row collapse (split_whole_file in fl_data/text_file.h).
  REQUIRE(fc::data::read_message_table(text("one\r\n\r\ntwo\r\n\nthree"), "T", m));
  REQUIRE(m.size() == 4);
  REQUIRE(m.raw[1] == "\r");
  REQUIRE(m.text(1).empty());
  REQUIRE(m.raw[2] == "two\r");
  REQUIRE(m.text(3) == "three");
}
