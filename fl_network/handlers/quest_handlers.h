// The quest handlers of TCPacketHandlers.cpp and the FLQuestData / FLQuestPannel logic they call
// (phase L2). The Quest.mpd panel itself (drawing, speech pages, reward icons) is a UI phase; what
// is ported here is everything that decides state or builds a request, headless.
//
//   0x025C QuestListNotify {id, start, state} per quest, then
//   0x025E StartQuestReply {status, start}: 1 -> panel (quest in progress)
//   0x0260 FinishQuestReply {status, reward items}: 1 -> hand-in slots cleared,
//                                       (quest done), reward items into the bags
//   0x0262 FailQuestReply {status}: 1 -> (quest available again)
//
// Senders: StartQuestReq (limiter slot 4), FinishQuestReq (slot 5),
// FailQuestReq (slot 6). Status texts (log only in the original):
//   StartQuestReply  0 Fail, 2 INVALID_QUEST, 3 INVALID_ADD
//   FinishQuestReply 0 FAILED, 2 QUEST_TIME_OUT, 3 INVALID_QUEST, 4 INVALID_QUEST_ITEM,
//                    5 INVALID_UPDATE, 6 INVALID_INVEN, 7 INVALID_INVEN_SLOT,
//                    8 INVALID_QUEST_ITEM_DELETE, 9 INVALID_FISHID, 10 INVALID_ITEMID,
//                    11 INVALID_FISH_COUNT, 12 INVALID_ITEM_COUNT
//   FailQuestReply 0 FAILED, 2 INVALID_QUEST, 3 INVALID_DELETE
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/game_globals.h"
#include "fl_network/send_message.h"

namespace fc::net {

// Replaces the stubs of the four messages above.
void register_quest_handlers(NetClient& net, GameGlobals& g, ClientApp& app);

// ---- FLQuestData ----
// clears the current quest, flags, time limit and the four hand-in selections.
void quest_reset(QuestClient& q);
// rows offered here: map == the channel row's map index, state 1,
// ReqLevel <= level, ReqGrade <= grade. Returns the count.
int quest_build_available(GameGlobals& g);
// state 2 makes it the current quest and starts the
// time-limit window when the quest has one.
void quest_set_state(GameGlobals& g, ClientApp& app, std::int32_t number, std::int32_t state, std::uint32_t start);
// state 1, start 0, then (FailQuestReply 1).
void quest_mark_available(GameGlobals& g, std::int32_t number);
// state 0, start 0, then (FinishQuestReply 1).
void quest_mark_done(GameGlobals& g, std::int32_t number);
// from the current quest's quantities.
void quest_request_flags(QuestClient& q);
// talking to the quest NPC (N002_Quest). 2 = the current quest's panel opens,
// 1 = the quest list opens, 4 = nothing to offer (chat GAMEIN 0xDA), 0 = busy.
int quest_talk(GameGlobals& g, ClientApp& app);
// false while a timed quest's window shows no time left (Finish then says
// GAMEIN 0xDC "Time's up!").
bool quest_time_left(const QuestClient& q);
// The time-limit window's countdown (FLCQuestTime) [I: the decrement is UI code].
void quest_timer_tick(QuestClient& q, float dt);

// ---- FLQuestPannel ----
// the bag a RequestItem category is searched in: 1..7 -> 1, 8..13 -> 2, 17 -> 4,
// else 0 (logged as an error, line 0x43E).
int quest_item_container(int category);
// click on row `list_row` of the quest list: quest, panel index,
// (offer speech, mode 1), panel shown (0x2083501). False when the row is empty.
bool quest_pick(GameGlobals& g, ClientApp& app, int list_row);
// The HUD quest button: no current quest -> chat GAMEIN 0xDB;
// else the panel opens on the current quest (progress and selection).
bool quest_open_current(GameGlobals& g, ClientApp& app);
// the panel's progress check for the current quest: fills the hand-in
// selection (fish, items), the text and `pending`; mode 3 when all is there.
void quest_refresh_progress(GameGlobals& g, ClientApp& app);
// (the text they return; `pending` entries are cleared when satisfied).
std::string quest_select_fish(GameGlobals& g, ClientApp& app, std::array<int, 4>& pending);
std::string quest_select_items(GameGlobals& g, ClientApp& app, std::array<int, 4>& pending);
// panel buttons (event 0x10000): 0x10/0x12 close, 0x11 accept (StartQuestReq of
// the panel's quest), 0x13 give up (FailQuestReq), 0x14 finish (FinishQuestReq, or GAMEIN 0xDC
// when the time is up). Returns the send result of the request (kSent when none was needed).
SendResult quest_panel_button(NetClient& net, GameGlobals& g, ClientApp& app, int control_id);

// ---- senders ----
SendResult send_start_quest(NetClient& net, std::int32_t number);
SendResult send_finish_quest(NetClient& net, const GameGlobals& g, std::int32_t number);
SendResult send_fail_quest(NetClient& net, std::int32_t number);

}  // namespace fc::net
