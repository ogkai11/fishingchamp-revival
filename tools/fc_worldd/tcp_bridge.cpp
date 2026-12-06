#include "tools/fc_worldd/tcp_bridge.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <chrono>
#include <format>

namespace fc::worldd {

struct TcpBridge::Sock {
  SOCKET s = INVALID_SOCKET;
  bool login = false;
  std::string name;               // "login" | "game"
  net::Link* link = nullptr;
  std::vector<std::uint8_t> out;  // world -> client bytes not written yet
  FrameSplitter in_split;         // client -> world
  FrameSplitter out_split;        // world -> client
};

namespace {

std::string wsa_text(int code) { return std::format("WSA error {}", code); }

}  // namespace

TcpBridge::TcpBridge(world::WorldService& world, BridgeConfig config) : world_(world), config_(std::move(config)) {}

TcpBridge::~TcpBridge() { stop(); }

void TcpBridge::event(const std::string& text) {
  if (config_.on_event) config_.on_event(text);
}

bool TcpBridge::login_open() const { return login_ != nullptr; }
bool TcpBridge::game_open() const { return game_ != nullptr; }

bool TcpBridge::start(std::string& error) {
  WSADATA wsa{};
  if (const int r = WSAStartup(MAKEWORD(2, 2), &wsa); r != 0) {
    error = "WSAStartup failed: " + wsa_text(r);
    return false;
  }
  wsa_ = true;
  auto listen_on = [&](std::uint16_t port, bool login, int slot) -> bool {
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
      error = "socket: " + wsa_text(WSAGetLastError());
      return false;
    }
    // No SO_REUSEADDR: on Windows it would let two servers share the port silently.
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    if (inet_pton(AF_INET, config_.listen_host.c_str(), &a.sin_addr) != 1) {
      closesocket(s);
      error = "bad listen host " + config_.listen_host;
      return false;
    }
    if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || listen(s, 4) != 0) {
      const int e = WSAGetLastError();
      closesocket(s);
      error = std::format("cannot listen on {}:{} ({})", config_.listen_host, port,
                          e == WSAEADDRINUSE ? "port in use - is another server (stub_server.py?) running" : wsa_text(e));
      return false;
    }
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    sockaddr_in bound{};
    int len = sizeof bound;
    getsockname(s, reinterpret_cast<sockaddr*>(&bound), &len);
    const std::uint16_t actual = ntohs(bound.sin_port);
    listeners_.push_back(Listener{static_cast<std::uintptr_t>(s), login, slot, actual});
    if (login) login_port_ = actual;
    return true;
  };
  if (!listen_on(config_.login_port, true, -1)) {
    stop();
    return false;
  }
  const world::WorldRules& rules = world_.rules();
  for (const world::MapRule& m : rules.maps) {
    if (!m.enabled) continue;
    if (!listen_on(static_cast<std::uint16_t>(rules.port_of_slot(m.index)), false, m.index)) {
      stop();
      return false;
    }
  }
  running_ = true;
  event(std::format("listening: login {}:{}, {} map server port(s) from {}", config_.listen_host, login_port_,
                    listeners_.size() - 1, rules.port_of_slot(0)));
  return true;
}

void TcpBridge::stop() {
  if (login_) close_sock(login_, "server stopping");
  if (game_) close_sock(game_, "server stopping");
  for (const Listener& l : listeners_) closesocket(static_cast<SOCKET>(l.s));
  listeners_.clear();
  running_ = false;
  if (wsa_) {
    WSACleanup();
    wsa_ = false;
  }
}

void TcpBridge::close_sock(std::unique_ptr<Sock>& s, const char* why) {
  if (!s) return;
  if (s->out.size() > 0) event(std::format("{}: {} unsent byte(s) dropped", s->name, s->out.size()));
  if (s->in_split.pending() > 0)
    event(std::format("{}: {} byte(s) of an incomplete client frame dropped", s->name, s->in_split.pending()));
  closesocket(s->s);
  if (s->link && s->link->connected()) s->link->disconnect();
  event(std::format("{} connection closed ({})", s->name, why));
  s.reset();
}

void TcpBridge::accept_on(const Listener& l) {
  sockaddr_in peer{};
  int len = sizeof peer;
  SOCKET c = accept(static_cast<SOCKET>(l.s), reinterpret_cast<sockaddr*>(&peer), &len);
  if (c == INVALID_SOCKET) return;
  u_long nb = 1;
  ioctlsocket(c, FIONBIO, &nb);
  BOOL nodelay = TRUE;
  setsockopt(c, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&nodelay), sizeof nodelay);
  char ip[INET_ADDRSTRLEN] = {};
  inet_ntop(AF_INET, &peer.sin_addr, ip, sizeof ip);

  auto s = std::make_unique<Sock>();
  s->s = c;
  s->login = l.login;
  s->name = l.login ? "login" : "game";
  if (l.login) {
    if (login_) close_sock(login_, "replaced by a new login connection");
    s->link = &world_.login_link();
    login_ = std::move(s);
    ++stats_.login_accepts;
    event(std::format("login connection from {}:{}", ip, ntohs(peer.sin_port)));
    world_.connect_login();  // the world greets with LoginConnectedNotify
    drain_link(login_);
  } else {
    if (game_) close_sock(game_, "replaced by a new game connection");
    s->link = &world_.game_link();
    game_ = std::move(s);
    game_slot_ = l.slot;
    ++stats_.game_accepts;
    event(std::format("game connection from {}:{} on port {} (Map Select slot {})", ip, ntohs(peer.sin_port), l.port,
                      l.slot));
    if (!world_.connect_game(world_.rules().server_host, l.port)) {
      close_sock(game_, "the world has no map server on this port");
      return;
    }
    drain_link(game_);
  }
}

// Socket -> link. False when the socket closed.
bool TcpBridge::read_sock(std::unique_ptr<Sock>& s) {
  std::uint8_t buf[16384];
  for (;;) {
    const int n = recv(s->s, reinterpret_cast<char*>(buf), sizeof buf, 0);
    if (n > 0) {
      const std::span<const std::uint8_t> bytes(buf, static_cast<std::size_t>(n));
      stats_.bytes_in += static_cast<std::uint64_t>(n);
      stats_.frames_in += s->in_split.feed(bytes, [&](std::span<const std::uint8_t> f) {
        if (config_.on_frame) config_.on_frame(Dir::kClientToServer, s->name, f);
        std::string why;  // client frames are never dropped; the filter only tracks requests
        if (config_.compat) config_.compat->pass(Dir::kClientToServer, s->name, f, why);
      });
      if (!s->link->connected() || !s->link->client().send(bytes)) {
        event(std::format("{}: {} byte(s) from the client dropped (world link not connected)", s->name, n));
      }
      continue;
    }
    if (n == 0) {
      close_sock(s, "closed by the client");
      return false;
    }
    const int e = WSAGetLastError();
    if (e == WSAEWOULDBLOCK) return true;
    close_sock(s, e == WSAECONNRESET ? "reset by the client" : "recv error");
    return false;
  }
}

// Link -> pending output (split into frames for the log).
void TcpBridge::drain_link(std::unique_ptr<Sock>& s) {
  if (!s) return;
  std::vector<std::uint8_t> bytes;
  s->link->client().receive(bytes);
  if (bytes.empty()) return;
  stats_.frames_out += s->out_split.feed(bytes, [&](std::span<const std::uint8_t> f) {
    if (config_.on_frame) config_.on_frame(Dir::kServerToClient, s->name, f);
    std::string why;
    if (config_.compat && !config_.compat->pass(Dir::kServerToClient, s->name, f, why)) {
      ++stats_.frames_dropped;
      event(std::format("{}: frame 0x{:04X} {} NOT delivered (compat rule {})", s->name, inspect_frame(f).opcode,
                        inspect_frame(f).name, why));
      return;
    }
    s->out.insert(s->out.end(), f.begin(), f.end());
  });
  flush_sock(s);
}

void TcpBridge::flush_sock(std::unique_ptr<Sock>& s) {
  while (s && !s->out.empty()) {
    const int n = send(s->s, reinterpret_cast<const char*>(s->out.data()), static_cast<int>(s->out.size()), 0);
    if (n > 0) {
      stats_.bytes_out += static_cast<std::uint64_t>(n);
      s->out.erase(s->out.begin(), s->out.begin() + n);
      continue;
    }
    const int e = WSAGetLastError();
    if (e == WSAEWOULDBLOCK) return;  // the rest goes when the socket is writable
    close_sock(s, "send error");
    return;
  }
}

bool TcpBridge::step(int timeout_ms) {
  if (!running_) return false;
  fd_set rd, wr;
  FD_ZERO(&rd);
  FD_ZERO(&wr);
  for (const Listener& l : listeners_) FD_SET(static_cast<SOCKET>(l.s), &rd);
  for (auto* p : {&login_, &game_}) {
    if (!*p) continue;
    FD_SET((*p)->s, &rd);
    if (!(*p)->out.empty()) FD_SET((*p)->s, &wr);
  }
  timeval tv{timeout_ms / 1000, (timeout_ms % 1000) * 1000};
  const int r = select(0, &rd, &wr, nullptr, &tv);
  if (r == SOCKET_ERROR) {
    event("select failed: " + wsa_text(WSAGetLastError()));
    return false;
  }
  if (r > 0) {
    for (const Listener& l : listeners_) {
      if (FD_ISSET(static_cast<SOCKET>(l.s), &rd)) accept_on(l);
    }
    for (auto* p : {&login_, &game_}) {
      if (*p && FD_ISSET((*p)->s, &rd)) read_sock(*p);
    }
  }
  // Real elapsed time: the world's timers (W4 bite delay, bite expiry) run on dt.
  const auto now = std::chrono::steady_clock::now();
  float dt = 0.0f;
  if (last_tick_.time_since_epoch().count() != 0)
    dt = std::chrono::duration<float>(now - last_tick_).count();
  last_tick_ = now;
  world_.tick(dt);  // answers everything the client sent, advances the world clocks
  drain_link(login_);
  drain_link(game_);
  for (auto* p : {&login_, &game_}) {
    if (*p) flush_sock(*p);
  }
  return true;
}

}  // namespace fc::worldd
