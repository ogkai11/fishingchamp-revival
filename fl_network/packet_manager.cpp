#include "fl_network/packet_manager.h"

#include "fl_network/net_log.h"

namespace fc::net {

// PacketManager::registerPacket
bool PacketManager::register_packet(std::unique_ptr<Message> prototype) {
  if (!prototype) {
    net_log(NetLogLevel::kError, "PacketManager::registerPacket - got NULL pPacket");
    return false;
  }
  const std::uint16_t op = prototype->get_opcode();
  if (op >= kTableSize) {  // ours: the original would write past its 1000-entry table
    net_logf(NetLogLevel::kError, "PacketManager::registerPacket - opcode {} outside the table", op);
    return false;
  }
  if (packets_[op]) {
    net_logf(NetLogLevel::kInfo, "PacketManager::registerPacket - already registered packet({})", op);
    return false;
  }
  packets_[op] = std::move(prototype);
  return true;
}

// PacketManager::registerHandler
bool PacketManager::register_handler(PacketHandler h) {
  if (!h.process) {
    net_log(NetLogLevel::kError, "PacketManager::registerHandler - got NULL pHandler");
    return false;
  }
  const std::uint16_t op = h.opcode;
  if (op >= kTableSize) {
    net_logf(NetLogLevel::kError, "PacketManager::registerHandler - opcode {} outside the table", op);
    return false;
  }
  if (handlers_[op]) {
    net_logf(NetLogLevel::kError, "PacketManager::registerHandler - already registered packet({})handler", op);
    return false;
  }
  net_logf(NetLogLevel::kDebug, "PacketManager - Registed Handler({}:{})", op, h.name);
  handlers_[op] = std::make_unique<PacketHandler>(std::move(h));
  return true;
}

bool PacketManager::replace_handler(PacketHandler h) {
  const std::uint16_t op = h.opcode;
  if (op >= kTableSize || !handlers_[op] || !h.process) {
    net_logf(NetLogLevel::kError, "PacketManager::replaceHandler - no handler registered for packet({})", op);
    return false;
  }
  handlers_[op] = std::make_unique<PacketHandler>(std::move(h));
  return true;
}

// PacketManager::createPacket: prototype->Create() (4).
std::unique_ptr<Message> PacketManager::create_packet(std::uint16_t opcode) const {
  if (opcode >= kTableSize || !packets_[opcode]) {
    net_logf(NetLogLevel::kError, "PacketManager::createPacket - PID({}) is not register", opcode);
    return nullptr;
  }
  return packets_[opcode]->create();
}

// PacketManager::execute. The original also prints the packet name to cout when
// a debug flag is set; that is our kDebug line.
void PacketManager::execute(Connection& conn, Message& msg) const {
  const std::uint16_t op = msg.get_opcode();
  if (op >= kTableSize || !handlers_[op]) {
    net_logf(NetLogLevel::kError, "PacketManager::execute - Packet({}) handler is not register!", op);
    return;
  }
  net_logf(NetLogLevel::kDebug, "{}", msg.get_name());
  handlers_[op]->process(conn, msg);
}

std::size_t PacketManager::packet_count() const {
  std::size_t n = 0;
  for (const auto& p : packets_) n += p ? 1 : 0;
  return n;
}

std::size_t PacketManager::handler_count() const {
  std::size_t n = 0;
  for (const auto& h : handlers_) n += h ? 1 : 0;
  return n;
}

}  // namespace fc::net
