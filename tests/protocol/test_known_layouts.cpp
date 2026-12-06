// W1 acceptance: layouts proven from the original code (report 03 §1, §3, §7).
#include <catch2/catch_test_macros.hpp>

#include <string>
#include <type_traits>

#include "fl_network/generated/messages.h"
#include "fl_network/message.h"

using namespace fc::net;

namespace {
std::vector<std::uint8_t> body_of(const Message& m) {
  std::vector<std::uint8_t> b;
  REQUIRE(encode_body(m, b));
  return b;
}
}  // namespace

// 0xD6 StrikeFishReply: deser / ser; handler.
// u32 fish_id, f32 size, i16 gauge_a, i32 gauge_b, 5 x 16-bit pattern, u8 flag = 25 bytes.
TEST_CASE("protocol.known.strike_fish_reply_is_25_bytes", "[protocol]") {
  msg::StrikeFishReply m;
  REQUIRE(m.info().fixed_body_size == 25);
  REQUIRE(body_of(m).size() == 25);
  m.fish_id = 0x04030201;
  m.size_factor_f32 = 1.0f;  // 00 00 80 3f
  m.gauge_a_u16 = 0x0605;
  m.gauge_b_i32 = 0x0a090807;
  m.p0 = 0x0c0b;
  m.p1 = 0x0e0d;
  m.p2 = 0x100f;
  m.p3 = 0x1211;
  m.p4 = 0x1413;
  m.flag = 0x15;
  const std::vector<std::uint8_t> want = {0x01, 0x02, 0x03, 0x04, 0x00, 0x00, 0x80, 0x3f, 0x05,
                                          0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e,
                                          0x0f, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15};
  REQUIRE(body_of(m) == want);
}

// 0x12E FishListNotify: deser allocates 0x30-byte records (operator new(0x30)) and
// reads 14 fields into them; ser writes them from offsets 0x00..0x2C. The record is
// 0x30 bytes in memory; on the wire the 14 fields take 0x2C (44) bytes (no padding is sent).
TEST_CASE("protocol.known.fish_list_notify_record", "[protocol]") {
  using Fish = msg::FishListNotify::FishEntry;
  const auto& info = msg::FishListNotify{}.info();
  REQUIRE(info.layout ==
          "[:fish u32:uid u32:fish_id f32:length_cm u32:caught_time u32:value u8:category u8:slot "
          "f32:f7 f32:f8 u32:f9 f32:f10 u8:f11 u8:f12 u32:f13 ]");
  // In-memory record of the original: the 14 fields at their serializer offsets
  // end at 0x2C + 4 = 0x30.
  constexpr std::size_t kOrigOffsets[14] = {0x00, 0x04, 0x08, 0x0C, 0x10, 0x14, 0x15,
                                            0x18, 0x1C, 0x20, 0x24, 0x28, 0x29, 0x2C};
  constexpr std::size_t kWidths[14] = {4, 4, 4, 4, 4, 1, 1, 4, 4, 4, 4, 1, 1, 4};
  REQUIRE(kOrigOffsets[13] + kWidths[13] == 0x30);
  std::size_t wire = 0;
  for (std::size_t w : kWidths) wire += w;
  REQUIRE(wire == 0x2C);

  msg::FishListNotify m;
  REQUIRE(body_of(m).size() == 4);  // u32 count only
  m.fish.push_back(Fish{});
  REQUIRE(body_of(m).size() == 4 + 0x2C);
  m.fish.push_back(Fish{});
  REQUIRE(body_of(m).size() == 4 + 2 * 0x2C);
  m.fish[0].uid = 0x11;
  m.fish[0].category = 0x22;
  m.fish[0].f13 = 0x33;
  const auto b = body_of(m);
  REQUIRE(b[0] == 2);              // count
  REQUIRE(b[4] == 0x11);           // uid
  REQUIRE(b[4 + 20] == 0x22);      // category: wire offset 20 (memory offset 0x14)
  REQUIRE(b[4 + 40] == 0x33);      // last u32 at wire offset 40 (memory offset 0x2C)
}

// 0x41 ZoneJoinReply: deser: u8 status, i32 object id, f32 x, f32 z, u8 slot.
TEST_CASE("protocol.known.zone_join_reply_layout", "[protocol]") {
  msg::ZoneJoinReply m;
  static_assert(std::is_same_v<decltype(m.status), std::uint8_t>);
  static_assert(std::is_same_v<decltype(m.my_object_id), std::int32_t>);
  static_assert(std::is_same_v<decltype(m.spawn_x), float>);
  static_assert(std::is_same_v<decltype(m.spawn_z), float>);
  static_assert(std::is_same_v<decltype(m.char_slot_1to4), std::uint8_t>);
  REQUIRE(m.info().layout == "u8:status i32:my_object_id f32:spawn_x f32:spawn_z u8:char_slot_1to4");
  m.status = 1;
  m.my_object_id = 0x11223344;
  m.spawn_x = 1.5f;    // 3f c0 00 00
  m.spawn_z = -2.0f;   // c0 00 00 00
  m.char_slot_1to4 = 3;
  const std::vector<std::uint8_t> want = {0x01, 0x44, 0x33, 0x22, 0x11, 0x00, 0x00,
                                          0xc0, 0x3f, 0x00, 0x00, 0x00, 0xc0, 0x03};
  REQUIRE(body_of(m) == want);
  msg::ZoneJoinReply back;
  StreamReader r(want);
  REQUIRE(back.deserialize(r));
  REQUIRE(back.my_object_id == 0x11223344);
  REQUIRE(back.spawn_x == 1.5f);
  REQUIRE(back.spawn_z == -2.0f);
}

// Short string: read slot +8 u8 length + bytes; write
// refused above 0x100. We also refuse exactly 0x100 (A-W1-03).
TEST_CASE("protocol.known.short_string", "[protocol]") {
  msg::CharDeleteReq m;  // str8 name (ser)
  m.name = "abc";
  REQUIRE(body_of(m) == std::vector<std::uint8_t>{0x03, 'a', 'b', 'c'});
  m.name.clear();
  REQUIRE(body_of(m) == std::vector<std::uint8_t>{0x00});

  m.name = std::string(0xFF, 'x');
  auto b = body_of(m);
  REQUIRE(b.size() == 0x100);
  REQUIRE(b[0] == 0xFF);

  std::vector<std::uint8_t> out;
  m.name = std::string(kShortStringLimit, 'x');  // 0x100: the original would write length 0x00
  REQUIRE_FALSE(encode_body(m, out));
  m.name = std::string(kShortStringLimit + 1, 'x');  // 0x101: the original refuses too
  REQUIRE_FALSE(encode_body(m, out));
  std::vector<std::uint8_t> frame;
  REQUIRE_FALSE(encode_frame(m, frame));

  // Reader: a length that runs past the body fails without reading outside it.
  const std::vector<std::uint8_t> bad = {0x05, 'a', 'b', 'c'};
  msg::CharDeleteReq d;
  StreamReader r(bad);
  REQUIRE_FALSE(d.deserialize(r));
  REQUIRE_FALSE(r.ok());

  // Non-ASCII bytes pass through untouched (cp949 on the wire).
  m.name = "\xB3\xAC\xBD\xC3";
  REQUIRE(body_of(m) == std::vector<std::uint8_t>{0x04, 0xB3, 0xAC, 0xBD, 0xC3});
}

// Conditional layouts (layout_overrides.json): a failure reply is just its status byte.
TEST_CASE("protocol.known.conditional_replies", "[protocol]") {
  msg::FightingFinishReply f;
  f.status = 0;
  f.at_0c = 99;  // not sent when status != 1
  REQUIRE(body_of(f) == std::vector<std::uint8_t>{0x00});
  f.status = 1;
  REQUIRE(body_of(f).size() == 1 + 4 + 4 + 4 + 4 + 1 + 1 + 1);
  f.has_item = 1;
  REQUIRE(body_of(f).size() == 20 + 4 + 4 + 2 * 4 + 4 + 1 + 1);

  msg::OfferItemNotify o;  // deser / ser
  o.at_04 = 0;
  o.is_gold = 1;
  REQUIRE(body_of(o).size() == 2 + 1 + 4);
  o.is_gold = 0;
  REQUIRE(body_of(o).size() == 2 + 4 + 4 + 1 + 8 + 4 + 4 + 1);
  o.at_04 = 1;
  REQUIRE(body_of(o).size() == 2 + 1);

  msg::AquaRankingListReply a;  // deser: fixed 5 + 5 + 12 records, no counts
  REQUIRE(body_of(a).size() == 22 * (4 + 4 + 4 + 4 + 1 + 1 + 4) + 1);

  msg::AquaStatusReply s;  // deser: nested FishListNotify body
  s.status = 1;
  s.fish.resize(1);
  REQUIRE(body_of(s).size() == 1 + 4 + 0x2C + 4);

  msg::CollectBaitFinishReply c;  // A-W1-05: tail only with has_extra == 1
  REQUIRE(body_of(c).size() == 11);
  c.has_extra = 1;
  REQUIRE(body_of(c).size() == 11 + 1 + 6 * 8);

  msg::AhnHSMakeReq h;  // u16 length, bytes read only when length < 200
  h.data = {1, 2, 3};
  REQUIRE(body_of(h) == std::vector<std::uint8_t>{0x03, 0x00, 1, 2, 3});
  const std::vector<std::uint8_t> big = {200, 0};
  msg::AhnHSMakeReq hb;
  StreamReader r(big);
  REQUIRE(hb.deserialize(r));
  REQUIRE(hb.data.empty());
}

TEST_CASE("protocol.known.empty_messages", "[protocol]") {
  // Shared no-op Serialize/Deserialize.
  REQUIRE(body_of(msg::LoginConnectedNotify{}).empty());
  REQUIRE(body_of(msg::GameConnectedNotify{}).empty());
  REQUIRE(body_of(msg::FishingReadyReq{}).empty());  // report 03 §7: body is empty
  // CheckInReq carries one u32 (uninitialized garbage in the original).
  REQUIRE(body_of(msg::CheckInReq{}).size() == 4);
}
