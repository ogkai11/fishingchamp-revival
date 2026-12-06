// FIX3: the session's catch list of FLItemManager (begin, end
// capacity; 8-byte entries {fish id, keep-net slot}). The Fish viewer (FlCRecentFishPannel
// 0x2082102, fl_2dui/panels/fish_viewer_panels.*) draws its newest three entries.
//
// Who changes it (every call site of the original, docs/fishing.md "FIX3"):
//   add FightingFinishReply status 1, a normal fish (FISH) that is not
//                the event fish 0x2B7
//   remove_slot after the keep-net slot is cleared
//                ItemSellReply (container 3), SellAllFishReply status 0 (slots
//                0..count-1), StartCookingReply, CatalogUpdateReply
//                FinishQuestReply (both fish selections)
//   clear SellAllFishReply status 1, ZoneExitReply (status 1, return
//                state 4/5), Map Select "Go"
// Moving a fish out of the keep-net any other way (ItemMoveReply, e.g. into the aquarium) leaves
// its entry; the viewer then draws the fish now in that keep-net slot (or nothing).
#pragma once

#include <cstdint>

#include "fl_network/handlers/game_globals.h"

namespace fc::net {

// push_back {fish_id, slot}.
inline void catch_list_add(GameGlobals& g, std::int32_t fish_id, std::int32_t slot) {
  g.catch_list.push_back(CatchEntry{fish_id, slot});
}

// (end - begin) >> 3.
inline int catch_list_count(const GameGlobals& g) { return static_cast<int>(g.catch_list.size()); }

// end = begin.
inline void catch_list_clear(GameGlobals& g) { g.catch_list.clear(); }

// the FIRST entry whose slot (+4) equals `slot` is erased (later entries move
// down); no match: nothing.
inline void catch_list_remove_slot(GameGlobals& g, std::int32_t slot) {
  for (auto it = g.catch_list.begin(); it != g.catch_list.end(); ++it) {
    if (it->slot == slot) {
      g.catch_list.erase(it);
      return;
    }
  }
}

// index -1 -> {0, 0}; else the entry. The original throws the CRT's
// "vector" out-of-range error for index >= count; the port returns {-1, 0} (the
// callers treat fish id -1 as "no fish", A-FIX3-02).
inline CatchEntry catch_list_at(const GameGlobals& g, int index) {
  if (index == -1) return CatchEntry{0, 0};
  if (index < 0 || index >= catch_list_count(g)) return CatchEntry{-1, 0};
  return g.catch_list[static_cast<std::size_t>(index)];
}

}  // namespace fc::net
