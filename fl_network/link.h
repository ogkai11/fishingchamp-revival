// In-process link: stands in for one of the original TCP connections (login
// game, report 03 §1). It is a pair of byte queues with two endpoints, "client" and
// "server". Bytes sent by one endpoint become readable at the other, in order, after an
// optional latency (tests). connect() raises the "connected" event on both endpoints.
//
// Because only bytes cross the link, the same world service could later sit behind TCP.
#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "fl_network/net_clock.h"

namespace fc::net {

class Link;

class LinkEndpoint {
 public:
  LinkEndpoint(const LinkEndpoint&) = delete;
  LinkEndpoint& operator=(const LinkEndpoint&) = delete;

  // Queues bytes for the peer. False (nothing queued) when the link is not connected.
  bool send(std::span<const std::uint8_t> bytes);
  // Appends every byte that has arrived (latency elapsed) to out; returns the count.
  std::size_t receive(std::vector<std::uint8_t>& out);
  // Bytes that have arrived and not been received yet.
  std::size_t available() const;

  bool connected() const;
  const std::string& name() const { return name_; }

  // Called on connect() / disconnect().
  std::function<void()> on_connected;
  std::function<void()> on_disconnected;

 private:
  friend class Link;
  struct Chunk {
    std::uint32_t ready_at;
    std::vector<std::uint8_t> bytes;
  };
  LinkEndpoint(Link& link, std::string name) : link_(link), name_(std::move(name)) {}

  Link& link_;
  std::string name_;
  LinkEndpoint* peer_ = nullptr;
  std::deque<Chunk> inbox_;  // bytes the peer sent to this endpoint
};

class Link {
 public:
  // clock: used for latency only; defaults to SystemClock.
  explicit Link(std::string name, const Clock& clock = SystemClock::instance());
  Link(const Link&) = delete;
  Link& operator=(const Link&) = delete;

  LinkEndpoint& client() { return client_; }
  LinkEndpoint& server() { return server_; }

  void connect();
  void disconnect();  // drops queued bytes
  bool connected() const { return connected_; }

  // Delay before sent bytes become readable (0 = immediately).
  void set_latency_ms(std::uint32_t ms) { latency_ms_ = ms; }
  std::uint32_t latency_ms() const { return latency_ms_; }
  const Clock& clock() const { return clock_; }
  const std::string& name() const { return name_; }

 private:
  std::string name_;
  const Clock& clock_;
  std::uint32_t latency_ms_ = 0;
  bool connected_ = false;
  LinkEndpoint client_;
  LinkEndpoint server_;
};

}  // namespace fc::net
