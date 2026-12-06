// Registration of the client's packets and handlers (FL_NETWORK).
//
// registers 148 message prototypes and 148 handler objects in the PacketManager:
// every server-to-client message (and the 5 "both" messages) has exactly one handler
// (report 03 §1). The 77 client-to-server requests are not registered.
//
// W1 registers every one of them with a stub handler that logs "unhandled <NAME>". The phases
// that port the real handlers (W2+, G*) swap them in with PacketManager::replace_handler,
// one .cpp per original handler group under fl_network/handlers/.
#pragma once

#include <cstddef>

#include "fl_network/packet_manager.h"

namespace fc::net {

// Registers the 148 client prototypes and their stub handlers. Returns how many were registered.
std::size_t register_client_packets(PacketManager& packets);

// For the world service side (W2): registers a prototype for every message the client sends
// (77 client-to-server + 5 both), with stub handlers.
std::size_t register_server_packets(PacketManager& packets);

}  // namespace fc::net
