// The tournament (TMT) handlers of TCPacketHandlers.cpp and the FLTournament data logic they
// call (phase L4), headless. The FlCTournament* panels (Tournament.mpd: room list, create, room,
// ranking, results) are the UI lane's; what is ported here decides state or builds a request.
//
//   0x00FC TMTCreateReply 1 -> room id, MainGame mode 1; 2 GAMEIN 0x2A, 3 0x22 + reset; 0 reset
//   0x00FD TMTCreateNotify room list add + "%s%s" owner + STRINGDATA 0x5C
//   0x00FE TMTDeleteNotify room list remove (+ the review when it was that room)
//   0x0100 TMTJoinReply 1 -> my room info, owner, UI, mode 1; 2/7 0x2A, 3 password box
//                                    0x2082411, 4 0x29, 5 0x22, 6 0x2A + row state 2, 8 0x45
//   0x0101 TMTJoinNotify "%s" + GAMEIN 0x24, user added
//   0x0102 TMTUsersNotify user list rebuilt
//   0x0104 TMTExitNotify (state 7) 0 left 0x25 / 1 kicked 0x2F / 2 no ping 0x30; user and rank removed
//   0x0105 TMTOwnerNotify "%s" + 0x28, owner, UI for me, user ready 2
//   0x0107 TMTListNotify room list rebuilt
//   0x0109 TMTReviewReply review info
//   0x010B TMTStartReply limiter slot 11 freed; 0 GAMEIN 0x36, 2 0x2A, 3 0x2D, 5 0x35
//   0x010C TMTStartNotify: ranks from the users, "started" 0x32, UI
//   0x010E TMTReadyNotify user ready byte
//   0x010F TMTRankNotify: rank row update, sort by the room's mode, effects
//   0x0110 TMTFinishNotify final ranks with prizes, results UI
//   0x0112 TMTInviteReply 4 -> GAMEIN 0x27
//   0x0113 TMTInviteNotify "%s" + 0x26, pending invite
//   0x0116 TMTModifyRelay: room settings changed (max users as an index)
//   0x0118 TMTPurgeReply 1 -> kick selection cleared; 4 -> box 0x31
#pragma once

#include <cstdint>
#include <string>

#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/game_globals.h"
#include "fl_network/handlers/presence_handlers.h"
#include "fl_network/send_message.h"

namespace fc::net {

// Replaces the stubs of the messages above. `others` (optional) gives the avatar object ids the
// ranking effects need (walks the avatar list by name).
void register_tmt_handlers(NetClient& net, GameGlobals& g, ClientApp& app, const OtherAvatars* others = nullptr);

// ---- FLTournament (data object) ----
void tmt_room_add(TmtClient& t, std::int32_t id, const std::string& name, std::uint8_t state);
void tmt_room_remove(TmtClient& t, std::int32_t id);
void tmt_room_set_state(TmtClient& t, std::int32_t id, std::uint8_t state);
void tmt_set_room(TmtClient& t, std::int32_t id, const std::string& name, std::uint8_t a54, std::uint8_t max_users,
                  std::uint16_t minutes, std::int32_t fee, std::uint8_t mode, std::uint8_t is_private, std::uint8_t level_index);
void tmt_room_reset(TmtClient& t);
void tmt_user_add(TmtClient& t, const std::string& name, std::uint8_t grade, std::uint8_t ready);
void tmt_user_remove(TmtClient& t, const std::string& name);
std::uint8_t tmt_user_grade(const TmtClient& t, const std::string& name);                         // (1 = none)
void tmt_users_reset_ready(TmtClient& t);
void tmt_user_set_ready(TmtClient& t, const std::string& name, std::uint8_t ready);
void tmt_rank_put(TmtClient& t, const TmtRank& r);
void tmt_rank_remove(TmtClient& t, const std::string& name);
int tmt_my_rank_index(const GameGlobals& g);                                                      // (-1 = none)
// the quarter of `rank` among `count` (the original divides as integers first).
int tmt_quartile(int rank, int count);
// 1 = the tournament starts (ranks built from the users), 0 = it ended.
void tmt_set_started(GameGlobals& g, ClientApp& app, int flag);
// TMTRankNotify's update of `name`, the sort by the room mode and the effects.
void tmt_rank_update(GameGlobals& g, ClientApp& app, const OtherAvatars* others, const std::string& name, float score,
                     std::int32_t count);
// MainGame (0 normal, 1 tournament) and the chat-tab UI messages.
void tmt_set_game_mode(GameGlobals& g, ClientApp& app, int mode);
// The tournament clock (start, per frame; display only, nothing is sent).
void tmt_clock_tick(TmtClient& t, float dt);

// ---- senders and the panel actions that call them ----
// case 8 (create panel OK) -> TMTCreateReq: the panel's checks (room
// name 0x2E, ping 0x30, level 0x3C), then the request and the local room (the creator is the
// room master). level_index 0..9 (9 = no limit), max_users 2..20, minutes 5..30, mode 1..3.
SendResult tmt_create_room(NetClient& net, GameGlobals& g, ClientApp& app, const std::string& name,
                           const std::string& password, int level_index, int max_users, int minutes, std::int32_t fee,
                           int mode);
// TMTJoinReq {room id, password}; `row` is the room list row.
SendResult tmt_join_room(NetClient& net, GameGlobals& g, int row, const std::string& password);
SendResult tmt_list(NetClient& net);
SendResult tmt_review(NetClient& net, GameGlobals& g, std::int32_t room_id);
SendResult tmt_ready(NetClient& net, std::uint8_t ready);
// only the room master; fewer than 2 users (users, or ranks once started) ->
// GAMEIN 0x2D and nothing is sent. Limiter slot 11.
SendResult tmt_start(NetClient& net, GameGlobals& g, ClientApp& app, bool started_list = false);
// TMTExitReq, then the room, users and ranks are cleared and the mode is 0.
SendResult tmt_exit(NetClient& net, GameGlobals& g, ClientApp& app);
SendResult tmt_purge(NetClient& net, const std::string& name);

}  // namespace fc::net
