// Client network state and the send path (FL_NETWORK SendMessage.cpp).
//
// The original keeps three globals: the login connection, the game connection
// the send limiter. NetClient owns the same three plus the client's
// PacketManager (the original's).
//
// Send paths (report 03 §1):
//   game send: limiter check, then send on the game connection; when the send
//        fails (not connected) the UI shows system message 0x3A ((0x2089000,2,0x3A,0)).
//   login send: send on the login connection, same 0x3A message on failure.
//   game send with slot -1 (the Ping handler echoes through it).
//   logout: login connection if connected, else game connection (slot -1).
//
// Send limiter (ctor, check, reset): 12 slots. A send with
// slot s != -1 is dropped while the previous send of slot s is pending and at most 4000 ms old;
// a reply handler resets the slot. Slot -1 is never limited. The slots used by the original:
//   0 ItemMoveReq      1 CharCreateReq        2 CheckOutReq          3 CatalogUpdateReq
//   4 StartQuestReq    5 FinishQuestReq       6 FailQuestReq         7 CharNameCheckReq
//   8 CharChangeNameReq 9 CashRefreshGameClientReq 10 CashItemBuyGameClientReq 11 TMTStartReq
#pragma once

#include <array>
#include <cstdint>
#include <functional>

#include "fl_network/connection.h"
#include "fl_network/link.h"
#include "fl_network/message.h"
#include "fl_network/net_clock.h"
#include "fl_network/packet_manager.h"

namespace fc::net {

// System message the original shows when a send fails (GAMEINMESSAGE index 0x3A).
inline constexpr int kMsgSendFailed = 0x3A;

class SendLimiter {
 public:
  static constexpr int kSlotCount = 12;            // two arrays of 0x30 bytes
  static constexpr std::uint32_t kWindowMs = 4000;  // "4000 < now - last"

  explicit SendLimiter(const Clock& clock) : clock_(clock) {}

  // True = drop this send. Slot -1 is never dropped. A slot outside 0..11
  // is never dropped either (the original would index past its arrays; no caller does).
  bool should_drop(int slot);
  // Out-of-range slots are ignored: the CharNameCheckReply
  // CharChangeNameReply handlers pass their opcode (0x26A/0x26C) instead of slot
  // 7/8, which in the original writes outside the arrays (A-W1-06).
  void reset(int slot);

  bool pending(int slot) const { return in_range(slot) && pending_[static_cast<std::size_t>(slot)]; }

 private:
  static bool in_range(int slot) { return slot >= 0 && slot < kSlotCount; }
  const Clock& clock_;
  std::array<bool, kSlotCount> pending_{};
  std::array<std::uint32_t, kSlotCount> last_ms_{};
};

enum class SendResult {
  kSent,          // queued on the connection
  kDropped,       // limiter: same slot within 4000 ms (the original returns 0 here)
  kNotConnected,  // connection down or message not encodable (system message 0x3A shown)
};

class NetClient {
 public:
  explicit NetClient(const Clock& clock = SystemClock::instance());
  NetClient(const NetClient&) = delete;
  NetClient& operator=(const NetClient&) = delete;

  PacketManager& packets() { return packets_; }
  Connection& login() { return login_; }
  Connection& game() { return game_; }
  SendLimiter& limiter() { return limiter_; }
  const Clock& clock() const { return clock_; }

  SendResult send_game(const Message& m, int limiter_slot);
  SendResult send_login(const Message& m);

  // Pumps both connections (login first, then game); returns frames handled.
  int pump();

  // Called with a GAMEINMESSAGE id when the original would show a system message
  // ((0x2089000, 2, id, 0)); the UI (U1+) connects it. Default: log only.
  std::function<void(int message_id)> on_system_message;

 private:
  void system_message(int id);

  const Clock& clock_;
  PacketManager packets_;
  Connection login_;
  Connection game_;
  SendLimiter limiter_;
};

// game send with slot -1 (any message; the Ping handler echoes with it).
SendResult send_game_unlimited(NetClient& net, const Message& m);

}  // namespace fc::net

// The generated per-function senders (send_zone_join_req, ...) live in
// fl_network/generated/senders.h; send_logout_req is hand-written (two connections).
namespace fc::net::msg {
struct LogoutReq;
}
namespace fc::net {
// LogoutReq on the login connection when it is connected, else on the game
// connection with slot -1, else not sent.
SendResult send_logout_req(NetClient& net, const msg::LogoutReq& m);
}  // namespace fc::net
