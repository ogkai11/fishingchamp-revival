// The item handlers of TCPacketHandlers.cpp (phase W3): moves, shop buy/sell, sell-all-fish,
// durability, added/removed item lists. Ports of the original Process functions:
//
//   0x0130 ItemMoveReply 0x013F SellAllFishReply
//   0x0134 ItemBuyReply 0x0140 AddItemListNotify
//   0x0136 ItemSellReply 0x0141 RemoveItemListNotify
//   0x0146 ChangeDurabilityNotify
//
// ItemListNotify and InvenSizeNotify are in session_handlers.cpp (W2); all
// of them share the player-info setters of player_items.h. Senders for the item requests
// (ItemMoveReq, ItemBuyReq, ItemSellReq, SellAllFishReq)
// are below.
#pragma once

#include <cstdint>

#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/game_globals.h"
#include "fl_network/send_message.h"

namespace fc::net {

// Replaces the "unhandled" stubs of the messages above. `net`, `g` and `app` must outlive the
// PacketManager's use of the handlers.
void register_item_handlers(NetClient& net, GameGlobals& g, ClientApp& app);

// limiter slot 0 unless `no_limit` (then -1); the
// reply frees slot 0.
SendResult send_item_move(NetClient& net, int c1, int s1, int c2, int s2, bool no_limit = false);
// logs "ItemID : %d ItemCnt : %d", slot -1.
SendResult send_item_buy(NetClient& net, std::int32_t item_key, int qty);
SendResult send_item_sell(NetClient& net, int container, int slot, std::int32_t uid, int qty);
// slot -1.
SendResult send_sell_all_fish(NetClient& net);

}  // namespace fc::net
