// One side of a connection: frames out, receive buffer and dispatch in (FL_NETWORK).
//
// Client side: the two original connections (login, game) are Connections
// attached to the client endpoint of a Link. The world service (W2) uses the same class on the
// server endpoint with its own PacketManager holding the client-to-server prototypes.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "fl_network/link.h"
#include "fl_network/message.h"
#include "fl_network/packet_manager.h"

namespace fc::net {

class Connection {
 public:
  Connection(std::string name, PacketManager& packets) : name_(std::move(name)), packets_(packets) {}
  Connection(const Connection&) = delete;
  Connection& operator=(const Connection&) = delete;

  // Uses this endpoint for sending and receiving (nullptr detaches). Clears the receive buffer.
  void attach(LinkEndpoint* endpoint);
  LinkEndpoint* endpoint() const { return endpoint_; }
  // true when a socket exists and is connected.
  bool connected() const { return endpoint_ && endpoint_->connected(); }

  // NetblasterClient send: frames the message and queues it. False when not
  // connected ("NetblasterClient(%s) is disconnected Couldn't send Packet(...)") or when the
  // message cannot be encoded.
  bool send(const Message& m);

  // receive loop: takes the arrived bytes, then for every complete frame
  // (4-byte header + body_len bytes) creates the message from its opcode, deserializes it and
  // runs its handler. Unknown opcodes are skipped by length. An incomplete frame waits for the
  // next pump. Returns the number of frames handled (dispatched or skipped).
  int pump();

  const std::string& name() const { return name_; }
  PacketManager& packets() const { return packets_; }
  std::size_t buffered() const { return rx_.size() - rx_pos_; }

  // Counters for tests and diagnostics.
  struct Stats {
    std::uint64_t frames_dispatched = 0;
    std::uint64_t frames_skipped_unknown = 0;  // no prototype for the opcode
    std::uint64_t frames_bad_body = 0;         // decode failed or body length mismatch
    std::uint64_t frames_sent = 0;
  };
  const Stats& stats() const { return stats_; }

  // Ours (W2): called for every message sent (outgoing = true, after it was queued) and every
  // message received (outgoing = false, after decoding, before its handler runs). The scenario
  // MessageProbe (`waitmsg`) and the world service's traffic checks use it.
  using Observer = std::function<void(const Message& m, bool outgoing)>;
  void set_observer(Observer observer) { observer_ = std::move(observer); }

 private:
  std::string name_;
  PacketManager& packets_;
  LinkEndpoint* endpoint_ = nullptr;
  std::vector<std::uint8_t> rx_;
  std::size_t rx_pos_ = 0;
  Stats stats_;
  Observer observer_;
};

}  // namespace fc::net
