// W1 acceptance: the receive path over an in-process link.
#include <catch2/catch_test_macros.hpp>

#include <format>
#include <string>
#include <vector>

#include "fl_network/connection.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/register.h"
#include "fl_network/link.h"
#include "fl_network/net_log.h"
#include "fl_network/send_message.h"

using namespace fc::net;

namespace {

// Captures network log lines for the duration of a test.
struct LogCapture {
  std::vector<std::string> lines;
  NetLogSink old;
  LogCapture() {
    old = set_net_log_sink([this](NetLogLevel, std::string_view t) { lines.emplace_back(t); });
  }
  ~LogCapture() { set_net_log_sink(std::move(old)); }
  bool contains(std::string_view s) const {
    for (const auto& l : lines)
      if (l.find(s) != std::string::npos) return true;
    return false;
  }
};

std::vector<std::uint8_t> frame_of(const Message& m) {
  std::vector<std::uint8_t> f;
  REQUIRE(encode_frame(m, f));
  return f;
}

std::vector<std::uint8_t> raw_frame(std::uint16_t op, std::vector<std::uint8_t> body) {
  std::vector<std::uint8_t> f = {static_cast<std::uint8_t>(op), static_cast<std::uint8_t>(op >> 8),
                                 static_cast<std::uint8_t>(body.size()),
                                 static_cast<std::uint8_t>(body.size() >> 8)};
  f.insert(f.end(), body.begin(), body.end());
  return f;
}

struct Fixture {
  FakeClock clock{1000};
  Link game_link{"game", clock};
  NetClient net{clock};
  std::vector<std::string> seen;
  Fixture() {
    REQUIRE(register_client_packets(net.packets()) == 148);
    net.game().attach(&game_link.client());
    game_link.connect();
    net.packets().replace_handler<msg::ZoneJoinReply>([this](Connection& c, msg::ZoneJoinReply& m) {
      seen.push_back(std::format("{}:ZoneJoinReply:{}:{}", c.name(), m.my_object_id, m.spawn_x));
    });
    net.packets().replace_handler<msg::CheckInReply>([this](Connection& c, msg::CheckInReply& m) {
      seen.push_back(std::format("{}:CheckInReply:{}", c.name(), m.status));
    });
  }
  void server_send(const std::vector<std::uint8_t>& bytes) { REQUIRE(game_link.server().send(bytes)); }
};

}  // namespace

TEST_CASE("protocol.dispatch.registry_like_0x47ac40", "[protocol]") {
  PacketManager pm;
  REQUIRE(register_client_packets(pm) == 148);
  REQUIRE(pm.packet_count() == 148);
  REQUIRE(pm.handler_count() == 148);
  REQUIRE(pm.handler(msg::CheckInReply::kOpcode)->name == "CHECKIN_REPLY");
  REQUIRE_FALSE(pm.has_packet(msg::LoginReq::kOpcode));  // C->S requests are not registered
  // registerPacket / registerHandler refuse duplicates, like the original.
  LogCapture log;
  REQUIRE_FALSE(pm.register_packet(std::make_unique<msg::CheckInReply>()));
  REQUIRE(log.contains("already registered packet(7)"));
  REQUIRE_FALSE(pm.register_handler(PacketHandler{7, "X", [](Connection&, Message&) {}}));
  REQUIRE(log.contains("already registered packet(7)handler"));

  PacketManager server;
  REQUIRE(register_server_packets(server) == 82);  // 77 C->S + 5 both
  REQUIRE(server.has_packet(msg::LoginReq::kOpcode));
  REQUIRE_FALSE(server.has_packet(msg::ZoneJoinReply::kOpcode));
}

TEST_CASE("protocol.dispatch.unknown_opcode_is_skipped", "[protocol]") {
  Fixture fx;
  LogCapture log;
  msg::ZoneJoinReply zj;
  zj.status = 1;
  zj.my_object_id = 42;
  zj.spawn_x = 2.5f;
  msg::CheckInReply ci;
  ci.status = 1;
  std::vector<std::uint8_t> stream;
  for (auto part : {frame_of(zj),
                    raw_frame(999, {1, 2, 3, 4, 5, 6, 7}),             // opcode outside the catalog
                    raw_frame(msg::LoginReq::kOpcode, {0, 0, 1, 2}),  // real but unregistered on the client
                    raw_frame(0x0002, {}),                            // gap in the opcode space, empty body
                    frame_of(ci)})
    stream.insert(stream.end(), part.begin(), part.end());
  fx.server_send(stream);
  REQUIRE(fx.net.pump() == 5);
  REQUIRE(fx.seen == std::vector<std::string>{"game:ZoneJoinReply:42:2.5", "game:CheckInReply:1"});
  REQUIRE(fx.net.game().stats().frames_skipped_unknown == 3);
  REQUIRE(fx.net.game().stats().frames_dispatched == 2);
  REQUIRE(log.contains("PacketManager::createPacket - PID(999) is not register"));
  REQUIRE(log.contains("PacketManager::createPacket - PID(4) is not register"));
  REQUIRE(fx.net.game().buffered() == 0);
}

TEST_CASE("protocol.dispatch.partial_frames_wait", "[protocol]") {
  Fixture fx;
  msg::CheckInReply ci;
  ci.status = 7;
  auto f = frame_of(ci);
  auto f2 = f;
  f.insert(f.end(), f2.begin(), f2.end());
  for (std::size_t i = 0; i < f.size(); ++i) {
    fx.server_send({f[i]});
    fx.net.pump();
    const std::size_t want = (i + 1) / f2.size();  // frames complete so far
    REQUIRE(fx.seen.size() == want);
  }
  REQUIRE(fx.seen == std::vector<std::string>{"game:CheckInReply:7", "game:CheckInReply:7"});
}

TEST_CASE("protocol.dispatch.link_latency_and_connected_event", "[protocol]") {
  FakeClock clock(0);
  Link link("login", clock);
  int client_events = 0, server_events = 0;
  link.client().on_connected = [&] { ++client_events; };
  link.server().on_connected = [&] { ++server_events; };
  REQUIRE_FALSE(link.server().send(std::vector<std::uint8_t>{1}));  // not connected: refused
  link.connect();
  REQUIRE(client_events == 1);
  REQUIRE(server_events == 1);

  NetClient net(clock);
  register_client_packets(net.packets());
  std::vector<int> got;
  net.packets().replace_handler<msg::LoginReply>([&](Connection&, msg::LoginReply& m) { got.push_back(m.status); });
  net.login().attach(&link.client());
  link.set_latency_ms(50);
  msg::LoginReply lr;
  lr.status = 1;
  REQUIRE(link.server().send(frame_of(lr)));
  clock.set(49);
  REQUIRE(net.pump() == 0);
  REQUIRE(got.empty());
  clock.set(50);
  REQUIRE(net.pump() == 1);
  REQUIRE(got == std::vector<int>{1});

  // Client -> server goes the other way through the same link.
  msg::CheckInReq req;
  REQUIRE(send_check_in_req(net, req) == SendResult::kSent);  // login connection
  std::vector<std::uint8_t> at_server;
  link.server().receive(at_server);
  REQUIRE(at_server.empty());  // still in flight
  clock.advance(50);
  link.server().receive(at_server);
  REQUIRE(at_server == std::vector<std::uint8_t>{0x06, 0x00, 0x04, 0x00, 0, 0, 0, 0});

  link.disconnect();
  REQUIRE_FALSE(net.login().connected());
}

TEST_CASE("protocol.dispatch.body_length_mismatch_resyncs", "[protocol]") {
  Fixture fx;
  LogCapture log;
  // CheckInReply has a 1-byte body; this frame claims 3. The original would desync here
  // (A-W1-04); we decode the byte, log the mismatch and continue at the next frame.
  msg::CheckInReply ci;
  ci.status = 2;
  std::vector<std::uint8_t> s = raw_frame(msg::CheckInReply::kOpcode, {1, 0xAA, 0xBB});
  auto f = frame_of(ci);
  s.insert(s.end(), f.begin(), f.end());
  // And a body too short to decode: never handed to the handler.
  auto bad = raw_frame(msg::ZoneJoinReply::kOpcode, {1, 2});
  s.insert(s.end(), bad.begin(), bad.end());
  s.insert(s.end(), f.begin(), f.end());
  fx.server_send(s);
  REQUIRE(fx.net.pump() == 4);
  REQUIRE(fx.seen == std::vector<std::string>{"game:CheckInReply:1", "game:CheckInReply:2", "game:CheckInReply:2"});
  REQUIRE(fx.net.game().stats().frames_bad_body == 2);
  REQUIRE(log.contains("body 3 bytes, decoder used 1"));
}

TEST_CASE("protocol.dispatch.stub_handlers_log_unhandled", "[protocol]") {
  Fixture fx;
  LogCapture log;
  msg::GameTimeNotify gt;
  gt.hour = 12;
  fx.server_send(frame_of(gt));
  REQUIRE(fx.net.pump() == 1);
  REQUIRE(log.contains("unhandled GAME_TIME_NOTIFY (0x0065 GameTimeNotify, ORIG handler 0x498D10)"));
  REQUIRE(fx.net.packets().handler(msg::GameTimeNotify::kOpcode)->name == "GAME_TIME_NOTIFY");
}

TEST_CASE("protocol.dispatch.every_registered_message_reaches_its_handler", "[protocol]") {
  Fixture fx;
  std::vector<std::uint16_t> hit;
  for (const auto& info : msg::all_message_infos()) {
    if (!info.registered()) continue;
    const std::uint16_t op = info.opcode;
    std::string name(info.upper_name);
    REQUIRE(fx.net.packets().replace_handler(
        PacketHandler{op, name, [&hit, op](Connection&, Message& m) {
                        REQUIRE(m.get_opcode() == op);
                        hit.push_back(op);
                      }}));
    fx.server_send(frame_of(*info.create()));
  }
  REQUIRE(fx.net.pump() == 148);
  REQUIRE(hit.size() == 148);
}
