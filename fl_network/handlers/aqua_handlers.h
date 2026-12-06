// The aquarium handlers of TCPacketHandlers.cpp (phase L1a) and the Aqua*Req senders.
//
// Each handler is a port of the original Process function (handler +0) named in its
// tag. They write AquaGlobals (aqua_state.h), the aquarium-fish bag in GameGlobals and ask
// the UI for message boxes through ClientApp::ui_broadcast(0x2089000, 2, GAMEINMESSAGE id, 0).
//
//   0x0160 AquaListNotify 0x016D AquaReplaceWaterReply
//   0x0161 AquaAddNotify 0x016F AquaUpgradeReply
//   0x0163 AquaSelectReply 0x0171 AquaRankingListReply
//   0x0167 AquaStatusReply 0x0173 AquaViewReply
//   0x016B AquaFeedReply 0x0175 AquaRecommendReply
//   0x0178 FavoriteAquaListNotify 0x0177 AquaRegistFavoriteReply
#pragma once

#include <cstdint>
#include <string>

#include "fl_network/handlers/aqua_state.h"
#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/game_globals.h"
#include "fl_network/send_message.h"

namespace fc::net {

// Replaces the "unhandled" stubs (register_client_packets must have run) with the ports above.
// `net`, `g`, `aqua` and `app` must outlive the PacketManager's use of the handlers.
void register_aqua_handlers(NetClient& net, GameGlobals& g, AquaGlobals& aqua, ClientApp& app);

// ---- senders (built from the globals like the originals) ----
// AquaSelectReq for my_aquariums[index] unless the selected character already
// has that index (CharSlot::f60); stores the index. False when nothing was sent.
bool send_aqua_select(NetClient& net, GameGlobals& g, const AquaGlobals& aqua, int index);
// AquaUpgradeReq{key of my_aquariums[index]}.
SendResult send_aqua_upgrade(NetClient& net, const AquaGlobals& aqua, int index);
// AquaRankingListReq (no caller in the client: the rankings are never asked for).
SendResult send_aqua_ranking_list(NetClient& net);
// AquaViewReq{key, "", ""} (ranking / favourite list clicks).
SendResult send_aqua_view(NetClient& net, std::uint32_t key);
// AquaRecommendReq{key}.
SendResult send_aqua_recommend(NetClient& net, std::uint32_t key);
// AquaRegistFavoriteReq{f0 = add (1 add, 0 delete), f1 = key}.
SendResult send_aqua_regist_favorite(NetClient& net, std::uint32_t key, std::uint32_t add);
// AquaStatusReq{key}.
SendResult send_aqua_status(NetClient& net, std::uint32_t key);
// AquaFeedReq{0x100001, a, 0x100004, b, 0x100007, c, key}: three
// (feed item key, amount) pairs and the aquarium key.
SendResult send_aqua_feed(NetClient& net, std::uint32_t key, std::int32_t a, std::int32_t b, std::int32_t c);
// AquaReplaceWaterReq{key}.
SendResult send_aqua_replace_water(NetClient& net, std::uint32_t key);

// ---- the UI callbacks that send them (message-box OK handlers, FL_2DUI) ----
// (box 0x67 "1000 ping required to change aquarium water"): waiting, ReplaceWater.
SendResult aqua_confirm_replace_water(NetClient& net, AquaGlobals& aqua);
// waiting, AquaFeedReq with the three amounts.
SendResult aqua_confirm_feed(NetClient& net, AquaGlobals& aqua);
// (box 0x63 "Add aquarium to your favorites list?"): waiting, pending = 100,
// RegistFavorite(viewed key, 1).
SendResult aqua_confirm_add_favourite(NetClient& net, AquaGlobals& aqua);
// (box 0x65 "Recommend this aquarium?"): waiting, Recommend(viewed key).
SendResult aqua_confirm_recommend(NetClient& net, AquaGlobals& aqua);

// The date the bag shows for a catch time ("%4d/%02d/%02d", localtime).
std::string aqua_date_string(std::uint32_t caught_time);

}  // namespace fc::net
