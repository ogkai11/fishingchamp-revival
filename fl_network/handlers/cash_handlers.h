// The cash-shop, item-use, lucky-box and rename handlers of TCPacketHandlers.cpp (phase L5),
// ports of the original Process functions:
//
//   0x013A ItemUseReply 0x0255 CashChargeInfoReply
//   0x013B ItemUseNotify 0x0257 CashRefreshGameClientReply
//   0x0143 ExpiredFunctionNotify 0x0259 CashItemBuyGameClientReply
//   0x0147 ExpiredItemNotify 0x026A CharNameCheckReply
//   0x0148 FunctionListNotify 0x026C CharChangeNameReply
//   0x0251 CashRefreshReply 0x0274 LuckyBoxUsedStartReply
//   0x0253 CashItemBuyReply 0x0275 LuckyBoxUsedStartNotify
//                                              0x0277 LuckyBoxUsedFinishReply
//                                              0x0278 LuckyBoxUsedFinishNotify
//
// UsedItemNotify (W4, fishing_handlers.cpp) clears the use locks these senders set.
// The senders below port the request side, including the client's own checks; the windows that
// call them (cash shop, bag-4 window, quick slots, lucky-box panel, rename window, the create
// screen's Kinyo frame) are UI phases (docs/cash_shop_rules.md §8).
#pragma once

#include <cstdint>
#include <string>

#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/game_globals.h"
#include "fl_network/send_message.h"

namespace fc::net {

void register_cash_handlers(NetClient& net, GameGlobals& g, ClientApp& app);

// The Kinyo unlock item and avatar the create screen's FlCCharKinyoFrame buys.
inline constexpr std::int32_t kKinyoItemKey = 0x140001;
inline constexpr int kKinyoAvatar = 3;

// CashRefreshReq, slot -1 - the in-game cash shop opens.
SendResult send_cash_refresh(NetClient& net, GameGlobals& g);
// CashItemBuyReq {key, column}, slot -1: the buy
// dialog's item and chosen column.
SendResult send_cash_item_buy(NetClient& net, GameGlobals& g, std::int32_t item_key, int column);
// CashChargeInfoReq, slot -1 (offline: a free top-up, docs/cash_shop_rules.md).
SendResult send_cash_charge_info(NetClient& net);
// CashRefreshGameClientReq (limiter slot 9; box 0xE3
// "Please wait." when dropped) and the create screen shows box 0xE3 itself.
SendResult send_cash_refresh_game_client(NetClient& net, GameGlobals& g, ClientApp& app);
// control 6: the typed name (1.. bytes; the word filter is A-G2-07) ->
// CashItemBuyGameClientReq {0x140001, avatar 3, name} (limiter slot 10);
// an empty or refused name -> box GAMEIN 6.
SendResult send_kinyo_buy(NetClient& net, GameGlobals& g, ClientApp& app, const std::string& name,
                          int avatar = kKinyoAvatar, std::int32_t item_key = kKinyoItemKey);

// the client's checks, then ItemUseReq, slot -1. Returns
// true when sent; refusals show their GAMEIN line (0xFA cooldown, 0xFC HP full, 0xFD already in
// use, 0xE2 only while fishing). Sets the use lock of the bag-4 window (container 4)
// or the quick slots (container 6) that UsedItemNotify clears.
bool send_item_use(NetClient& net, GameGlobals& g, ClientApp& app, std::int32_t item_key, int container, int slot);

// a lucky box (use kind 0x11/0x12) right-clicked in bag 4 at `slot`:
// refused while sitting (GAMEIN 0x42); else panel (the original's rand() % 10000),
// LuckyBoxUsedStartReq {token, key, 4, slot}, slot -1.
SendResult send_lucky_box_start(NetClient& net, GameGlobals& g, ClientApp& app, std::int32_t token,
                                std::int32_t item_key, int slot);
// when the panel's bar is full: UI 0x2082158 hidden
// LuckyBoxUsedFinishReq {^}, slot -1.
SendResult send_lucky_box_finish(NetClient& net, GameGlobals& g, ClientApp& app);

// a Renamer (use kind 8) right-clicked in bag 4: the rename window
// (UI 0x2083802 shown, 0x2082145 hidden, panel).
void open_rename_window(GameGlobals& g, ClientApp& app, int slot);
// the window's "check" button: 1..12 bytes (else the invalid mark) ->
// CharNameCheckReq {name}, limiter slot 7.
SendResult send_char_name_check(NetClient& net, const std::string& name);
// OK -> CharChangeNameReq {4, panel slot, name}, limiter slot 8.
SendResult send_char_change_name(NetClient& net, GameGlobals& g, const std::string& name);

// (per frame): the HP-item cooldown counts down to 0.
void tick_item_cooldown(GameGlobals& g, float dt);

}  // namespace fc::net
