#include "fl_network/link.h"

namespace fc::net {

Link::Link(std::string name, const Clock& clock)
    : name_(std::move(name)), clock_(clock), client_(*this, "client"), server_(*this, "server") {
  client_.peer_ = &server_;
  server_.peer_ = &client_;
}

void Link::connect() {
  if (connected_) return;
  connected_ = true;
  if (client_.on_connected) client_.on_connected();
  if (server_.on_connected) server_.on_connected();
}

void Link::disconnect() {
  if (!connected_) return;
  connected_ = false;
  client_.inbox_.clear();
  server_.inbox_.clear();
  if (client_.on_disconnected) client_.on_disconnected();
  if (server_.on_disconnected) server_.on_disconnected();
}

bool LinkEndpoint::connected() const { return link_.connected(); }

bool LinkEndpoint::send(std::span<const std::uint8_t> bytes) {
  if (!link_.connected()) return false;
  if (bytes.empty()) return true;
  const std::uint32_t ready = link_.clock().now_ms() + link_.latency_ms();
  peer_->inbox_.push_back(Chunk{ready, std::vector<std::uint8_t>(bytes.begin(), bytes.end())});
  return true;
}

std::size_t LinkEndpoint::available() const {
  const std::uint32_t now = link_.clock().now_ms();
  std::size_t n = 0;
  for (const Chunk& c : inbox_) {
    // Signed difference keeps the comparison right across the 32-bit wrap.
    if (static_cast<std::int32_t>(now - c.ready_at) < 0) break;  // keep order: stop at the first not-ready chunk
    n += c.bytes.size();
  }
  return n;
}

std::size_t LinkEndpoint::receive(std::vector<std::uint8_t>& out) {
  const std::uint32_t now = link_.clock().now_ms();
  std::size_t n = 0;
  while (!inbox_.empty() && static_cast<std::int32_t>(now - inbox_.front().ready_at) >= 0) {
    const auto& b = inbox_.front().bytes;
    out.insert(out.end(), b.begin(), b.end());
    n += b.size();
    inbox_.pop_front();
  }
  return n;
}

}  // namespace fc::net
