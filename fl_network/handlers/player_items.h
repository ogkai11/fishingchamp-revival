// The player-info item setters the item handlers share (FLPlayerInfo).
//
// Moved out of session_handlers.cpp in W3 so the item handlers (item_handlers.cpp) use the same
// ports. Each function names the original it ports.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/game_globals.h"

namespace fc::net {

// The byte the original reads as "item category" from the key: byte 2 of the 32-bit key
// (param._2_1_), i.e. (key >> 16) & 0xFF = ITEM key[0] (ItemRecord::key_value()).
inline int item_key_category(std::int32_t key) { return (static_cast<std::uint32_t>(key) >> 16) & 0xFF; }

// Categories 1..6 keep the record's stats; the others take ITEM.FOB's.
inline bool category_uses_wire_stats(std::int32_t key) {
  const int c = item_key_category(key);
  return c != 0 && c < 7;
}

// The 30-dword item record the handlers build from a wire record
// [0] key, [1] count, [2] param_c, [3] serial, [4] 0, [5] durability, [6] 0,
// [7] u16 #0, [8] u16 #2, [9] u16 #1, [10] u16 #3 - the four wire u16 are stored at record
// read in the order (sign-extended).
ItemData item_from_wire(std::int32_t serial, std::int32_t key, std::uint8_t count, std::uint32_t param_c,
                        std::uint16_t w0, std::uint16_t w1, std::uint16_t w2, std::uint16_t w3,
                        std::uint32_t durability);

// bag item (containers 1, 2, 4; 0x78 bytes per item). Key 0 clears the entry.
void set_bag_item(GameGlobals& g, ClientApp& app, int container, int slot, const ItemData& in);

// equipment slot of the player info. `wear` != 0 (ItemMoveReply)
// also updates the avatar model through.
void set_equipment_item(GameGlobals& g, ClientApp& app, int slot, const ItemData& in, bool wear);

// quick slot (container 6). Key 0 clears it.
void set_quick_slot(GameGlobals& g, int slot, const ItemData& in);

// cash / event bag (container 7).
void set_cash_item(GameGlobals& g, int slot, const ItemData& in);

// keep-net / aquarium fish entry (fish_id -1 clears it).
void set_fish(std::array<FishEntry, PlayerInfo::kBagItems>& list, int slot, const std::string& date,
              std::uint32_t value, float length, std::int32_t fish_id, std::uint32_t time);

// bag capacity + the UI row-count broadcast.
void set_bag_capacity(GameGlobals& g, ClientApp& app, int container, std::uint8_t cap);

// durability of equipment slot `slot` (player info + slot * 0x78 + 0x14).
void set_equipment_durability(GameGlobals& g, int slot, std::int32_t durability);

}  // namespace fc::net
