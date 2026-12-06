// Phase L5: item use and timed effects on the server side, as pure functions over a character
// (the service glue is world/cash_service.*). docs/cash_shop_rules.md §4.
//
//   ItemUseReq {ITEM key, container, slot} (the bag-4 window sends
//   container 4, a quick slot sends 6. The first field is the ITEM KEY - the sender
//   looks it up with - not a uid.)
//   -> ItemUseReply {1, kind, value, value2} (any other status: nothing)
//   -> UsedItemNotify {status, container, slot, uid, key, count} (the new count;
//      it also clears the client's "use pending" flags of the bag-4 window
//      the quick slots, so EVERY ItemUseReq gets one, A-L5-03)
//
// Kinds (what the client does with value / value2, proven):
//   1..4 stat = value (absolute), bar of value2 seconds (100 steps of value2*0.01 s)
//   5/6/9 +20% exp / +20% fish price / shoestring flag; value = expiry time_t (the special-item
//         frame prints it with localtime)
//   7     HP: value = the amount (text 0xEC..0xF6 by amount; 10 s client cooldown)
//   8 fish scan panel (only while fishing: refuses with GAMEIN 0xE2)
// End of an effect: ExpiredFunctionNotify {kind, value} (kinds 1..4 set the stat
// to value, 5/6/9 clear the flag and the icon).
#pragma once

#include <cstdint>
#include <ctime>
#include <optional>
#include <string>
#include <vector>

#include "world/cash_rules.h"
#include "world/inventory.h"
#include "world/profile.h"
#include "world/rules.h"

namespace fc::data {
struct GameData;
}

namespace fc::world {

struct ItemUseContext {
  const data::GameData* data = nullptr;
  const WorldRules* rules = nullptr;
  std::time_t now = 0;
  bool fishing = false;   // the character sits on a fishing seat (the client's avatar)
};

struct ItemUseResult {
  int status = 0;                       // ItemUseReply status: 1 = used
  int kind = 0;                         // UseKind
  std::int32_t value = 0, value2 = 0;   // ItemUseReply value / value2
  ItemLocation where;
  bool item_found = false;              // a record was at (container, slot)
  std::optional<ItemInstance> after;    // the record after the use (nullopt = slot now empty)
  bool hp_changed = false;
  std::string reason;                   // why it was refused (log)
};

ItemUseResult use_item(CharacterRecord& c, const ItemUseContext& ctx, std::uint32_t key, int container, int slot);

// The character's stat of a stat kind (1..4).
int& stat_of(CharacterRecord& c, int kind);

// ExpiredFunctionNotify {kind, value} for every effect that ended at `now` (removed; a stat bonus
// is taken back and `value` is the stat after it; kinds 5/6/9 carry their expiry).
struct EndedEffect {
  int kind = 0;
  std::int32_t value = 0;
};
std::vector<EndedEffect> end_effects(CharacterRecord& c, std::time_t now);

// Rental items whose expiry (item [2], set by the cash shop) has passed: removed from the
// character and returned (A-L5-08).
struct ExpiredItem {
  ItemLocation where;
  ItemInstance item;
};
std::vector<ExpiredItem> expire_rentals(CharacterRecord& c, std::time_t now);

}  // namespace fc::world
