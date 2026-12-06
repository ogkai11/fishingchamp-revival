#include "fl_data/game_data.h"

namespace fc::data {

bool load_game_data(const assets::Vfs& vfs, GameData& out, LoadLog& log) {
  bool ok = load_item_manager(vfs, out.items, log);
  for (int z = 0; z < 4; ++z) ok = load_cash_shop(vfs, z, out.cash_shops[z], log) && ok;
  ok = load_gamein_message(vfs, out.gamein, log) && ok;
  ok = load_guide_message(vfs, out.guide, log) && ok;
  ok = load_txt_data(vfs, out.txt, out.strings, log) && ok;
  ok = load_filtering_message(vfs, out.filtering, log) && ok;
  ok = load_fish_menu(vfs, out.fish_menu, log) && ok;
  ok = load_quest_data(vfs, out.quests, log) && ok;
  ok = load_fighting_data(vfs, out.fighting, log) && ok;
  ok = load_sound_log(vfs, out.sound_log, log) && ok;
  for (std::size_t i = 0; i < kShopZones.size(); ++i) {
    ShopLists lists;
    ok = load_shop(vfs, kShopZones[i], 0, out.shops[i], lists, log) && ok;
  }
  return ok;
}

}  // namespace fc::data
