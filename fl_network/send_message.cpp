#include "fl_network/send_message.h"

#include "fl_network/generated/messages.h"
#include "fl_network/net_log.h"

namespace fc::net {

bool SendLimiter::should_drop(int slot) {
  if (slot == -1 || !in_range(slot)) return false;
  const auto i = static_cast<std::size_t>(slot);
  const std::uint32_t now = clock_.now_ms();
  if (!pending_[i]) {
    pending_[i] = true;
    last_ms_[i] = now;
    return false;
  }
  if (now - last_ms_[i] > kWindowMs) {  // unsigned 32-bit difference, like timeGetTime() math
    last_ms_[i] = now;
    return false;
  }
  return true;
}

void SendLimiter::reset(int slot) {
  if (!in_range(slot)) return;
  const auto i = static_cast<std::size_t>(slot);
  pending_[i] = false;
  last_ms_[i] = 0;
}

NetClient::NetClient(const Clock& clock)
    : clock_(clock), login_("login", packets_), game_("game", packets_), limiter_(clock) {}

void NetClient::system_message(int id) {
  net_logf(NetLogLevel::kInfo, "system message {:#x}", id);
  if (on_system_message) on_system_message(id);
}

SendResult NetClient::send_game(const Message& m, int limiter_slot) {
  if (limiter_.should_drop(limiter_slot)) {
    net_logf(NetLogLevel::kDebug, "send limiter: dropped {} (slot {})", m.get_name(), limiter_slot);
    return SendResult::kDropped;
  }
  if (!game_.send(m)) {
    system_message(kMsgSendFailed);
    return SendResult::kNotConnected;
  }
  return SendResult::kSent;
}

SendResult NetClient::send_login(const Message& m) {
  if (!login_.send(m)) {
    system_message(kMsgSendFailed);
    return SendResult::kNotConnected;
  }
  return SendResult::kSent;
}

int NetClient::pump() { return login_.pump() + game_.pump(); }

SendResult send_game_unlimited(NetClient& net, const Message& m) { return net.send_game(m, -1); }

SendResult send_logout_req(NetClient& net, const msg::LogoutReq& m) {
  if (net.login().connected()) return net.send_login(m);
  if (net.game().connected()) return net.send_game(m, -1);
  return SendResult::kNotConnected;
}

}  // namespace fc::net
