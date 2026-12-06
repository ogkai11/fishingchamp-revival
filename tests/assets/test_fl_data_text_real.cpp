// A2 acceptance on the REAL install, part 2: shops, cash shops, text tables, FIGHTINGDATA,
// SOUNDLOG and the all-tables loader (label "assets").
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <format>
#include <map>
#include <string>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "fl_data/cash_shop.h"
#include "fl_data/fighting_data.h"
#include "fl_data/game_data.h"
#include "fl_data/item_manager.h"
#include "fl_data/quest_data.h"
#include "fl_data/shop.h"
#include "fl_data/sound_log.h"
#include "fl_data/str_data.h"
#include "fl_data/txt_data.h"

using Catch::Approx;

namespace {

const fc::assets::Vfs& vfs() {
  static fc::assets::Vfs v;
  static bool mounted = false;
  if (!mounted) {
    std::string error;
    const auto dir = fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir()).path;
    mounted = v.mount(dir, error);
    INFO("mount " << fc::text::wide_to_utf8(dir.wstring()) << ": " << error);
    REQUIRE(mounted);
  }
  return v;
}

const fc::data::ItemManager& items() {
  static fc::data::ItemManager m;
  static bool loaded = false;
  if (!loaded) {
    fc::data::LoadLog log;
    REQUIRE(fc::data::load_item_manager(vfs(), m, log));
    loaded = true;
  }
  return m;
}

using Lines = std::vector<std::string>;

}  // namespace

TEST_CASE("assets.fob.shops", "[assets]") {
  const std::map<int, int> expected = {{0, 1551}, {1, 1551}, {2, 1546}, {3, 1546}, {7, 11}};
  const auto& item_t = items().items;
  for (const auto& [zone, count] : expected) {
    INFO("zone " << zone);
    fc::data::ShopFile file;
    fc::data::ShopLists lists;
    fc::data::LoadLog log;
    REQUIRE(fc::data::load_shop(vfs(), zone, 0, file, lists, log));
    REQUIRE(file.magic == fc::data::kShopMagic);
    REQUIRE(file.count == count);
    REQUIRE(file.records.size() == static_cast<std::size_t>(count));
    REQUIRE(log.lines == Lines{std::string(fc::data::shop_file_name(zone)) + " Load OK!."});
    // Every record's item key exists in ITEM.FOB, and the integer form agrees with the bytes.
    for (const auto& r : file.records) {
      INFO(std::format("key {:02x}{:02x}{:02x}", r.key[0], r.key[1], r.key[2]));
      const auto* it = item_t.find_by_key(r.key[0], r.key[1], r.key[2]);
      REQUIRE(it != nullptr);
      REQUIRE(it->key_value() == r.item_key);
    }
    // Built per map index, every record lands inside its list (sized by the counts table) and
    // each map's list sizes add up to exactly the records of that map. EORI/SOMI/KINYO/SENA also
    // hold 280 records with map index 20, which no channel (map 0..10) ever loads.
    int total = 0;
    const int maps = zone == 7 ? 1 : fc::data::kShopCategories;
    for (int map = 0; map < maps; ++map) {
      INFO("map " << map);
      const auto l = fc::data::build_shop_lists(file, map);
      REQUIRE(l.dropped == 0);
      std::uint32_t slots = 0;
      for (const auto& list : l.lists) slots += static_cast<std::uint32_t>(list.size());
      REQUIRE(slots == static_cast<std::uint32_t>(l.placed));
      total += l.placed;
    }
    int map20 = 0;
    for (const auto& r : file.records) map20 += (r.map_index == 20);
    REQUIRE(map20 == (zone == 7 ? 0 : 280));
    REQUIRE(total + map20 == count);
  }
}

TEST_CASE("assets.fob.cash_shops", "[assets]") {
  const std::array<int, 4> expected = {51, 51, 116, 116};
  fc::data::LoadLog log;
  for (int zone = 0; zone < 4; ++zone) {
    INFO("zone " << zone);
    fc::data::CashShop c;
    REQUIRE(fc::data::load_cash_shop(vfs(), zone, c, log));
    REQUIRE(c.count == expected[zone]);
    REQUIRE(c.records.size() == static_cast<std::size_t>(expected[zone]));
    REQUIRE(c.out_of_grid == 0);
    for (const auto& r : c.records) {
      REQUIRE(r.text25 == "\x14");  // what the original copies
      REQUIRE(!r.disk_name28.empty());
      REQUIRE(items().items.find_by_key(r.key[0], r.key[1], r.key[2]) != nullptr);
    }
  }
  REQUIRE(log.lines == Lines{"EORICASHSHOP.FOB Load OK!.", "SOMICASHSHOP.FOB Load OK!.",
                             "KINYOCASHSHOP.FOB Load OK!.", "SENACASHSHOP.FOB Load OK!."});
}

TEST_CASE("assets.txt.gamein_and_guide", "[assets]") {
  fc::data::LoadLog log;
  fc::data::MessageTable g;
  REQUIRE(fc::data::load_gamein_message(vfs(), g, log));
  REQUIRE(g.size() == 258);
  // As the original client shows it (RE\step4_fresh.png).
  REQUIRE(g.text(0x3A) == "You have been disconnected from the server.");
  REQUIRE(g.raw[0x3A].back() == '\r');  // kept in memory like the original
  for (std::size_t id : {0x14, 0x15, 0x16, 0x17, 0x18, 0xFB, 0x0A}) {
    INFO(std::format("id {:#x}", id));
    REQUIRE(!g.text(id).empty());
  }
  REQUIRE(g.text(0x0A) == "Insufficient ping.");
  REQUIRE(g.text(0x14) == "Need to equip a fishing rod before sitting.");
  REQUIRE(g.text(0xFB) == "You must repair your fishing pole!");
  REQUIRE(g.text(10000).empty());
  fc::data::MessageTable guide;
  REQUIRE(fc::data::load_guide_message(vfs(), guide, log));
  REQUIRE(guide.size() > 10);
  REQUIRE(guide.text(0) == "Oh no, you failed to hook the fish!");
  REQUIRE(log.lines == Lines{"GAMEINMESSAGE.TXT Load OK!.", "GUIDEMESSAGE.TXT Load OK!."});
}

TEST_CASE("assets.txt.txtdata_stringdata", "[assets]") {
  fc::data::LoadLog log;
  fc::data::TxtData t;
  fc::data::StringData s;
  REQUIRE(fc::data::load_txt_data(vfs(), t, s, log));
  REQUIRE(log.lines == Lines{"TXTDATA.TXT Load OK!.", "STRINGDATA.TXT Load OK!."});
  using L = fc::data::TxtList;
  REQUIRE(t.list(L::PlayClass).size() == 13);
  REQUIRE(t.list(L::PlayClass)[0] == "Larvae");
  REQUIRE(t.list(L::PlayClass)[12] == "All");
  REQUIRE(t.list(L::TournamentRule)[2] == "Total length of all fish");
  REQUIRE(t.list(L::TournamentMoneyRule).size() == 7);
  REQUIRE(t.list(L::Job).size() == 7);
  REQUIRE(t.list(L::MapName).size() == 11);
  REQUIRE(t.list(L::MapName)[0] == "The Sanctuary");
  REQUIRE(t.list(L::MapName)[10] == "TournamentMap");
  REQUIRE(s.entries.size() == 94);
  REQUIRE(s.get(0) == "Cory");
  REQUIRE(s.get(0x5D) == s.entries[93]);
  REQUIRE(s.get(0x5E).empty());
  fc::data::FilteringMessage f;
  REQUIRE(fc::data::load_filtering_message(vfs(), f, log));
  REQUIRE(f.entries.size() == 33);  // the array has room for exactly 33
}

TEST_CASE("assets.txt.fishmenu_and_quests", "[assets]") {
  fc::data::LoadLog log;
  fc::data::FishMenu m;
  REQUIRE(fc::data::load_fish_menu(vfs(), m, log));
  REQUIRE(m.rows.size() >= 94);
  REQUIRE(m.rows[0].fish_id == 0);
  REQUIRE(m.rows[0].name == "Snakehead");
  REQUIRE(m.rows[0].max_size == "102cm");
  REQUIRE(m.rows[0].prey == "Carnivore\n");
  // The original buffers are 0x20 (name) and 0x40 bytes: every shipped field fits.
  for (const auto& r : m.rows) {
    REQUIRE(r.name.size() < 0x20);
    for (const auto* f : {&r.classification, &r.max_size, &r.habitat, &r.prey}) {
      REQUIRE(f->size() < 0x40);
    }
  }
  fc::data::QuestData q;
  REQUIRE(fc::data::load_quest_data(vfs(), q, log));
  REQUIRE(q.quests.size() == 12);
  REQUIRE(q.rewards.size() == 17);
  REQUIRE(q.speech.size() > 100);
  const auto* q1 = q.find_quest(1);
  REQUIRE(q1 != nullptr);
  REQUIRE(q1->name == "Getting Started!");
  REQUIRE(q1->req_level == 1);
  REQUIRE(q1->reward == std::array<std::int32_t, 5>{1, 6, 0, 0, 0});
  REQUIRE(q1->request_fish == std::array<std::int32_t, 2>{36, -1});
  REQUIRE(q1->quantity == std::array<std::int32_t, 4>{3, 0, 0, 0});
  const auto* q12 = q.find_quest(12);
  REQUIRE(q12 != nullptr);
  REQUIRE(q12->reward == std::array<std::int32_t, 5>{5, 14, 15, 16, 17});
  REQUIRE(q12->request_size == std::array<std::int32_t, 2>{50, 0});
  REQUIRE(q.find_quest(2)->time_limit == 1200);
  REQUIRE(q.find_reward(1)->image == "Quest Money.tga");
  REQUIRE(q.find_reward(1)->text == "10000 Ping\n");
  for (const auto& row : q.quests) {
    for (int r : row.reward) REQUIRE((r == 0 || q.find_reward(r) != nullptr));
    REQUIRE(items().fish.find(static_cast<std::uint16_t>(row.request_fish[0])) != nullptr);
  }
  REQUIRE(q.speech[0].quest == 1);
  REQUIRE(q.speech[2].speech == "\n");  // the blank speech line "1<TAB>3<TAB>1<TAB>"
}

TEST_CASE("assets.txt.fightingdata", "[assets]") {
  fc::data::LoadLog log;
  fc::data::FightingData f;
  REQUIRE(fc::data::load_fighting_data(vfs(), f, log));
  REQUIRE(log.errors.empty());
  // R02 §5.5, all 17 values; columns 6..12 are stored x0.01.
  REQUIRE(f.reply_keyboard == 43.96f);
  REQUIRE(f.reply_mouse == 0.0004f);
  REQUIRE(f.opposition == 0.004f);
  REQUIRE(f.left == 1.9f);
  REQUIRE(f.right == 1.0f);
  REQUIRE(f.w_fish_speed == Approx(2.0f));
  REQUIRE(f.w_heal == Approx(0.5f));
  REQUIRE(f.heal1 == Approx(0.7f));
  REQUIRE(f.heal2 == Approx(0.9f));
  REQUIRE(f.heal3 == Approx(0.5f));
  REQUIRE(f.pp2 == Approx(0.3f));
  REQUIRE(f.pp3 == Approx(1.2f));
  REQUIRE(f.reply_speed2 == -1.0f);
  REQUIRE(f.reply_speed3 == -3.0f);
  REQUIRE(f.max_opposition == 0.04f);
  REQUIRE(f.min_opposition == 0.003f);
  REQUIRE(f.right_x == 1.0f);
  // The exact x87 result: one rounding of atof * (double)0.01f.
  REQUIRE(f.w_fish_speed == static_cast<float>(200.0 * static_cast<double>(0.01f)));
}

TEST_CASE("assets.txt.soundlog", "[assets]") {
  fc::data::LoadLog log;
  fc::data::SoundLog s;
  REQUIRE(fc::data::load_sound_log(vfs(), s, log));
  REQUIRE(s.declared_count == 15);
  REQUIRE(s.entries.size() == 15);
  const auto& e = s.entries[0];  // first data line: S07, values 7 7 11 100 0 0 1 1 0
  REQUIRE(e.label == "S07");
  REQUIRE(e.fields == 10);
  REQUIRE(e.id == 7);
  REQUIRE(e.w04 == 7);
  REQUIRE(e.w06 == 11);
  REQUIRE(e.w0a == 100);
  REQUIRE(e.w08 == 100);  // forced because
  REQUIRE(e.v2c == 1);
  REQUIRE(s.entries[1].w08 == 0);
  for (const auto& x : s.entries) {
    INFO(x.id);
    REQUIRE(vfs().exists_loose(fc::data::npc_effect_wav(x.id)));
  }
  for (int map = 0; map < 11; ++map) {
    fc::data::MapSoundList l;
    REQUIRE(fc::data::load_map_sound_list(vfs(), map, l, log));
    REQUIRE(l.ids.size() == 10);
    for (const auto& w : l.wav) REQUIRE(vfs().exists_loose(w));
  }
}

TEST_CASE("assets.fl_data.load_all", "[assets]") {
  fc::data::GameData g;
  fc::data::LoadLog log;
  const bool ok = fc::data::load_game_data(vfs(), g, log);
  for (const auto& e : log.errors) UNSCOPED_INFO(e);
  REQUIRE(ok);
  REQUIRE(log.lines.size() >= 8);
  // The first lines equal the original client's startup Log.txt.
  const Lines head(log.lines.begin(), log.lines.begin() + 8);
  REQUIRE(head == Lines{"CHARACTER DATA READ OK!!", "FISH DATA READ OK!!", "EFFECT DATA READ OK!!",
                        "CORK DATA READ OK!!", "EORICASHSHOP.FOB Load OK!.",
                        "SOMICASHSHOP.FOB Load OK!.", "KINYOCASHSHOP.FOB Load OK!.",
                        "SENACASHSHOP.FOB Load OK!."});
}
