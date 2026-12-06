// W1 acceptance: the send path with the 4000 ms same-slot limiter
// the login send and the generated Send* functions.
#include <catch2/catch_test_macros.hpp>

#include <map>
#include <set>

#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/register.h"
#include "fl_network/link.h"
#include "fl_network/send_message.h"

using namespace fc::net;

namespace {

struct Fixture {
  FakeClock clock{100000};
  Link login_link{"login", clock};
  Link game_link{"game", clock};
  NetClient net{clock};
  std::vector<int> system_messages;
  Fixture() {
    register_client_packets(net.packets());
    net.login().attach(&login_link.client());
    net.game().attach(&game_link.client());
    login_link.connect();
    game_link.connect();
    net.on_system_message = [this](int id) { system_messages.push_back(id); };
  }
  // Opcodes of the frames that reached the server end of a link.
  static std::vector<std::uint16_t> frames_at(Link& link) {
    std::vector<std::uint8_t> b;
    link.server().receive(b);
    std::vector<std::uint16_t> ops;
    for (std::size_t p = 0; p + 4 <= b.size();) {
      ops.push_back(static_cast<std::uint16_t>(b[p] | (b[p + 1] << 8)));
      p += 4 + static_cast<std::size_t>(b[p + 2] | (b[p + 3] << 8));
    }
    return ops;
  }
};

}  // namespace

TEST_CASE("protocol.limiter.same_slot_within_4000ms_is_dropped", "[protocol]") {
  Fixture fx;
  msg::CharCreateReq m;  // limiter slot 1
  m.name = "fisher";
  const std::uint32_t t0 = fx.clock.now_ms();
  REQUIRE(send_char_create_req(fx.net, m) == SendResult::kSent);
  fx.clock.set(t0 + 1);
  REQUIRE(send_char_create_req(fx.net, m) == SendResult::kDropped);
  fx.clock.set(t0 + 3999);
  REQUIRE(send_char_create_req(fx.net, m) == SendResult::kDropped);
  fx.clock.set(t0 + 4000);  // "4000 < now - last" is false at exactly 4000
  REQUIRE(send_char_create_req(fx.net, m) == SendResult::kDropped);
  fx.clock.set(t0 + 4001);
  REQUIRE(send_char_create_req(fx.net, m) == SendResult::kSent);
  fx.clock.set(t0 + 4002);  // the window restarts at the last send that went out
  REQUIRE(send_char_create_req(fx.net, m) == SendResult::kDropped);
  REQUIRE(Fixture::frames_at(fx.game_link) ==
          std::vector<std::uint16_t>{msg::CharCreateReq::kOpcode, msg::CharCreateReq::kOpcode});
  REQUIRE(fx.system_messages.empty());  // a dropped send shows nothing
}

TEST_CASE("protocol.limiter.reply_reset_reopens_the_slot", "[protocol]") {
  Fixture fx;
  msg::CharCreateReq m;
  REQUIRE(send_char_create_req(fx.net, m) == SendResult::kSent);
  REQUIRE(fx.net.limiter().pending(1));
  fx.net.limiter().reset(1);  // CharCreateReply handler
  REQUIRE_FALSE(fx.net.limiter().pending(1));
  REQUIRE(send_char_create_req(fx.net, m) == SendResult::kSent);
  // Other slots are independent.
  msg::ItemMoveReq move;  // slot 0
  REQUIRE(send_item_move_req(fx.net, move) == SendResult::kSent);
  REQUIRE(send_item_move_req(fx.net, move) == SendResult::kDropped);
  REQUIRE(send_char_create_req(fx.net, m) == SendResult::kDropped);
  // The two name handlers pass their opcode instead of the slot (A-W1-06): ignored safely.
  fx.net.limiter().reset(0x26A);
  fx.net.limiter().reset(0x26C);
  fx.net.limiter().reset(-1);
  REQUIRE(fx.net.limiter().pending(0));
}

TEST_CASE("protocol.limiter.slot_minus_one_is_never_dropped", "[protocol]") {
  Fixture fx;
  msg::ZoneJoinReq m;  // slot -1
  for (int i = 0; i < 100; ++i) REQUIRE(send_zone_join_req(fx.net, m) == SendResult::kSent);
  REQUIRE(Fixture::frames_at(fx.game_link).size() == 100);
  msg::Ping p;  // used by the Ping handler to echo
  for (int i = 0; i < 10; ++i) REQUIRE(send_game_unlimited(fx.net, p) == SendResult::kSent);
  REQUIRE(Fixture::frames_at(fx.game_link).size() == 10);
}

TEST_CASE("protocol.limiter.clock_wraparound", "[protocol]") {
  Fixture fx;
  fx.clock.set(0xFFFFFF00u);
  msg::CheckOutReq m;  // slot 2
  REQUIRE(send_check_out_req(fx.net, m) == SendResult::kSent);
  fx.clock.set(0x00000100u);  // 0x200 = 512 ms later, across the 32-bit wrap: dropped
  REQUIRE(send_check_out_req(fx.net, m) == SendResult::kDropped);
  fx.clock.set(0x00000EA0u);  // 0xFA0 = 4000 ms later: still dropped
  REQUIRE(send_check_out_req(fx.net, m) == SendResult::kDropped);
  fx.clock.set(0x00000EA1u);  // 4001 ms later: sent
  REQUIRE(send_check_out_req(fx.net, m) == SendResult::kSent);
}

TEST_CASE("protocol.send.connections_and_failures", "[protocol]") {
  Fixture fx;
  msg::LoginReq login;  // login connection
  login.account_id = "fisher";
  REQUIRE(send_login_req(fx.net, login) == SendResult::kSent);
  REQUIRE(Fixture::frames_at(fx.login_link) == std::vector<std::uint16_t>{msg::LoginReq::kOpcode});
  REQUIRE(Fixture::frames_at(fx.game_link).empty());

  msg::LogoutReq out;  // login if connected, else game
  REQUIRE(send_logout_req(fx.net, out) == SendResult::kSent);
  REQUIRE(Fixture::frames_at(fx.login_link) == std::vector<std::uint16_t>{msg::LogoutReq::kOpcode});
  fx.login_link.disconnect();
  REQUIRE(send_logout_req(fx.net, out) == SendResult::kSent);
  REQUIRE(Fixture::frames_at(fx.game_link) == std::vector<std::uint16_t>{msg::LogoutReq::kOpcode});

  // A send on a closed connection: system message 0x3A, like.
  REQUIRE(send_login_req(fx.net, login) == SendResult::kNotConnected);
  fx.game_link.disconnect();
  REQUIRE(send_zone_list_req(fx.net, msg::ZoneListReq{}) == SendResult::kNotConnected);
  REQUIRE(fx.system_messages == std::vector<int>{kMsgSendFailed, kMsgSendFailed});
  REQUIRE(send_logout_req(fx.net, out) == SendResult::kNotConnected);
}

TEST_CASE("protocol.send.sender_table_matches_the_original", "[protocol]") {
  const auto senders = all_senders();
  REQUIRE(senders.size() == 81);
  std::map<std::uint16_t, int> slot_of;
  std::set<std::uint16_t> sent;
  int login = 0;
  for (const auto& s : senders) {
    sent.insert(s.opcode);
    const auto* info = msg::find_message_info(s.opcode);
    REQUIRE(info);
    REQUIRE(info->direction != Direction::kServerToClient);
    if (s.login_connection) {
      ++login;
      REQUIRE(s.limiter_slot == -1);
    }
    if (s.limiter_slot >= 0) slot_of[s.opcode] = s.limiter_slot;
  }
  REQUIRE(login == 2);  // LoginReq, CheckInReq (+ LogoutReq, hand-written)
  // The 12 limiter slots (call sites with a slot != -1).
  const std::map<std::uint16_t, int> want = {
      {msg::ItemMoveReq::kOpcode, 0},          {msg::CharCreateReq::kOpcode, 1},
      {msg::CheckOutReq::kOpcode, 2},          {msg::CatalogUpdateReq::kOpcode, 3},
      {msg::StartQuestReq::kOpcode, 4},        {msg::FinishQuestReq::kOpcode, 5},
      {msg::FailQuestReq::kOpcode, 6},         {msg::CharNameCheckReq::kOpcode, 7},
      {msg::CharChangeNameReq::kOpcode, 8},    {msg::CashRefreshGameClientReq::kOpcode, 9},
      {msg::CashItemBuyGameClientReq::kOpcode, 10}, {msg::TMTStartReq::kOpcode, 11}};
  REQUIRE(slot_of == want);
  // Every client-to-server message has a sender, except LogoutReq (hand-written: two
  // connections) and the two "both" messages the client only answers (Ping, TMTModifyRelay).
  std::set<std::string_view> unsent;
  for (const auto& i : msg::all_message_infos())
    if (i.direction != Direction::kServerToClient && !sent.count(i.opcode)) unsent.insert(i.name);
  REQUIRE(unsent == std::set<std::string_view>{"LogoutReq", "Ping", "TMTModifyRelay"});
}
