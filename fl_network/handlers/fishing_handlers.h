// The fishing handlers of TCPacketHandlers.cpp (phase W4): seat, ready, cast, bite, strike,
// result, exp/level and the catalog. Each is a port of the original Process function named in
// its tag; they write GameGlobals (game_globals.h FishingClient, catalog, player info) and
// hand the avatar/UI side to ClientApp::fishing_event (G3/G4 implement it).
//
//   0x00CA TakeChairReply 0x00DA FightingFinishReply
//   0x00CD RiseChairNotify 0x0072 LevelUpNotify
//   0x00D0 FishingReadyNotify 0x0073 UpdateExpNotify
//   0x00D2 ThrowCorkReply 0x0075 UpdateBestfishNotify (no-op)
//   0x00D4 BiteFishNotify 0x024B CatalogListNotify
//   0x00D6 StrikeFishReply 0x024D CatalogUpdateReply
//   0x013C UsedItemNotify (bait count after a cast)
// (UpdateGoldNotify is ported in session_handlers.cpp.)
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/game_globals.h"
#include "fl_network/send_message.h"

namespace fc::net {

// Replaces the stubs of the messages above (register_client_packets must have run).
void register_fishing_handlers(NetClient& net, GameGlobals& g, ClientApp& app);

// the number the catch line prints: ftol(((len * 0.1f) * f5107) * f5105), plus
// ftol(n * 0.2f) while the exp-bonus flag is set (single-precision x87, as the
// original runs after CreateDevice without D3DCREATE_FPU_PRESERVE).
int catch_line_exp(float length_cm, float f5105, float f5107, bool exp_bonus);
// sprintf("%s %.2fcm%s You earned %d %s", name, len, STRINGDATA 0x3A, n, 0x3E).
std::string catch_line(const std::string& fish_name, float length_cm, const std::string& added_text, int exp,
                       const std::string& exp_text);

// keep-net entry `slot` (fish_id -1 clears it); forwards to W3's set_fish.
void keep_net_set(GameGlobals& g, int slot, const std::string& date, std::uint32_t value, float length_cm,
                  std::int32_t fish_id, std::uint32_t time);

// Senders of the fishing loop, filled from GameGlobals like the originals.
SendResult send_take_chair(NetClient& net, int seat);
SendResult send_rise_chair(NetClient& net);
SendResult send_fishing_ready(NetClient& net);
SendResult send_throw_cork(NetClient& net, float x, float z, float power);
// flag 1 = hook set (result 2), 0 = miss. (The
// original also shows tip for a miss at levels 11..20; that is G4a's UI.)
SendResult send_strike(NetClient& net, const GameGlobals& g, bool hooked);
// the 5 player stats and their xor from player info.
SendResult send_fighting_finish(NetClient& net, const GameGlobals& g, bool won, std::uint32_t fish_id, float score);
// register keep-net `slot` in the catalog (limiter slot 3).
SendResult send_catalog_update(NetClient& net, GameGlobals& g, int keep_net_slot);

}  // namespace fc::net
