// O1: fc_worldd's TCP framing adapter. A raw TCP client walks the session the way the original
// client does (login socket, ServerList port, game socket, create, select, zone join) and checks
// every frame the bridge delivers decodes cleanly, in the A-W2-01 order.
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "fl_network/generated/messages.h"
#include "fl_network/message.h"
#include "fl_network/stream.h"
#include "tools/fc_worldd/frame_log.h"
#include "tools/fc_worldd/tcp_bridge.h"
#include "world/world_service.h"

namespace msg = fc::net::msg;
using fc::worldd::FrameSplitter;

namespace {

std::vector<std::uint8_t> frame_of(const fc::net::Message& m) {
  std::vector<std::uint8_t> f;
  REQUIRE(fc::net::encode_frame(m, f));
  return f;
}

class RawClient {
 public:
  ~RawClient() { close(); }
  bool connect_to(std::uint16_t port) {
    s_ = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
    DWORD to = 3000;
    setsockopt(s_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&to), sizeof to);
    return ::connect(s_, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0;
  }
  void close() {
    if (s_ != INVALID_SOCKET) closesocket(s_);
    s_ = INVALID_SOCKET;
  }
  // Sends one frame split into two TCP writes (the bridge must reassemble it).
  void send_split(const fc::net::Message& m) {
    const auto f = frame_of(m);
    const int half = static_cast<int>(f.size() / 2);
    ::send(s_, reinterpret_cast<const char*>(f.data()), half, 0);
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    ::send(s_, reinterpret_cast<const char*>(f.data()) + half, static_cast<int>(f.size()) - half, 0);
  }
  // Next whole frame (empty on timeout).
  std::vector<std::uint8_t> next() {
    while (frames_.empty()) {
      std::uint8_t buf[4096];
      const int n = recv(s_, reinterpret_cast<char*>(buf), sizeof buf, 0);
      if (n <= 0) return {};
      split_.feed(std::span<const std::uint8_t>(buf, static_cast<std::size_t>(n)),
                  [&](std::span<const std::uint8_t> f) { frames_.emplace_back(f.begin(), f.end()); });
    }
    auto f = std::move(frames_.front());
    frames_.erase(frames_.begin());
    return f;
  }
  // Next frame's message name; fails the test when the body does not decode exactly.
  std::string next_name() {
    const auto f = next();
    if (f.empty()) return "<timeout>";
    const fc::worldd::FrameInfo fi = fc::worldd::inspect_frame(f);
    CHECK(fi.clean());
    last_ = f;
    return fi.name;
  }
  // Every frame that arrives within ms (names, in order); the last one is kept for last_as.
  std::vector<std::string> drain(DWORD ms = 400) {
    DWORD to = ms;
    setsockopt(s_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&to), sizeof to);
    std::vector<std::string> names;
    for (;;) {
      const auto f = next();
      if (f.empty()) break;
      const fc::worldd::FrameInfo fi = fc::worldd::inspect_frame(f);
      CHECK(fi.clean());
      names.push_back(fi.name);
      got_.push_back(f);
    }
    to = 3000;
    setsockopt(s_, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&to), sizeof to);
    return names;
  }
  // The first drained frame named `name`, decoded.
  template <class T>
  T drained_as() {
    for (const auto& f : got_) {
      if (fc::worldd::inspect_frame(f).name == T::kName) {
        T m;
        fc::net::StreamReader r(std::span<const std::uint8_t>(f).subspan(fc::net::kFrameHeaderSize));
        REQUIRE(m.deserialize(r));
        return m;
      }
    }
    FAIL("no " << T::kName);
    return T{};
  }
  template <class T>
  T last_as() {
    T m;
    fc::net::StreamReader r(std::span<const std::uint8_t>(last_).subspan(fc::net::kFrameHeaderSize));
    REQUIRE(m.deserialize(r));
    return m;
  }

 private:
  SOCKET s_ = INVALID_SOCKET;
  FrameSplitter split_;
  std::vector<std::vector<std::uint8_t>> frames_;
  std::vector<std::uint8_t> last_;
  std::vector<std::vector<std::uint8_t>> got_;
};

bool has(const std::vector<std::string>& v, const char* name) {
  return std::find(v.begin(), v.end(), name) != v.end();
}

}  // namespace

TEST_CASE("worldd.frame_splitter", "[worldd]") {
  msg::CharSelectReq a;
  a.name = "Tester";
  msg::ZoneJoinReq b;
  b.channel_id = 601;
  auto fa = frame_of(a), fb = frame_of(b);
  std::vector<std::uint8_t> all(fa);
  all.insert(all.end(), fb.begin(), fb.end());
  FrameSplitter sp;
  std::vector<std::vector<std::uint8_t>> got;
  auto on = [&](std::span<const std::uint8_t> f) { got.emplace_back(f.begin(), f.end()); };
  // byte by byte
  for (std::uint8_t byte : all) sp.feed(std::span<const std::uint8_t>(&byte, 1), on);
  REQUIRE(got.size() == 2);
  CHECK(got[0] == fa);
  CHECK(got[1] == fb);
  CHECK(sp.pending() == 0);
  const auto ia = fc::worldd::inspect_frame(got[0]);
  CHECK(ia.clean());
  CHECK(ia.name == "CharSelectReq");
  // a body one byte too long is flagged as a layout mismatch
  auto bad = fa;
  bad.push_back(0);
  bad[2] = static_cast<std::uint8_t>(bad[2] + 1);
  const auto ib = fc::worldd::inspect_frame(bad);
  CHECK(ib.known);
  CHECK_FALSE(ib.clean());
  CHECK(fc::worldd::format_frame_line(1.0, fc::worldd::Dir::kClientToServer, "game", 1, ib, bad, 8)
            .find("LAYOUT MISMATCH") != std::string::npos);
}

TEST_CASE("worldd.tcp_session", "[worldd]") {
  fc::world::WorldConfig wc;
  wc.rules.base_port = 47100;  // away from the real 4100.. ports of a running fc_worldd
  wc.rules.enforce_map_min_level = false;
  fc::world::WorldService world(std::move(wc));
  std::string e;
  REQUIRE(world.load(e));

  std::vector<std::string> events;
  fc::worldd::BridgeConfig bc;
  bc.login_port = 0;
  std::atomic<int> unclean{0};
  bc.on_frame = [&](fc::worldd::Dir, const std::string&, std::span<const std::uint8_t> f) {
    if (!fc::worldd::inspect_frame(f).clean()) ++unclean;
  };
  fc::worldd::TcpBridge bridge(world, bc);
  REQUIRE(bridge.start(e));
  const std::uint16_t login_port = bridge.login_port();
  std::atomic<bool> stop{false};
  std::thread server([&] {
    while (!stop) bridge.step(5);
  });

  RawClient login;
  REQUIRE(login.connect_to(login_port));
  CHECK(login.next_name() == "LoginConnectedNotify");
  msg::LoginReq lr;
  lr.account_id = "oracle";
  login.send_split(lr);
  CHECK(login.next_name() == "LoginReply");
  const auto reply = login.last_as<msg::LoginReply>();
  CHECK(reply.status == 1);
  CHECK(login.next_name() == "ServerListNotify");
  const auto sl = login.last_as<msg::ServerListNotify>();
  REQUIRE(sl.servers.size() == 11);
  std::uint32_t sanctuary_port = 0;
  for (const auto& s : sl.servers) {
    if (s.id == 15) sanctuary_port = s.port;  // id 15 = slot 0
  }
  CHECK(sanctuary_port == 47100);
  login.send_split(msg::CheckInReq{});
  CHECK(login.next_name() == "CheckInReply");

  RawClient game;
  REQUIRE(game.connect_to(static_cast<std::uint16_t>(sanctuary_port)));
  CHECK(game.next_name() == "GameConnectedNotify");
  msg::GSLoginReq gl;
  gl.login_name = "oracle";
  gl.gs_key = reply.gs_key;
  game.send_split(gl);
  CHECK(game.next_name() == "GSLoginReply");
  CHECK(game.next_name() == "MyCharListNotify");  // before ChannelListReply (A-W2-01)
  CHECK(game.next_name() == "ChannelListReply");  // no unsolicited ZoneListReply (A-W2-18)
  const auto ch = game.last_as<msg::ChannelListReply>();
  REQUIRE(ch.channels.size() == 1);
  msg::ZoneListReq zl;  // the select screen's request, as the real client sends it
  zl.f0 = ch.channels[0].channel_id;
  game.send_split(zl);
  CHECK(game.next_name() == "ZoneListReply");
  CHECK(game.last_as<msg::ZoneListReply>().zones.size() == 11);

  msg::CharCreateReq cc;
  cc.avatar_slot_1to4 = 1;
  cc.name = "Oracle";
  game.send_split(cc);
  CHECK(game.next_name() == "CharCreateReply");
  CHECK(game.last_as<msg::CharCreateReply>().status == 1);
  CHECK(has(game.drain(), "CharCreateNotify"));
  msg::CharSelectReq cs;
  cs.name = "Oracle";
  game.send_split(cs);
  CHECK(game.next_name() == "CharSelectReply");
  CHECK(game.next_name() == "AquaListNotify");  // L1b: right after CharSelectReply 1 (docs/aquarium_rules.md §2)
  msg::ZoneJoinReq zj;
  zj.channel_id = ch.channels[0].channel_id;
  game.send_split(zj);
  CHECK(game.next_name() == "ZoneJoinReply");
  CHECK(game.last_as<msg::ZoneJoinReply>().status == 1);
  const auto pushes = game.drain();
  for (const char* push : {"GameTimeNotify", "UpdateAbilityNotify", "InvenSizeNotify", "UpdateGoldNotify"}) {
    CHECK(has(pushes, push));
  }

  game.close();
  login.close();
  stop = true;
  server.join();
  CHECK(unclean == 0);
  CHECK(bridge.stats().login_accepts == 1);
  CHECK(bridge.stats().game_accepts == 1);
  bridge.stop();
}

TEST_CASE("worldd.compat_zonelist_solicited", "[worldd]") {
  fc::worldd::CompatFilter c;
  std::string e, why;
  CHECK_FALSE(c.enable("nope", e));
  REQUIRE(c.enable("all", e));
  const auto reply = frame_of(msg::ZoneListReply{});
  const auto req = frame_of(msg::ZoneListReq{});
  using fc::worldd::Dir;
  // pushed after GSLoginReply (state 2): not delivered
  CHECK_FALSE(c.pass(Dir::kServerToClient, "game", reply, why));
  CHECK(why.find("zonelist-solicited") != std::string::npos);
  // answered request: delivered once
  CHECK(c.pass(Dir::kClientToServer, "game", req, why));
  CHECK(c.pass(Dir::kServerToClient, "game", reply, why));
  CHECK_FALSE(c.pass(Dir::kServerToClient, "game", reply, why));
  // other frames always pass
  CHECK(c.pass(Dir::kServerToClient, "game", frame_of(msg::ChannelListReply{}), why));
  fc::worldd::CompatFilter off;
  CHECK(off.pass(Dir::kServerToClient, "game", reply, why));
}
