// How the bait collection and cooking services (phase L3) reach the rest of the world service,
// and the reward message both use.
//
// Rewards go to the client's TEMPORARY inventory: one pending record (FLItemManager-like object
// filled), container byte 8, shown by FLCTemporaryInven_Frame
// (UI 0x2082104). The client's "take" (command 2) moves it with
// ItemMoveReq(bag, free slot, 8, slot) into bag 1 (category < 8), 2 (< 0x0E) or 4 (0x11); while
// a record is pending (FLApp) the client refuses to start another collection or cooking
// (GAMEIN 0x1C "Item has not been processed.").
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "fl_network/generated/messages.h"
#include "world/inventory.h"
#include "world/profile.h"

namespace fc::world {

struct CookHost {
  std::function<CharacterRecord*()> character;          // the selected character (null = none)
  std::function<void(const net::Message&)> send;        // on the game connection
  std::function<void()> save;                           // profile.json
  std::function<std::array<float, 2>()> position;       // the player's last known (x, z)
  // Why the player cannot start now ("" = free): seated for fishing, the other activity running.
  std::function<std::string()> blocked;
  std::function<std::optional<ItemInfo>(std::uint32_t key)> item;  // ITEM.FOB view (nullopt = unknown)
  std::function<std::uint32_t()> next_uid;              // ProfileData::next_item_uid
};

// The reward record of CollectBaitFinishReply (handler; deser reads i32 +4,
// i32 +8, u8, u8, u8 and zeroes the stats): +4 serial, +8 ITEM key (0 = no
// reward), count, container (8), slot. The six-u64 tail is never sent (A-W1-05).
inline net::msg::CollectBaitFinishReply temp_reward_reply(const ItemInstance* it, int slot) {
  net::msg::CollectBaitFinishReply r;
  if (it != nullptr) {
    r.at_04 = static_cast<std::int32_t>(it->uid);
    r.at_08 = static_cast<std::int32_t>(it->key);
    r.at_0c = it->count;
  }
  r.at_20 = static_cast<std::uint8_t>(kTempInven);
  r.at_21 = static_cast<std::uint8_t>(slot);
  return r;
}

// Puts a reward into the character's temporary inventory and sends CollectBaitFinishReply.
// False (nothing changed) when the temporary record is still occupied or the item is unknown.
bool give_temp_reward(CharacterRecord& c, const CookHost& host, std::uint32_t key, int count, ItemInstance* given);

}  // namespace fc::world
