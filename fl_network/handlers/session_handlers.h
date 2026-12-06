// The session-flow handlers of TCPacketHandlers.cpp (phase W2): login, Map Select, game
// login, character list/create/select, zone join and the world-entry pushes.
//
// Each handler is a port of the original Process function (handler +0) named in its
// tag. They write GameGlobals and ask the app for state changes through ClientApp.
//
//   0x0003 LoginConnectedNotify 0x003B CharSelectReply
//   0x0005 LoginReply 0x003D ChannelListReply
//   0x0007 CheckInReply 0x003F ZoneListReply
//   0x0008 ServerListNotify 0x0041 ZoneJoinReply
//   0x0009 GameConnectedNotify 0x0065 GameTimeNotify
//   0x000B GSLoginReply 0x0078 UpdateAbilityNotify
//   0x0033 MyCharListNotify 0x012D ItemListNotify
//   0x0036 CharCreateReply 0x012E FishListNotify
//   0x0037 CharCreateNotify 0x0132 InvenSizeNotify
//   also UpdateGoldNotify (gold of the selected character) and WeatherNotify.
#pragma once

#include <string>

#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/game_globals.h"
#include "fl_network/send_message.h"

namespace fc::net {

// Replaces the "unhandled" stubs (register_client_packets must have run) with the ports
// above. `net`, `g` and `app` must outlive the PacketManager's use of the handlers.
void register_session_handlers(NetClient& net, GameGlobals& g, ClientApp& app);

// Senders the handlers (and the front-end) use, built from GameGlobals like the originals.
// LoginReq from the login globals on the login connection.
SendResult send_login_req_from_globals(NetClient& net, const GameGlobals& g);
// CheckInReq (its u32 is never written in the original; we send 0).
SendResult send_check_in(NetClient& net);
// GSLoginReq on the game connection, slot -1.
SendResult send_gs_login(NetClient& net, const std::string& name, std::uint32_t gs_key);
// ZoneJoinReq, slot -1.
SendResult send_zone_join(NetClient& net, int channel_id, int zone_id);

// The body status 1 that rebuilds the player-info object from the selected
// character slot (exposed for tests).
void rebuild_player_info(GameGlobals& g, ClientApp& app);

}  // namespace fc::net
