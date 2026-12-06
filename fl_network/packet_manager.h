// PacketManager: message prototypes and handlers indexed by opcode (FL_NETWORK).
//
// object: prototypes at mgr[opcode*4], handlers at mgr+4000+opcode*4, so both tables have
// 1000 entries (opcodes 0..999). Filled once at startup (148 messages + 148
// handlers, report 03 §1).
//   registerPacket "PacketManager::registerPacket - already registered packet(%d)"
//   registerHandler "PacketManager - Registed Handler(%d:%s)"
//   createPacket "PacketManager::createPacket - PID(%d) is not register"
//   execute "PacketManager::execute - Packet(%d) handler is not register!"
//
// Handler objects in the original have Process(conn, msg), GetOpcode,
// GetName (UPPER_SNAKE). Here a handler is a function plus its opcode and name.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "fl_network/message.h"

namespace fc::net {

class Connection;

using HandlerFn = std::function<void(Connection& conn, Message& msg)>;

struct PacketHandler {
  std::uint16_t opcode = 0;
  std::string name;  // UPPER_SNAKE, as the original GetName returns
  HandlerFn process;
};

class PacketManager {
 public:
  static constexpr std::size_t kTableSize = 1000;  // 4000-byte tables of 4-byte pointers

  // False (and a log line) if the opcode already has a prototype or is >= 1000.
  bool register_packet(std::unique_ptr<Message> prototype);
  // False if the opcode already has a handler.
  bool register_handler(PacketHandler handler);
  // Ours: later phases swap the "unhandled" stubs for real handlers. False if no handler yet.
  bool replace_handler(PacketHandler handler);

  // Typed convenience: handler for message type T (T::kOpcode, T::kUpperName).
  template <class T>
  bool replace_handler(std::function<void(Connection&, T&)> fn) {
    return replace_handler(PacketHandler{T::kOpcode, std::string(T::kUpperName),
                                         [fn = std::move(fn)](Connection& c, Message& m) {
                                           fn(c, static_cast<T&>(m));
                                         }});
  }

  // a new instance from the registered prototype, or nullptr (logged).
  std::unique_ptr<Message> create_packet(std::uint16_t opcode) const;
  // runs the handler of msg's opcode (logs if none).
  void execute(Connection& conn, Message& msg) const;

  bool has_packet(std::uint16_t opcode) const { return opcode < kTableSize && packets_[opcode] != nullptr; }
  bool has_handler(std::uint16_t opcode) const { return opcode < kTableSize && handlers_[opcode] != nullptr; }
  const PacketHandler* handler(std::uint16_t opcode) const {
    return has_handler(opcode) ? handlers_[opcode].get() : nullptr;
  }
  std::size_t packet_count() const;
  std::size_t handler_count() const;

 private:
  std::array<std::unique_ptr<Message>, kTableSize> packets_{};
  std::array<std::unique_ptr<PacketHandler>, kTableSize> handlers_{};
};

}  // namespace fc::net
