#include "fl_network/connection.h"

#include <span>

#include "fl_network/net_log.h"

namespace fc::net {

void Connection::attach(LinkEndpoint* endpoint) {
  endpoint_ = endpoint;
  rx_.clear();
  rx_pos_ = 0;
}

bool Connection::send(const Message& m) {
  if (!connected()) {
    net_logf(NetLogLevel::kInfo, "NetblasterClient({}) is disconnected Couldn't send Packet({})", name_,
             m.get_name());
    return false;
  }
  std::vector<std::uint8_t> frame;
  if (!encode_frame(m, frame)) {
    net_logf(NetLogLevel::kError, "{}: cannot encode Packet({})", name_, m.get_name());
    return false;
  }
  if (!endpoint_->send(frame)) return false;
  ++stats_.frames_sent;
  if (observer_) observer_(m, true);
  return true;
}

// The loop peeks the 4-byte header, stops when fewer than
// body_len + 4 bytes are buffered, asks the PacketManager for a new instance
// unknown opcode -> skip body_len + 4. Otherwise skip the header,
// Deserialize, run the packet censor and execute, then delete the
// instance. The censor tests bit 1 of a third per-opcode table; the
// constructor zeroes it and no other code addresses it, so it never fires: not ported.
//
// Difference on purpose (A-W1-04): the original lets Deserialize read straight from the socket
// buffer and never checks it against body_len, so a short or long body desyncs the stream. We
// decode from exactly body_len bytes and always continue at the next frame; a mismatch is logged.
int Connection::pump() {
  if (endpoint_) endpoint_->receive(rx_);
  int handled = 0;
  while (rx_.size() - rx_pos_ >= kFrameHeaderSize) {
    const std::uint8_t* h = rx_.data() + rx_pos_;
    const auto opcode = static_cast<std::uint16_t>(h[0] | (h[1] << 8));
    const auto body_len = static_cast<std::uint16_t>(h[2] | (h[3] << 8));
    if (rx_.size() - rx_pos_ < kFrameHeaderSize + body_len) break;  // wait for the rest
    std::unique_ptr<Message> msg = packets_.create_packet(opcode);
    if (!msg) {
      rx_pos_ += kFrameHeaderSize + body_len;
      ++stats_.frames_skipped_unknown;
      ++handled;
      continue;
    }
    StreamReader r(std::span<const std::uint8_t>(rx_.data() + rx_pos_ + kFrameHeaderSize, body_len));
    const bool ok = msg->deserialize(r) && r.ok();
    rx_pos_ += kFrameHeaderSize + body_len;
    ++handled;
    if (!ok || r.consumed() != body_len) {
      ++stats_.frames_bad_body;
      net_logf(NetLogLevel::kError, "{}: Packet({}:{}) body {} bytes, decoder used {}{}{}", name_, opcode,
               msg->get_name(), body_len, r.consumed(), ok ? "" : ", failed: ", ok ? "" : r.error());
      if (!ok) continue;  // never hand a half-decoded message to a handler
    }
    ++stats_.frames_dispatched;
    if (observer_) observer_(*msg, false);
    packets_.execute(*this, *msg);
  }
  // Drop consumed bytes now and then (not on every frame).
  if (rx_pos_ == rx_.size()) {
    rx_.clear();
    rx_pos_ = 0;
  } else if (rx_pos_ > 4096) {
    rx_.erase(rx_.begin(), rx_.begin() + static_cast<std::ptrdiff_t>(rx_pos_));
    rx_pos_ = 0;
  }
  return handled;
}

}  // namespace fc::net
