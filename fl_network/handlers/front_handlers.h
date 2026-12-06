// Client handlers the front screens add (phase G2), next to the W2 session handlers.
//
//   0x0039 CharDeleteReply: status 1 -> box 9 "Character deleted.", the slot
//                            whose name matches (_stricmp) and its equipment are wiped, no
//                            character selected
#pragma once

#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/game_globals.h"
#include "fl_network/send_message.h"

namespace fc::net {

// Replaces the "unhandled" stubs with the ports above (after register_client_packets).
void register_front_handlers(NetClient& net, GameGlobals& g, ClientApp& app);

}  // namespace fc::net
