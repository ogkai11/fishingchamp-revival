// W1 acceptance: every one of the 225 messages round-trips byte for byte with random field
// values, and the body length equals the sum of the field widths.
#include <catch2/catch_test_macros.hpp>

#include <format>
#include <random>
#include <set>

#include "fl_network/generated/messages.h"
#include "fl_network/message.h"
#include "layout_interp.h"

using namespace fc::net;

namespace {

std::string hex(const std::vector<std::uint8_t>& b, std::size_t max = 64) {
  std::string s;
  for (std::size_t i = 0; i < b.size() && i < max; ++i) s += std::format("{:02x}", b[i]);
  if (b.size() > max) s += "...";
  return s;
}

}  // namespace

TEST_CASE("protocol.catalog_has_225_unique_messages", "[protocol]") {
  const auto infos = msg::all_message_infos();
  REQUIRE(infos.size() == 225);
  REQUIRE(msg::kMessageCount == 225);
  std::set<std::uint16_t> ops;
  std::set<std::string_view> names;
  int registered = 0, c2s = 0, s2c = 0, both = 0, overridden = 0;
  for (const auto& i : infos) {
    ops.insert(i.opcode);
    names.insert(i.name);
    registered += i.registered() ? 1 : 0;
    c2s += i.direction == Direction::kClientToServer ? 1 : 0;
    s2c += i.direction == Direction::kServerToClient ? 1 : 0;
    both += i.direction == Direction::kBoth ? 1 : 0;
    overridden += i.layout_overridden ? 1 : 0;
    auto m = i.create();
    REQUIRE(m);
    CHECK(m->get_opcode() == i.opcode);
    CHECK(m->get_name() == i.name);
    CHECK(&m->info() == &i);
    CHECK(msg::find_message_info(i.name) == &i);
    if (i.registered()) CHECK(!i.upper_name.empty());
  }
  CHECK(ops.size() == 225);
  CHECK(names.size() == 225);
  CHECK(registered == 148);  // report 03 §1: 148 messages + 148 handlers registered
  CHECK(s2c == 143);
  CHECK(c2s == 77);
  CHECK(both == 5);
  CHECK(overridden == 20);
  CHECK(msg::find_message_info(std::uint16_t{999}) == nullptr);
  CHECK(msg::create_message(999) == nullptr);
}

TEST_CASE("protocol.roundtrip_every_message_random_values", "[protocol]") {
  std::mt19937 rng(20261115);
  constexpr int kIterations = 300;
  int total_bodies = 0, total_branches = 0;
  for (const auto& info : msg::all_message_infos()) {
    INFO(std::format("0x{:04X} {} layout: {}", info.opcode, info.name, info.layout));
    const auto layout = fc::test::parse_layout(info.layout);

    // Default values: encodes to the layout's default size; fixed-size messages to their size.
    {
      auto m = info.create();
      std::vector<std::uint8_t> body;
      REQUIRE(encode_body(*m, body));
      CHECK(body.size() == fc::test::default_body_size(layout));
      if (info.fixed_body_size >= 0) CHECK(body.size() == static_cast<std::size_t>(info.fixed_body_size));
      CHECK(body.size() >= static_cast<std::size_t>(info.min_body_size));
    }

    for (int it = 0; it < kIterations; ++it) {
      const auto rb = fc::test::random_body(layout, rng);
      total_branches += rb.branches_taken;
      ++total_bodies;
      // decode the random bytes = a message with random field values
      auto m = info.create();
      StreamReader r(rb.bytes);
      const bool ok = m->deserialize(r);
      INFO("input " << hex(rb.bytes));
      REQUIRE(ok);
      REQUIRE(r.ok());
      REQUIRE(r.consumed() == rb.bytes.size());
      // encode again: identical bytes, length = sum of the field widths
      std::vector<std::uint8_t> out;
      REQUIRE(encode_body(*m, out));
      REQUIRE(out == rb.bytes);
      REQUIRE(out.size() == rb.width_sum);
      if (info.fixed_body_size >= 0) REQUIRE(out.size() == static_cast<std::size_t>(info.fixed_body_size));
      // and a second generation is stable
      auto m2 = info.create();
      StreamReader r2(out);
      REQUIRE(m2->deserialize(r2));
      std::vector<std::uint8_t> out2;
      REQUIRE(encode_body(*m2, out2));
      REQUIRE(out2 == out);
    }
  }
  CHECK(total_bodies == 225 * kIterations);
  CHECK(total_branches > 0);
}

TEST_CASE("protocol.roundtrip_frames", "[protocol]") {
  // Frame header: u16 opcode, u16 body_len (receive loop).
  msg::ZoneListReq m;
  m.f0 = 0x1234;
  std::vector<std::uint8_t> frame;
  REQUIRE(encode_frame(m, frame));
  REQUIRE(frame == std::vector<std::uint8_t>{0x3E, 0x00, 0x02, 0x00, 0x34, 0x12});
}

TEST_CASE("protocol.truncated_bodies_fail_cleanly", "[protocol]") {
  std::mt19937 rng(7);
  for (const auto& info : msg::all_message_infos()) {
    const auto layout = fc::test::parse_layout(info.layout);
    const auto rb = fc::test::random_body(layout, rng);
    if (rb.bytes.empty()) continue;
    INFO(std::format("0x{:04X} {}", info.opcode, info.name));
    // Every strict prefix must fail to decode or decode fewer bytes; never read past the end.
    for (std::size_t cut = 0; cut < rb.bytes.size(); ++cut) {
      auto m = info.create();
      StreamReader r(std::span<const std::uint8_t>(rb.bytes.data(), cut));
      const bool ok = m->deserialize(r);
      REQUIRE(r.consumed() <= cut);
      if (ok) REQUIRE(r.ok());
    }
  }
}
