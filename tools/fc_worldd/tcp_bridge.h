// TCP framing adapter around the world service (phase O1).
//
// The original client has two TCP connections (report 03 §1): the login socket to
// 127.0.0.1:4000 (string, port 0xFA0 mode 1, patched copy) and the game
// socket to the host/port of the Map Select slot's ServerList record (mode 0).
// The world service (W2) owns two in-process links whose "client" endpoints stand where the
// client's sockets would be. TcpBridge listens on the login port and on one port per enabled map
// server (rules: host, base_port + slot, A-W2-04) and copies bytes both ways:
//
//   accept on the login port      -> WorldService::connect_login()   (the world greets with 0x03)
//   accept on map server port P   -> WorldService::connect_game(host, P)   (greets with 0x09)
//   socket bytes                  -> link.client().send()   -> world.tick() answers
//   link.client().receive()       -> socket
//   socket closed                 -> link.disconnect()
//
// Single-threaded: step() runs one select() round. Every frame in both directions is reported
// to the frame sink (split with FrameSplitter, decoded with the W1 codec).
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "tools/fc_worldd/compat.h"
#include "tools/fc_worldd/frame_log.h"
#include "world/world_service.h"

namespace fc::worldd {

struct BridgeConfig {
  std::string listen_host = "127.0.0.1";
  std::uint16_t login_port = 4000;  // 0 = any free port (tests)
  // Called for every whole frame that crossed a socket. link = "login" | "game".
  std::function<void(Dir dir, const std::string& link, std::span<const std::uint8_t> frame)> on_frame;
  // Optional adapter-side workarounds (compat.h); frames it rejects are not delivered and are
  // reported through on_event. nullptr = deliver everything the world sends.
  CompatFilter* compat = nullptr;
  // Connection events ("login accepted", "game closed", ...), for the log.
  std::function<void(const std::string& text)> on_event;
};

class TcpBridge {
 public:
  TcpBridge(world::WorldService& world, BridgeConfig config);
  ~TcpBridge();
  TcpBridge(const TcpBridge&) = delete;
  TcpBridge& operator=(const TcpBridge&) = delete;

  // WSAStartup + binds the login port and every enabled map server port. False + error when a
  // port cannot be bound (another server, e.g. the old stub, still running).
  bool start(std::string& error);
  void stop();

  // One round: waits up to timeout_ms for socket activity, accepts, reads, ticks the world,
  // writes. Returns false after stop() or a fatal socket error.
  bool step(int timeout_ms);

  std::uint16_t login_port() const { return login_port_; }
  bool login_open() const;
  bool game_open() const;
  int game_slot() const { return game_slot_; }

  struct Stats {
    std::uint64_t frames_in = 0, frames_out = 0;
    std::uint64_t bytes_in = 0, bytes_out = 0;
    std::uint64_t login_accepts = 0, game_accepts = 0;
    std::uint64_t frames_dropped = 0;  // by the compat filter
  };
  const Stats& stats() const { return stats_; }

 private:
  struct Sock;
  struct Listener {
    std::uintptr_t s;
    bool login;
    int slot;
    std::uint16_t port;
  };

  void event(const std::string& text);
  void accept_on(const Listener& l);
  void close_sock(std::unique_ptr<Sock>& s, const char* why);
  bool read_sock(std::unique_ptr<Sock>& s);
  void flush_sock(std::unique_ptr<Sock>& s);
  void drain_link(std::unique_ptr<Sock>& s);

  world::WorldService& world_;
  BridgeConfig config_;
  bool wsa_ = false;
  bool running_ = false;
  std::uint16_t login_port_ = 0;
  std::vector<Listener> listeners_;
  std::unique_ptr<Sock> login_;
  std::unique_ptr<Sock> game_;
  int game_slot_ = -1;
  Stats stats_;
  std::chrono::steady_clock::time_point last_tick_{};  // previous world tick (dt source)
};

}  // namespace fc::worldd
