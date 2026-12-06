#include "fl_network/handlers/register.h"

#include <format>
#include <string>

#include "fl_network/generated/messages.h"
#include "fl_network/net_log.h"

namespace fc::net {
namespace {

// Stub for an original handler that is not ported yet. Logs once per message, with the
// original handler address so the port can start from it.
PacketHandler stub_handler(const MessageInfo& info, std::string side) {
  std::string name(info.upper_name.empty() ? info.name : info.upper_name);
  std::string line = info.orig_handler
                         ? std::format("unhandled {} (0x{:04X} {}, ORIG handler 0x{:X})", name, info.opcode,
                                       info.name, info.orig_handler)
                         : std::format("unhandled {} (0x{:04X} {}, {} side)", name, info.opcode, info.name, side);
  return PacketHandler{info.opcode, name, [line](Connection&, Message&) { net_log(NetLogLevel::kInfo, line); }};
}

}  // namespace

std::size_t register_client_packets(PacketManager& packets) {
  std::size_t n = 0;
  for (const MessageInfo& info : msg::all_message_infos()) {
    if (!info.registered()) continue;
    if (packets.register_packet(info.create()) && packets.register_handler(stub_handler(info, "client"))) ++n;
  }
  return n;
}

std::size_t register_server_packets(PacketManager& packets) {
  std::size_t n = 0;
  for (const MessageInfo& info : msg::all_message_infos()) {
    if (info.direction == Direction::kServerToClient) continue;
    if (packets.register_packet(info.create()) && packets.register_handler(stub_handler(info, "server"))) ++n;
  }
  return n;
}

}  // namespace fc::net
