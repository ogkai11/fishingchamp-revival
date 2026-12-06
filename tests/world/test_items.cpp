// W3 acceptance (ctest -L world): inventory, equipment, shop, selling and durability between the
// real client handlers and the world service, on the REAL tables of the install (ITEM.FOB,
// FISH.FOB, the four avatar shop files). Each request goes through the bytes of the links.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "fl_data/game_data.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/item_handlers.h"
#include "fl_network/handlers/register.h"
#include "fl_network/packet_manager.h"
#include "fl_network/stream.h"
#include "headless_client.h"
#include "world/inventory.h"
#include "world/shop.h"
#include "world/world_service.h"
#include "world/catch_map.h"
#include "fl_network/handlers/fishing_handlers.h"
#include <nlohmann/json.hpp>
#include <fstream>

namespace fs = std::filesystem;
namespace msg = fc::net::msg;
namespace fw = fc::world;
using fc::test::HeadlessClient;
using fw::WorldConfig;
using fw::WorldService;

namespace {

const fc::data::GameData& game_data() {
  static fc::data::GameData g;
  static bool loaded = false;
  if (!loaded) {
    static fc::assets::Vfs vfs;
    std::string error;
    const auto dir = fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir()).path;
    REQUIRE(vfs.mount(dir, error));  // the install is required (fails, never skips)
    fc::data::LoadLog log;
    REQUIRE(fc::data::load_game_data(vfs, g, log));
    loaded = true;
  }
  return g;
}

fs::path temp_profile(const std::string& name) {
  const fs::path dir = fs::temp_directory_path() / "fc_world_tests" / ("w3_" + name);
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  return dir;
}

WorldConfig config_for(const fs::path& dir) {
  WorldConfig cfg;
  cfg.save_file = dir / "profile.json";
  cfg.now = [] { return static_cast<std::time_t>(1180699200); };
  cfg.data = &game_data();
  return cfg;
}

// Received message names since `from`.
std::vector<std::string> since(const std::vector<std::string>& v, std::size_t from) {
  return std::vector<std::string>(v.begin() + static_cast<std::ptrdiff_t>(std::min(from, v.size())), v.end());
}

bool has_box(const HeadlessClient& c, int text) {
  return std::any_of(c.ui_.begin(), c.ui_.end(), [&](const auto& u) { return u.msg == 0x2089000u && u.b == text; });
}

// Login, Map Select slot `map`, create (avatar, name), select, join: the client ends in state 7.
void enter_world(HeadlessClient& c, int avatar, const std::string& name, int map = 0, bool create = true) {
  REQUIRE(c.connect_login());
  c.frame(3);
  REQUIRE(c.click_slot(map));
  c.frame(3);
  if (create) {
    msg::CharCreateReq req;
    req.avatar_slot_1to4 = static_cast<std::uint8_t>(avatar);
    req.name = name;
    REQUIRE(fc::net::send_char_create_req(c.net_, req) == fc::net::SendResult::kSent);
    c.frame(2);
  }
  for (std::uint32_t i = 0; i < 4; ++i) {
    if (c.g_.chars[i].name == name) c.g_.selected_char = i;
  }
  msg::CharSelectReq sel;
  sel.name = name;
  REQUIRE(fc::net::send_char_select_req(c.net_, sel) == fc::net::SendResult::kSent);
  c.frame(4);
  REQUIRE(c.state_ == 7);
}

const fw::CharacterRecord& char_of(const WorldService& w, int slot) {
  const auto& c = w.profile().chars[static_cast<std::size_t>(slot - 1)];
  REQUIRE(c.has_value());
  return *c;
}

int buy(HeadlessClient& c, std::uint32_t key, int qty = 1) {
  const std::size_t mark = c.received_.size();
  REQUIRE(fc::net::send_item_buy(c.net_, static_cast<std::int32_t>(key), qty) == fc::net::SendResult::kSent);
  c.frame(1);
  const auto got = since(c.received_, mark);
  REQUIRE(!got.empty());
  REQUIRE(got[0] == "ItemBuyReply");
  return static_cast<int>(got.size());
}

fw::ItemInfo info(std::uint32_t key) {
  const auto i = fw::item_info(game_data().items.items, key);
  REQUIRE(i.has_value());
  return *i;
}

}  // namespace

TEST_CASE("world.items_rules_data", "[world]") {
  const auto& d = game_data();
  const auto& rules = fw::default_rules();
  // Starter kit: every item exists for every avatar, a level-1 character can wear it in its
  // slot, and the bait is sold in every avatar shop on map 0 (A-W3-01).
  REQUIRE(rules.starter_kit.size() == 4);
  for (int avatar = 1; avatar <= 4; ++avatar) {
    for (const auto& s : rules.starter_kit) {
      std::uint32_t key = s.key;
      if (s.avatar_byte) key = (key & 0xFF00FFu) | (static_cast<std::uint32_t>(avatar) << 8);
      INFO("avatar " << avatar << " key " << std::hex << key);
      const auto i = info(key);
      CHECK(i.level <= 1);
      CHECK(fw::equip_refusal(i, s.equip_slot, avatar, 1) == 0);
      CHECK_FALSE(i.is_cash);
    }
    CHECK(fw::find_shop_record(d, avatar, 0, 0x0A0003) != nullptr);  // Earthworm
  }
  // ITEM fields used by the rules (A2 offsets): Basic Rod 30/3 ping, level 1, durability 50;
  // Bamboo Rod level 5; Earthworm stack 100; Basic net 97000 ping.
  const auto rod = info(0x080101);
  CHECK(rod.buy == 30);
  CHECK(rod.sell == 3);
  CHECK(rod.level == 1);
  CHECK(rod.durability == 50);
  CHECK(rod.avatar == 1);
  CHECK(info(0x080102).level == 5);
  CHECK(info(0x0A0003).stack == 100);
  CHECK(info(0x090001).buy == 97000);
  // Equipment slot = category; level and avatar gates (texts).
  CHECK(fw::equip_refusal(rod, 8, 1, 1) == 0);
  CHECK(fw::equip_refusal(rod, 12, 1, 1) == 0xE0);
  CHECK(fw::equip_refusal(rod, 8, 2, 1) == 0x55);
  CHECK(fw::equip_refusal(info(0x080102), 8, 1, 4) == 0x20);
  // (catch EXP, also the default keep-net value): values computed by hand from
  // FISH.FOB rows (Snakehead f5105 1, f5107 4; Tench 3, 3) with 0.1f / 0.2f.
  const auto* snakehead = d.items.fish.find(0);
  const auto* tench = d.items.fish.find(1);
  REQUIRE(snakehead);
  REQUIRE(tench);
  CHECK(fw::fish_catch_exp(*snakehead, 105.0f, false) == 42);
  CHECK(fw::fish_catch_exp(*snakehead, 105.0f, true) == 50);  // 42 + ftol(8.4)
  CHECK(fw::fish_catch_exp(*tench, 45.5f, false) == 40);      // 40.95 -> 40
  CHECK(fw::fish_catch_exp(*tench, 0.0f, false) == 0);
  // (the shop's fish sell price): the four prices the ORIGINAL client showed in its
  // keep-net sell panel for the fish our world gave it (oracle 2026-11-15,
  // oracle_shop_sell_fish.png; lengths are the exact floats from FightingFinishReply).
  struct Shown {
    std::uint16_t id;
    std::uint32_t len_bits;
    std::uint32_t price;
  };
  for (const Shown& s : {Shown{4, 0x41E50A3Du, 1030},      // Perch 28.63 cm
                         Shown{89, 0x435D3D71u, 2654},     // Alligator Gar 221.24 cm
                         Shown{87, 0u, 735}}) {             // Axolotl 15.33 cm (len below)
    const auto* f = d.items.fish.find(s.id);
    REQUIRE(f);
    const float len = s.len_bits ? std::bit_cast<float>(s.len_bits) : 15.33f;
    INFO("fish " << s.id);
    CHECK(fw::fish_sell_price(f->fl5108(), f->fl5105(), len, false) == s.price);
  }
  const auto* gar = d.items.fish.find(89);
  REQUIRE(gar);
  CHECK(fw::fish_sell_price(gar->fl5108(), gar->fl5105(), 182.94f, false) == 2195);
  CHECK(fw::fish_sell_price(1.0f, 10.0f, 10.0f, true) == 24);  // 20 + ftol(4.0)
}

TEST_CASE("world.items_starter_kit", "[world]") {
  const fs::path dir = temp_profile("kit");
  WorldService w(config_for(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w);
  enter_world(c, 2, "Kitty");
  // The equipment came with the select screen's ItemListNotify (container 5) and was copied
  // into the player info by CharSelectReply.
  const auto& eq = c.g_.player.equipment;
  CHECK(eq[8].item_key == 0x080201);    // Basic Rod of avatar 2
  CHECK(eq[8].durability == 50);
  CHECK(eq[10].item_key == 0x0A0003);   // 20 Earthworms
  CHECK(eq[10].count == 20);
  CHECK(eq[11].item_key == 0x0B0001);
  CHECK(eq[12].item_key == 0x0C0001);
  CHECK(c.g_.player.info.gold == 1000);
  CHECK(w.check_cast() == 0);
  const auto st = w.state_json();
  CHECK(st.at("char").at("inventory").size() == 4);
  CHECK(st.at("char").at("keepnet").at("count").get<int>() == 0);
}

TEST_CASE("world.items_buy", "[world]") {
  const fs::path dir = temp_profile("buy");
  WorldConfig cfg = config_for(dir);
  cfg.rules.bag2 = 3;  // a small fishing-gear bag to reach "inventory full"
  WorldService w(std::move(cfg));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w);
  enter_world(c, 1, "Buyer");
  const int gold0 = c.g_.player.info.gold;
  REQUIRE(gold0 == 1000);

  // OK: 1 Earthworm (bait, stackable) -> ItemBuyReply 1 then UpdateGoldNotify, gold - 5.
  std::size_t mark = c.received_.size();
  buy(c, 0x0A0003, 1);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"ItemBuyReply", "UpdateGoldNotify"});
  CHECK(has_box(c, 0xDF));  // " purchased."
  CHECK(c.g_.player.info.gold == gold0 - static_cast<int>(info(0x0A0003).buy));
  CHECK(char_of(w, 1).gold == c.g_.player.info.gold);
  const auto& bag2 = c.g_.player.bags[2];
  CHECK(bag2[0].item_key == 0x0A0003);
  CHECK(bag2[0].count == 1);
  // A typed quantity stacks onto the same record (sends 1..250).
  buy(c, 0x0A0003, 9);
  CHECK(bag2[0].count == 10);
  CHECK(c.g_.player.info.gold == gold0 - 10 * 5);

  // Insufficient ping -> 3 (Basic net, level 1, 97000 ping), no gold message.
  mark = c.received_.size();
  buy(c, 0x090001);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"ItemBuyReply"});
  CHECK(has_box(c, 0x0A));
  CHECK(c.g_.player.info.gold == gold0 - 50);

  // Level too low -> 6 (Bamboo Rod, level 5).
  buy(c, 0x080102);
  CHECK(has_box(c, 0x44));

  // Not in this avatar's shop (avatar 2's rod) -> 2 BAD_ITEMID; qty 0 -> 0.
  buy(c, 0x080201);
  buy(c, 0x0B0001, 0);
  CHECK(c.g_.player.info.gold == gold0 - 50);

  // Full bag -> 5: two floats fill the 3-record bag (one record holds the baits).
  buy(c, 0x0B0001);
  buy(c, 0x0B0001);
  CHECK(bag2[1].item_key == 0x0B0001);
  CHECK(bag2[2].item_key == 0x0B0001);
  CHECK(bag2[1].serial != bag2[2].serial);
  const int gold_full = c.g_.player.info.gold;
  buy(c, 0x0B0001);
  CHECK(has_box(c, 0x0C));
  CHECK(c.g_.player.info.gold == gold_full);
  CHECK(char_of(w, 1).gold == gold_full);
  CHECK(c.net_.game().stats().frames_bad_body == 0);
}

TEST_CASE("world.items_sell", "[world]") {
  const fs::path dir = temp_profile("sell");
  WorldService w(config_for(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w);
  enter_world(c, 1, "Seller");
  buy(c, 0x0B0002);  // Butterfly float: 500 ping, sells for 150
  const int gold = c.g_.player.info.gold;
  REQUIRE(gold == 500);
  const auto& rec = c.g_.player.bags[2][0];
  REQUIRE(rec.item_key == 0x0B0002);

  // Wrong uid -> 0, nothing changes.
  std::size_t mark = c.received_.size();
  REQUIRE(fc::net::send_item_sell(c.net_, 2, 0, rec.serial + 1000, 1) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"ItemSellReply"});
  CHECK(c.g_.player.bags[2][0].item_key == 0x0B0002);
  CHECK(c.g_.player.info.gold == gold);

  // Sell -> status 1, gold + ITEM sell price, the slot is empty.
  REQUIRE(fc::net::send_item_sell(c.net_, 2, 0, rec.serial, 1) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(c.g_.player.info.gold == gold + static_cast<int>(info(0x0B0002).sell));
  CHECK(c.g_.player.bags[2][0].item_key == 0);
  CHECK(char_of(w, 1).gold == c.g_.player.info.gold);

  // A worn item cannot be sold -> 4 (GAMEIN 0x13).
  REQUIRE(fc::net::send_item_sell(c.net_, 5, 8, c.g_.player.equipment[8].serial, 1) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(has_box(c, 0x13));
  CHECK(c.g_.player.equipment[8].item_key == 0x080101);
}

TEST_CASE("world.items_equip", "[world]") {
  const fs::path dir = temp_profile("equip");
  WorldService w(config_for(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w);
  enter_world(c, 1, "Wearer");
  buy(c, 0x0B0004);  // Chick float (1000 ping) into bag 2 slot 0
  REQUIRE(c.g_.player.bags[2][0].item_key == 0x0B0004);

  // Into the hook slot (12): wrong slot type -> ItemMoveReply 0, nothing moves; the reply still
  // frees limiter slot 0.
  std::size_t mark = c.received_.size();
  REQUIRE(fc::net::send_item_move(c.net_, 5, 12, 2, 0) == fc::net::SendResult::kSent);
  CHECK(c.net_.limiter().pending(0));
  c.frame(1);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"ItemMoveReply"});
  CHECK_FALSE(c.net_.limiter().pending(0));
  CHECK(c.g_.player.equipment[12].item_key == 0x0C0001);
  CHECK(c.g_.player.bags[2][0].item_key == 0x0B0004);
  CHECK(char_of(w, 1).inventory.equipment(12)->key == 0x0C0001);
  // A float cannot go to the clothes bag either.
  REQUIRE(fc::net::send_item_move(c.net_, 2, 0, 1, 0) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(c.g_.player.bags[2][0].item_key == 0x0B0004);
  CHECK(c.g_.player.bags[1][0].item_key == 0);

  // Into the float slot (11): swap; the Honeybee float goes back to the bag, the avatar wears.
  REQUIRE(fc::net::send_item_move(c.net_, 5, 11, 2, 0) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(c.g_.player.equipment[11].item_key == 0x0B0004);
  CHECK(c.g_.player.bags[2][0].item_key == 0x0B0001);
  CHECK(std::find(c.worn_.begin(), c.worn_.end(), std::pair<std::int32_t, int>{0x0B0004, 11}) != c.worn_.end());
  CHECK(char_of(w, 1).inventory.equipment(11)->key == 0x0B0004);
  CHECK(w.check_cast() == 0);

  // Taking the float off (equipment -> empty bag slot) makes the cast check fail.
  REQUIRE(fc::net::send_item_move(c.net_, 5, 11, 2, 1) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(c.g_.player.equipment[11].item_key == 0);
  CHECK(c.g_.player.bags[2][1].item_key == 0x0B0004);
  CHECK(w.check_cast() == 0x17);
}

TEST_CASE("world.items_sell_all_fish", "[world]") {
  const fs::path dir = temp_profile("sellall");
  WorldService w(config_for(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w);
  enter_world(c, 1, "Fisher");
  // Four catches. L11 (A-L11-01): the record keeps the map of the catch; the sell price is the
  // shop's (A-O1-06) computed at sale time, whatever map the fish came from.
  const auto& fish = game_data().items.fish;
  struct Landed {
    std::uint32_t id;
    float len;
    std::int32_t map;
  };
  const Landed catches[] = {{0, 105.0f, 0}, {1, 45.5f, 3}, {2, 150.25f, 10}, {3, 50.0f, 5}};
  std::uint32_t sum = 0;
  for (const auto& k : catches) {
    const auto* f = fish.find(static_cast<std::uint16_t>(k.id));
    REQUIRE(w.add_fish_to_keep_net(k.id, k.len, 1180699200u, k.map) >= 0);
    sum += fw::fish_sell_price(f->fl5108(), f->fl5105(), k.len, false);
  }
  REQUIRE(sum > 0);
  CHECK(w.active_inventory()->keep_net()[1]->caught_map == 3);
  REQUIRE(w.active_inventory()->keep_net_count() == 4);
  // SellAllFishReply clears the client's keep-net up to its capacity.
  const int gold = c.g_.player.info.gold;
  std::size_t mark = c.received_.size();
  REQUIRE(fc::net::send_sell_all_fish(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"SellAllFishReply"});
  CHECK(c.g_.player.info.gold == gold + static_cast<int>(sum));
  CHECK(w.active_inventory()->keep_net_count() == 0);
  CHECK(w.state_json().at("char").at("keepnet").at("count").get<int>() == 0);
  for (const auto& e : c.g_.player.keep_net) CHECK(e.fish_id == -1);
  // Selling an empty keep-net pays nothing.
  REQUIRE(fc::net::send_sell_all_fish(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(c.g_.player.info.gold == gold + static_cast<int>(sum));
}

TEST_CASE("world.items_durability_and_cast", "[world]") {
  const fs::path dir = temp_profile("durability");
  WorldService w(config_for(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w);
  enter_world(c, 1, "Caster");
  auto cast = [&] {
    const std::size_t mark = c.received_.size();
    msg::ThrowCorkReq t;
    t.cast_x = 50.0f;
    t.cast_z = 80.0f;
    t.power = 1.0f;
    REQUIRE(fc::net::send_throw_cork_req(c.net_, t) == fc::net::SendResult::kSent);
    c.frame(1);
    const auto got = since(c.received_, mark);
    REQUIRE(got == std::vector<std::string>{"ThrowCorkReply"});
  };
  REQUIRE(w.wear_rod(49));  // 50 -> 1
  c.frame(1);
  CHECK(c.g_.player.equipment[8].durability == 1);
  CHECK_FALSE(has_box(c, 0xFB));
  CHECK(w.check_cast() == 0);
  cast();  // accepted (status 1)

  const std::size_t mark = c.received_.size();
  REQUIRE(w.wear_rod(w.rules().rod_wear_per_catch));  // 1 -> 0
  c.frame(1);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"ChangeDurabilityNotify"});
  CHECK(c.g_.player.equipment[8].durability == 0);
  CHECK(has_box(c, 0xFB));  // "You must repair your fishing pole!"
  CHECK(w.check_cast() == 0xFB);
  CHECK(char_of(w, 1).inventory.equipment(8)->durability == 0);
  cast();  // refused (status 0)
  REQUIRE(w.wear_rod(5));  // stays at 0
  CHECK(char_of(w, 1).inventory.equipment(8)->durability == 0);
}

TEST_CASE("world.items_persist", "[world]") {
  const fs::path dir = temp_profile("persist");
  std::uint32_t float_uid = 0;
  {
    WorldService w(config_for(dir));
    std::string err;
    REQUIRE(w.load(err));
    HeadlessClient c(w);
    enter_world(c, 1, "Keeper");
    buy(c, 0x0A0003, 5);
    buy(c, 0x0B0002);
    REQUIRE(fc::net::send_item_move(c.net_, 5, 11, 2, 1) == fc::net::SendResult::kSent);  // wear it
    c.frame(1);
    REQUIRE(c.g_.player.equipment[11].item_key == 0x0B0002);
    float_uid = static_cast<std::uint32_t>(c.g_.player.equipment[11].serial);
    REQUIRE(w.wear_rod(50));
    REQUIRE(w.add_fish_to_keep_net(0, 100.0f, 1180699200u, 4) == 0);  // L11: caught on map 4
  }
  // Restart on the same profile folder.
  WorldService w(config_for(dir));
  std::string err;
  REQUIRE(w.load(err));
  const auto& ch = char_of(w, 1);
  CHECK(ch.gold == 1000 - 25 - 500);
  CHECK(ch.inventory.equipment(11)->key == 0x0B0002);
  CHECK(ch.inventory.equipment(11)->uid == float_uid);
  CHECK(ch.inventory.equipment(8)->durability == 0);
  CHECK(ch.inventory.keep_net_count() == 1);
  CHECK(w.profile().next_item_uid > float_uid);
  HeadlessClient c(w);
  enter_world(c, 1, "Keeper", 0, /*create=*/false);
  CHECK(c.g_.player.info.gold == 1000 - 25 - 500);
  CHECK(c.g_.player.equipment[11].item_key == 0x0B0002);
  CHECK(c.g_.player.equipment[8].durability == 0);
  CHECK(c.g_.player.bags[2][0].item_key == 0x0A0003);
  CHECK(c.g_.player.bags[2][0].count == 5);
  CHECK(c.g_.player.bags[2][1].item_key == 0x0B0001);  // the swapped-out Honeybee float
  CHECK(c.g_.player.keep_net[0].fish_id == 0);
  CHECK(c.g_.player.keep_net[0].value == 4);  // FishListNotify: the catch map (A-L11-01)
  CHECK(w.check_cast() == 0xFB);
}

TEST_CASE("world.items_frames_decode_cleanly", "[world]") {
  const fs::path dir = temp_profile("frames");
  WorldConfig cfg = config_for(dir);
  cfg.rules.bag2 = 3;
  cfg.rules.cash.unlocks.clear();  // L5: avatar 3 without its cash unlock (A-L5-06)
  WorldService w(std::move(cfg));
  std::string err;
  REQUIRE(w.load(err));
  std::vector<std::vector<std::uint8_t>> frames;
  w.set_frame_tap([&](const std::string&, std::span<const std::uint8_t> f) {
    frames.emplace_back(f.begin(), f.end());
  });
  HeadlessClient c(w);
  enter_world(c, 3, "Bytes");
  buy(c, 0x0A0003, 3);
  buy(c, 0x090001);
  buy(c, 0x080302);
  buy(c, 0x0B0001);
  buy(c, 0x0B0001);
  buy(c, 0x0B0001);
  REQUIRE(fc::net::send_item_move(c.net_, 5, 11, 2, 1) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(fc::net::send_item_move(c.net_, 5, 12, 2, 1) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(fc::net::send_item_sell(c.net_, 2, 0, c.g_.player.bags[2][0].serial, 3) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(w.add_fish_to_keep_net(4, 60.0f, 1180699200u, 12) >= 0);
  REQUIRE(fc::net::send_sell_all_fish(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(w.wear_rod(100));
  msg::ThrowCorkReq t;
  REQUIRE(fc::net::send_throw_cork_req(c.net_, t) == fc::net::SendResult::kSent);
  c.frame(1);

  fc::net::PacketManager pm;
  fc::net::register_client_packets(pm);
  std::map<std::string, int> seen;
  for (const auto& f : frames) {
    REQUIRE(f.size() >= 4);
    const auto opcode = static_cast<std::uint16_t>(f[0] | (f[1] << 8));
    const auto body_len = static_cast<std::uint16_t>(f[2] | (f[3] << 8));
    INFO("opcode " << opcode);
    REQUIRE(f.size() == 4u + body_len);
    auto m = pm.create_packet(opcode);
    REQUIRE(m);
    fc::net::StreamReader r(std::span<const std::uint8_t>(f.data() + 4, body_len));
    REQUIRE(m->deserialize(r));
    REQUIRE(r.ok());
    CHECK(r.consumed() == body_len);
    std::vector<std::uint8_t> again;
    REQUIRE(fc::net::encode_frame(*m, again));
    CHECK(again == f);
    ++seen[std::string(m->get_name())];
  }
  CHECK(seen["ItemBuyReply"] == 6);
  CHECK(seen["ItemMoveReply"] == 2);
  CHECK(seen["ItemSellReply"] == 1);
  CHECK(seen["SellAllFishReply"] == 1);
  CHECK(seen["ChangeDurabilityNotify"] == 1);
  CHECK(seen["ThrowCorkReply"] == 1);
  CHECK(seen["ItemListNotify"] >= 2);
  CHECK(c.net_.game().stats().frames_skipped_unknown == 0);
  CHECK(c.net_.game().stats().frames_bad_body == 0);
}

// ---------------------------------------------------------------- L11: the catch map (A-L11-01)

// The keep-net / catalog record's field is the ;MapName index of the catch (album
// fish info, aquarium select): FishListNotify -> CatalogUpdateReq ->
// CatalogUpdateReply -> catalog, and CatalogListNotify on the next login.
TEST_CASE("world.l11_catch_map_catalog", "[world]") {
  const fs::path dir = temp_profile("l11_catalog");
  const std::uint32_t perch_id = 5;
  const auto* perch = game_data().items.fish.find(static_cast<std::uint16_t>(perch_id));
  REQUIRE(perch != nullptr);
  REQUIRE(perch->enabled != 0);  // in the catalog
  {
    WorldService w(config_for(dir));
    std::string err;
    REQUIRE(w.load(err));
    HeadlessClient c(w, &game_data());
    enter_world(c, 1, "Albumer", 3);
    const int slot = w.add_fish_to_keep_net(perch_id, 33.5f, 1180699200u, 3);
    REQUIRE(slot >= 0);
    // the client's keep-net as FishListNotify would fill it
    fc::net::FishEntry& e = c.g_.player.keep_net[static_cast<std::size_t>(slot)];
    e.fish_id = static_cast<std::int32_t>(perch_id);
    e.length_cm = 33.5f;
    e.value = 3;
    e.caught_time = 1180699200u;
    REQUIRE(fc::net::send_catalog_update(c.net_, c.g_, slot) == fc::net::SendResult::kSent);
    c.frame(1);
    const auto& cat = char_of(w, 1).fishing.catalog;
    REQUIRE(cat.count(perch_id) == 1);
    CHECK(cat.at(perch_id).caught_map == 3);
    const fc::net::CatalogSlot& s = c.g_.catalog[static_cast<std::size_t>(perch->enabled - 1)];
    CHECK(s.registered == 1);
    CHECK(s.caught_map == 3);
    CHECK(s.fish_id == static_cast<std::int32_t>(perch_id));
  }
  {  // the next login: CatalogListNotify map
    WorldService w(config_for(dir));
    std::string err;
    REQUIRE(w.load(err));
    HeadlessClient c(w, &game_data());
    enter_world(c, 1, "Albumer", 3, false);
    const fc::net::CatalogSlot& s = c.g_.catalog[static_cast<std::size_t>(perch->enabled - 1)];
    CHECK(s.registered == 1);
    CHECK(s.caught_map == 3);
    CHECK(s.length_cm == 33.5f);
  }
}

// The sale price no longer comes from the record: of FISH and the length, whatever map
// the fish was caught on.
TEST_CASE("world.l11_sale_price_at_sale_time", "[world]") {
  const auto& fish = game_data().items.fish;
  fw::WorldRules rules = fw::default_rules();
  fw::ShopContext ctx;
  ctx.data = &game_data();
  ctx.rules = &rules;
  fw::FishInstance a;
  a.fish_id = 89;
  a.length_cm = std::bit_cast<float>(0x435D3D71u);  // Alligator Gar 221.24 cm, oracle 2,654 (A-O1-06)
  const auto* gar = fish.find(89);
  REQUIRE(gar != nullptr);
  a.caught_map = 0;
  const std::uint32_t p0 = fw::keep_net_fish_price(ctx, a);
  a.caught_map = 9;
  CHECK(fw::keep_net_fish_price(ctx, a) == p0);
  CHECK(p0 == 2654);
  ctx.ping_bonus = true;  // L5 +20%
  CHECK(fw::keep_net_fish_price(ctx, a) == fw::fish_sell_price(gar->fl5108(), gar->fl5105(), a.length_cm, true));
}

// A pre-L11 save stored the price under "value": every such keep-net, catalog and aquarium record
// gets the species' first pool map on load, and the save is rewritten with "map".
TEST_CASE("world.l11_catch_map_migration", "[world]") {
  const fs::path dir = temp_profile("l11_migrate");
  {
    WorldService w(config_for(dir));
    std::string err;
    REQUIRE(w.load(err));
    HeadlessClient c(w, &game_data());
    enter_world(c, 1, "Oldsave", 0);
    REQUIRE(w.add_fish_to_keep_net(5, 30.0f, 1180699200u, 4) >= 0);
    REQUIRE(w.add_fish_to_keep_net(89, 200.0f, 1180699200u, 7) >= 0);
  }
  // Turn the save into a pre-L11 one: "map" -> "value" (a price), a catalog entry, an aquarium fish.
  nlohmann::json j;
  {
    std::ifstream in(dir / "profile.json");
    REQUIRE(in);
    in >> j;
  }
  auto& ch = j.at("characters").at(0);
  for (auto& f : ch.at("keepnet").at("fish")) {
    REQUIRE(f.contains("map"));
    f.erase("map");
    f["value"] = 1690;
  }
  ch["fishing"]["catalog"] = nlohmann::json::array({{{"fish_id", 32}, {"length_cm", 52.8}, {"time", 1180699200u}, {"value", 2}}});
  {
    std::ofstream out(dir / "profile.json");
    out << j.dump(1);
  }
  const fw::WorldRules& rules = fw::default_rules();
  {
    WorldService w(config_for(dir));
    std::string err;
    REQUIRE(w.load(err));
    const fw::CharacterRecord& c = char_of(w, 1);
    int n = 0;
    for (const auto& f : c.inventory.keep_net()) {
      if (!f) continue;
      ++n;
      CHECK(f->caught_map == fw::first_pool_map(rules.fishing, f->fish_id));
    }
    CHECK(n == 2);
    // a legacy value inside 0..10 is not trusted either: no "map" key = migrated
    REQUIRE(c.fishing.catalog.count(32) == 1);
    CHECK(c.fishing.catalog.at(32).caught_map == fw::first_pool_map(rules.fishing, 32));
  }
  {  // rewritten with "map"
    std::ifstream in(dir / "profile.json");
    nlohmann::json k;
    in >> k;
    for (const auto& f : k.at("characters").at(0).at("keepnet").at("fish")) CHECK(f.contains("map"));
    CHECK(k.at("characters").at(0).at("fishing").at("catalog").at(0).contains("map"));
  }
  // The aquarium and an unknown species: migrate_catch_maps on a record.
  fw::CharacterRecord rec;
  fw::Tank t;
  fw::AquaFish af;
  af.fish_id = 5;
  t.fish[0] = af;
  fw::AquaFish known;
  known.fish_id = 89;
  known.caught_map = 6;
  t.fish[1] = known;
  rec.aquarium.tanks.push_back(t);
  fw::CatalogEntry boss;
  boss.fish_id = 94;  // in no pool -> 0
  rec.fishing.catalog[94] = boss;
  CHECK(fw::migrate_catch_maps(rec, rules.fishing) == 2);
  CHECK(rec.aquarium.tanks[0].fish[0]->caught_map == fw::first_pool_map(rules.fishing, 5));
  CHECK(rec.aquarium.tanks[0].fish[1]->caught_map == 6);
  CHECK(rec.fishing.catalog.at(94).caught_map == 0);
  // "map" outside 0..10 is not a map either
  CHECK(fw::catch_map_from_json(nlohmann::json{{"map", 11}}) == fw::kCatchMapUnknown);
  CHECK(fw::catch_map_from_json(nlohmann::json{{"map", 10}}) == 10);
}
