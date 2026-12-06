// All FL_DATA tables in one place, loaded in the original startup order.
//
// Original order (Log.txt of the original client + R02 §2.1): FLItemManager
// (CHARACTER, ITEM, FISH, EFFECT, CORK, then the 4 cash shops), later GAMEINMESSAGE,
// GUIDEMESSAGE, TXTDATA + STRINGDATA. Quest data, FISHMENU, FIGHTINGDATA, SOUNDLOG and the shops
// are loaded on demand by their owners in the original; load_game_data loads them too so the
// world service and tools have everything (shops: map index 0 lists; rebuild per map with
// build_shop_lists).
#pragma once

#include <array>

#include "fl_data/cash_shop.h"
#include "fl_data/fighting_data.h"
#include "fl_data/item_manager.h"
#include "fl_data/load_log.h"
#include "fl_data/quest_data.h"
#include "fl_data/shop.h"
#include "fl_data/sound_log.h"
#include "fl_data/str_data.h"
#include "fl_data/txt_data.h"

namespace fc::data {

// Zones that have shop files, order.
inline constexpr std::array<int, 5> kShopZones = {0, 1, 2, 3, 7};

struct GameData {
  ItemManager items;
  std::array<CashShop, 4> cash_shops;        // zones 0..3
  std::array<ShopFile, 5> shops;             // kShopZones order
  MessageTable gamein;
  MessageTable guide;
  TxtData txt;
  StringData strings;
  FilteringMessage filtering;
  FishMenu fish_menu;
  QuestData quests;
  FightingData fighting;
  SoundLog sound_log;
};

// Loads everything; keeps going after a failure (like the original) and returns false if any
// table failed. `log.lines` holds the original Log.txt texts in order.
bool load_game_data(const assets::Vfs& vfs, GameData& out, LoadLog& log);

}  // namespace fc::data
