// L2 quest rules, every status, against the real tables plus one synthetic quest that asks for
// everything QUESTDATA can ask (two fish requests with sizes, a fixed item and an "any item of a
// category" request) and gives every reward kind (ping, grade exp across a grade, two items).
//
//   world.quest_rules_parse        "quests" in data/world_rules.json and bad values
//   world.quest_log_persist        QuestLog <-> profile.json
//   world.quest_start_statuses     StartQuestReply 0 / 1 / 2 / 3 by the rules
//   world.quest_finish_statuses    FinishQuestReply 3 / 6 / 7 / 9 / 10 / 11 / 12 / 5 / 1
//   world.quest_item_rewards_flow  the hand-in and the reward items through the client handlers
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "fishing_test_support.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/item_handlers.h"
#include "fl_network/handlers/quest_handlers.h"
#include "fl_network/handlers/quest_table.h"
#include "headless_client.h"
#include "world/quests.h"
#include "world/rules.h"
#include "world/world_service.h"

namespace fs = std::filesystem;
namespace msg = fc::net::msg;
namespace fw = fc::world;
using fc::test::HeadlessClient;
using fw::WorldConfig;
using fw::WorldService;

namespace {

constexpr std::int32_t kQuest = 50;
constexpr std::uint32_t kMaggot = 0x0A0005;

// The real tables plus quest 50 and REWARDATA 50..53.
const fc::data::GameData& quest_data() {
  static const fc::data::GameData d = [] {
    fc::data::GameData x = fc::test::real_data();
    fc::data::QuestRow q;
    q.number = kQuest;
    q.name = "Synthetic";
    q.req_level = 1;
    q.req_grade = 1;
    q.map = 0;
    q.time_limit = 0;
    q.reward = {50, 51, 52, 53, 0};
    q.request_fish = {7, 8};       // two species
    q.request_size = {10, 0};      // fish 7 at least 10 cm
    q.quantity = {2, 1, 3, 1};     // 2 x fish 7, 1 x fish 8, 3 maggots, 1 cooking item
    q.request_item1 = {10, 0, 5};  // ITEM 0A0005 Maggot (exact key)
    q.request_item2 = {17, 0, 0};  // any category-17 item with key byte 1 = 0
    x.quests.quests.push_back(q);
    fc::data::QuestRow q2 = q;  // quest 51: one fish 7, a cooking item as the only reward
    q2.number = kQuest + 1;
    q2.name = "Synthetic 2";
    q2.reward = {53, 0, 0, 0, 0};
    q2.request_fish = {7, -1};
    q2.request_size = {0, 0};
    q2.quantity = {1, 0, 0, 0};
    q2.request_item1 = {0, 0, 0};
    q2.request_item2 = {0, 0, 0};
    x.quests.quests.push_back(q2);
    x.quests.rewards.push_back({50, "Quest Money.tga", "500 Ping\n"});
    x.quests.rewards.push_back({51, "GradeExp.tga", "150 exp\n"});
    x.quests.rewards.push_back({52, "Bait_030.tga", "Codonopsis\n"});
    x.quests.rewards.push_back({53, "Cook_002.tga", "Fish Soup L\n"});
    return x;
  }();
  return d;
}

fs::path temp_profile(const std::string& name) {
  const fs::path dir = fs::temp_directory_path() / "fc_world_tests" / name;
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  return dir;
}

WorldConfig config_for(const fs::path& dir, std::time_t* clock) {
  WorldConfig cfg;
  cfg.save_file = dir / "profile.json";
  cfg.now = [clock] { return *clock; };
  cfg.data = &quest_data();
  return cfg;
}

void enter_world(HeadlessClient& c, const std::string& name, int map = 0) {
  REQUIRE(c.connect_login());
  c.frame(3);
  REQUIRE(c.click_slot(map));
  c.frame(3);
  msg::CharCreateReq req;
  req.avatar_slot_1to4 = 1;
  req.name = name;
  REQUIRE(fc::net::send_char_create_req(c.net_, req) == fc::net::SendResult::kSent);
  c.frame(2);
  for (std::uint32_t i = 0; i < 4; ++i) {
    if (c.g_.chars[i].name == name) c.g_.selected_char = i;
  }
  msg::CharSelectReq sel;
  sel.name = name;
  REQUIRE(fc::net::send_char_select_req(c.net_, sel) == fc::net::SendResult::kSent);
  c.frame(4);
  REQUIRE(c.state_ == 7);
}

fw::CharacterRecord& selected(WorldService& w) {
  const int slot = w.state_json()["session"]["selected_slot"].get<int>();
  return const_cast<fw::CharacterRecord&>(*w.profile().chars[static_cast<std::size_t>(slot - 1)]);
}

int start(HeadlessClient& c, std::int32_t n) {
  REQUIRE(fc::net::send_start_quest(c.net_, n) == fc::net::SendResult::kSent);
  c.frame(1);
  return c.g_.quest.last_start_status;
}

int finish(HeadlessClient& c, std::int32_t n, std::vector<std::pair<int, int>> entries) {
  msg::FinishQuestReq m;
  m.quest_id = static_cast<std::uint32_t>(n);
  for (auto [cont, slot] : entries) {
    msg::FinishQuestReq::EntriesEntry e;
    e.f0 = static_cast<std::uint8_t>(cont);
    e.f1 = static_cast<std::uint8_t>(slot);
    m.entries.push_back(e);
  }
  REQUIRE(fc::net::send_finish_quest_req(c.net_, m) == fc::net::SendResult::kSent);
  c.frame(1);
  return c.g_.quest.last_finish_status;
}

// Puts a fish into the server keep-net and the client's copy (what FightingFinishReply does).
int put_fish(WorldService& w, HeadlessClient& c, std::uint32_t id, float len, std::uint32_t t) {
  const int slot = w.add_fish_to_keep_net(id, len, t, 10);
  REQUIRE(slot >= 0);
  fc::net::keep_net_set(c.g_, slot, "", 10, len, static_cast<std::int32_t>(id), t);
  return slot;
}

// Puts an item into a server bag and the client's copy.
void put_item(WorldService& w, HeadlessClient& c, int container, int slot, std::uint32_t key, int count) {
  const auto info = fw::item_info(quest_data().items.items, key);
  REQUIRE(info.has_value());
  fw::ItemInstance it = fw::make_item(*info, 9000u + static_cast<std::uint32_t>(container * 100 + slot), count);
  *selected(w).inventory.at(container, slot) = it;
  fc::net::ItemData d;
  d.item_key = static_cast<std::int32_t>(key);
  d.count = static_cast<std::uint8_t>(count);
  d.serial = static_cast<std::int32_t>(it.uid);
  c.g_.player.bags[static_cast<std::size_t>(container)][static_cast<std::size_t>(slot)] = d;
}

}  // namespace

TEST_CASE("world.quest_rules_parse", "[world]") {
  const fw::QuestRules& r = fw::default_rules().quests;
  CHECK(r.enabled);
  CHECK(r.check_map);
  CHECK(r.check_level);
  CHECK(r.max_active == 1);
  CHECK(r.item_count == 1);
  CHECK(r.item_count_by_category.at(10) == 20);
  CHECK(r.grade.max_level == 15);
  CHECK(fw::exp_to_next(r.grade, 1) == 100);
  CHECK(fw::exp_to_next(r.grade, 2) == 200);
  fw::QuestRules out;
  std::string err;
  CHECK_FALSE(fw::parse_quest_rules(nlohmann::json{{"max_active", 2}}, out, err));
  CHECK_FALSE(fw::parse_quest_rules(nlohmann::json{{"reward_item_count", {{"default", 0}}}}, out, err));
  CHECK(fw::parse_quest_rules(nlohmann::json{{"reward_item_count", {{"default", 2}, {"17", 3}}}}, out, err));
  CHECK(out.item_count == 2);
  CHECK(out.item_count_by_category.at(17) == 3);
  CHECK_FALSE(out.item_count_by_category.contains(10));
  CHECK(fw::quest_item_container(1) == 1);
  CHECK(fw::quest_item_container(7) == 1);
  CHECK(fw::quest_item_container(8) == 2);
  CHECK(fw::quest_item_container(13) == 2);
  CHECK(fw::quest_item_container(17) == 4);
  CHECK(fw::quest_item_container(14) == 0);
  CHECK(fc::net::quest_item_container(10) == 2);
  CHECK(fc::net::quest_item_container(17) == 4);
}

TEST_CASE("world.quest_log_persist", "[world]") {
  fw::CharacterRecord c;
  c.char_id = 3;
  c.slot = 2;
  c.name = "Log";
  c.quests.at(1) = fw::QuestRecord{fw::QuestState::kDone, 0, 1180699200u, 1, 0};
  c.quests.at(2) = fw::QuestRecord{fw::QuestState::kActive, 1180699300u, 0, 0, 2};
  const nlohmann::json j = c.to_json();
  CHECK(j["quests"].size() == 2);
  fw::CharacterRecord back;
  std::string err;
  REQUIRE(fw::CharacterRecord::from_json(j, back, err));
  CHECK(back.quests.state_of(1) == fw::QuestState::kDone);
  CHECK(back.quests.state_of(2) == fw::QuestState::kActive);
  CHECK(back.quests.state_of(3) == fw::QuestState::kAvailable);
  CHECK(back.quests.active() == 2);
  CHECK(back.quests.find(2)->start == 1180699300u);
  CHECK(back.quests.find(2)->abandoned == 2);
  CHECK(back.quests.find(1)->finished == 1180699200u);
  // A save without "quests" (W4 and older) loads with nothing started.
  nlohmann::json old = j;
  old.erase("quests");
  REQUIRE(fw::CharacterRecord::from_json(old, back, err));
  CHECK(back.quests.quests.empty());
  nlohmann::json bad = j;
  bad["quests"][0]["state"] = "weird";
  CHECK_FALSE(fw::CharacterRecord::from_json(bad, back, err));
}

TEST_CASE("world.quest_start_statuses", "[world][assets]") {
  const fs::path dir = temp_profile("quest_start");
  std::time_t clock = 1180699200;
  WorldService w(config_for(dir, &clock));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &quest_data());
  enter_world(c, "Starter", 1);  // Paradise Island (map 1)
  // The QuestList carries every QUESTDATA row, available.
  REQUIRE(c.g_.quest.quest_list_records == 14);
  CHECK(c.g_.quest.available_count == 0);  // map 1 quests need level 10+
  CHECK(start(c, 777) == fw::kStartInvalidQuest);    // not in QUESTDATA
  CHECK(start(c, 1) == fw::kStartFail);              // quest 1 is on map 0
  CHECK(start(c, 4) == fw::kStartFail);              // map 1 but level 10
  selected(w).level = 10;
  CHECK(start(c, 4) == fw::kStartOk);                // StartQuestReply without the panel: the
  CHECK(c.g_.quest.current_quest == 0);              //   client ignores it (fails)
  CHECK(w.state_json()["quests"]["active"] == 4);
  CHECK(start(c, 5) == fw::kStartInvalidAdd);        // one at a time
  CHECK(start(c, 4) == fw::kStartInvalidAdd);
  REQUIRE(fc::net::send_fail_quest(c.net_, 4) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(c.g_.quest.last_fail_status == fw::kFailOk);
  selected(w).quests.at(5).state = fw::QuestState::kDone;
  CHECK(start(c, 5) == fw::kStartFail);              // done quests are never offered again
  CHECK(w.state_json()["quests"]["active"] == 0);
}

TEST_CASE("world.quest_finish_statuses", "[world][assets]") {
  const fs::path dir = temp_profile("quest_finish");
  std::time_t clock = 1180699200;
  WorldService w(config_for(dir, &clock));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &quest_data());
  enter_world(c, "Finisher");
  CHECK(finish(c, kQuest, {}) == fw::kFinishInvalidQuest);  // not started
  // A fish 7 caught before the start never counts.
  const int early = put_fish(w, c, 7, 40.0f, static_cast<std::uint32_t>(clock - 5));
  REQUIRE(start(c, kQuest) == fw::kStartOk);
  const std::uint32_t t0 = static_cast<std::uint32_t>(clock);
  const int small7 = put_fish(w, c, 7, 9.5f, t0 + 10);  // below RequestSize 10
  const int a7 = put_fish(w, c, 7, 10.0f, t0 + 20);
  const int b7 = put_fish(w, c, 7, 55.5f, t0 + 30);
  const int f8 = put_fish(w, c, 8, 3.0f, t0 + 40);
  const int f3 = put_fish(w, c, 3, 30.0f, t0 + 50);
  put_item(w, c, 2, 5, kMaggot, 2);
  put_item(w, c, 2, 6, kMaggot, 1);
  put_item(w, c, 4, 3, 0x110003, 1);  // Sushi (category 17, key byte 1 = 0)
  put_item(w, c, 2, 7, 0x0A0004, 5);  // Leech: not asked for

  const auto prog = w.state_json()["quests"]["list"][12];
  CHECK(prog["quest"] == kQuest);
  CHECK(prog["have"] == nlohmann::json::array({2, 1, 3, 1}));
  CHECK(prog["need"] == nlohmann::json::array({2, 1, 3, 1}));
  CHECK(prog["complete"] == true);

  const std::vector<std::pair<int, int>> good = {{3, a7}, {3, b7}, {3, f8}, {2, 5}, {2, 6}, {4, 3}};
  CHECK(finish(c, kQuest, {{3, a7}, {3, a7}}) == fw::kFinishInvalidInvenSlot);  // twice
  CHECK(finish(c, kQuest, {{3, 30}}) == fw::kFinishInvalidInvenSlot);           // empty slot
  CHECK(finish(c, kQuest, {{3, early}}) == fw::kFinishInvalidFishId);           // before the start
  CHECK(finish(c, kQuest, {{3, small7}}) == fw::kFinishInvalidFishId);          // too small
  CHECK(finish(c, kQuest, {{3, f3}}) == fw::kFinishInvalidFishId);              // other species
  CHECK(finish(c, kQuest, {{2, 7}}) == fw::kFinishInvalidItemId);               // Leech
  CHECK(finish(c, kQuest, {{6, 0}}) == fw::kFinishInvalidInven);                // quick slots
  CHECK(finish(c, kQuest, {{3, a7}, {3, f8}, {2, 5}, {2, 6}, {4, 3}}) == fw::kFinishInvalidFishCount);
  CHECK(finish(c, kQuest, {{3, a7}, {3, b7}, {3, f8}, {2, 5}, {4, 3}}) == fw::kFinishInvalidItemCount);
  CHECK(w.state_json()["char"]["keepnet"]["count"] == 6);
  const std::int32_t gold0 = selected(w).gold;
  const std::size_t from = c.received_.size();
  CHECK(finish(c, kQuest, good) == fw::kFinishOk);
  CHECK(std::vector<std::string>(c.received_.begin() + static_cast<std::ptrdiff_t>(from), c.received_.end()) ==
        std::vector<std::string>{"FinishQuestReply", "UpdateGoldNotify", "UpdateExpNotify", "LevelUpNotify"});
  const fw::CharacterRecord& ch = selected(w);
  CHECK(ch.gold == gold0 + 500);
  CHECK(ch.grade_exp == 150);
  CHECK(ch.grade == 2);  // 100 grade exp per grade 1 -> 2 (A-L2-04)
  CHECK(c.g_.player.info.grade == 2);
  CHECK(c.g_.player.info.grade_exp == 150);
  CHECK(ch.inventory.keep_net_count() == 3);  // early, small7, f3 stay
  CHECK_FALSE(ch.inventory.at(2, 5)->has_value());
  CHECK_FALSE(ch.inventory.at(4, 3)->has_value());
  CHECK(ch.quests.state_of(kQuest) == fw::QuestState::kDone);
  CHECK(finish(c, kQuest, good) == fw::kFinishInvalidQuest);

  // Quest 51: bag 4 has no room for the cooking reward -> INVALID_UPDATE, nothing changes.
  REQUIRE(start(c, kQuest + 1) == fw::kStartOk);
  const int g7 = put_fish(w, c, 7, 20.0f, static_cast<std::uint32_t>(clock));
  const int cap = fw::container_capacity(w.rules(), 4);
  std::vector<int> filled;
  for (int s = 0; s < cap; ++s) {
    if (selected(w).inventory.at(4, s)->has_value()) continue;
    put_item(w, c, 4, s, 0x110003, 1);
    filled.push_back(s);
  }
  CHECK(finish(c, kQuest + 1, {{3, g7}}) == fw::kFinishInvalidUpdate);
  CHECK(selected(w).inventory.keep_net()[static_cast<std::size_t>(g7)].has_value());
  CHECK(selected(w).quests.state_of(kQuest + 1) == fw::QuestState::kActive);
  for (const int s : filled) {
    selected(w).inventory.at(4, s)->reset();
    c.g_.player.bags[4][static_cast<std::size_t>(s)] = fc::net::ItemData{};
  }
  CHECK(finish(c, kQuest + 1, {{3, g7}}) == fw::kFinishOk);
  // A timed quest handed in too late: QUEST_TIME_OUT (quest 2 has 1200 s; level 5 needed).
  selected(w).level = 5;
  REQUIRE(start(c, 2) == fw::kStartOk);
  clock += 1201;
  const int c5 = put_fish(w, c, 5, 20.0f, static_cast<std::uint32_t>(clock));
  const int d5 = put_fish(w, c, 5, 21.0f, static_cast<std::uint32_t>(clock));
  CHECK(finish(c, 2, {{3, c5}, {3, d5}}) == fw::kFinishTimeOut);
  clock -= 2;  // 1199 s after the start: in time
  CHECK(finish(c, 2, {{3, c5}, {3, d5}}) == fw::kFinishOk);
}

TEST_CASE("world.quest_item_rewards_flow", "[world][assets]") {
  // The whole client side: list, pick, accept, panel progress + selection
  // FinishQuestReq built, FinishQuestReply.
  const fs::path dir = temp_profile("quest_items");
  std::time_t clock = 1180699200;
  WorldService w(config_for(dir, &clock));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &quest_data());
  enter_world(c, "Rewarded");
  REQUIRE(c.g_.quest.available_count == 3);  // quests 1, 50 and 51
  REQUIRE(fc::net::quest_talk(c.g_, c) == 1);
  CHECK(c.g_.quest.list_shown == 1);
  REQUIRE(fc::net::quest_pick(c.g_, c, 1));
  CHECK(c.g_.quest.panel_quest == kQuest);
  REQUIRE(fc::net::quest_panel_button(c.net_, c.g_, c, 0x11) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(c.g_.quest.current_quest == kQuest);
  const std::uint32_t t0 = static_cast<std::uint32_t>(clock);
  put_fish(w, c, 3, 20.0f, t0);
  const int a7 = put_fish(w, c, 7, 12.0f, t0 + 1);
  const int f8 = put_fish(w, c, 8, 4.0f, t0 + 2);
  const int b7 = put_fish(w, c, 7, 33.0f, t0 + 3);
  put_item(w, c, 2, 3, kMaggot, 3);
  put_item(w, c, 4, 0, 0x110001, 1);  // Filet Burger (category 17)

  // Everything is there: the panel's progress check enables Complete (mode 3).
  REQUIRE(fc::net::quest_open_current(c.g_, c));
  CHECK(c.g_.quest.panel_mode == 3);
  CHECK(c.g_.quest.pending == std::array<int, 4>{0, 0, 0, 0});
  CHECK(c.g_.quest.fish_sel1[0] == a7);
  CHECK(c.g_.quest.fish_sel1[1] == b7);
  CHECK(c.g_.quest.fish_sel1[2] == -1);
  CHECK(c.g_.quest.fish_sel2[0] == f8);
  CHECK(c.g_.quest.item_container1 == 2);
  CHECK(c.g_.quest.item_sel1[0] == 0);  // RequestItem2 "any category 17" lands in item_sel1 (A-L2-08)
  CHECK(c.g_.quest.item_container2 == 4);
  // A-L2-08: the original's "any item" match of RequestItem2 overwrote item_sel1[0] (the Maggot
  // slot 3 of bag 2) with slot 0 of bag 4, so Complete sends {2, 0}: an empty slot, refused
  // with INVALID_INVEN_SLOT and nothing changes. (No shipped quest asks for items.)
  REQUIRE(fc::net::quest_panel_button(c.net_, c.g_, c, 0x14) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(c.g_.quest.last_finish_status == fw::kFinishInvalidInvenSlot);
  CHECK(c.g_.quest.current_quest == kQuest);
  // With the selection the panel would need (Maggots in item_sel1, the cook item in item_sel2):
  c.g_.quest.item_sel1.fill(-1);
  c.g_.quest.item_sel1[0] = 3;
  c.g_.quest.item_sel2[0] = 0;
  const std::size_t from = c.received_.size();
  REQUIRE(fc::net::quest_panel_button(c.net_, c.g_, c, 0x14) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(c.g_.quest.last_finish_status == 1);
  CHECK(c.received_[from] == "FinishQuestReply");
  // Hand-in cleared on the client, rewards in bag 2 (Codonopsis x20) and bag 4 (Cook_002 item).
  CHECK(c.g_.player.keep_net[static_cast<std::size_t>(a7)].fish_id == -1);
  CHECK(c.g_.player.keep_net[static_cast<std::size_t>(b7)].fish_id == -1);
  CHECK(c.g_.player.keep_net[static_cast<std::size_t>(f8)].fish_id == -1);
  CHECK(c.g_.player.keep_net[0].fish_id == 3);
  CHECK(c.g_.player.bags[2][3].item_key == 0);
  CHECK(c.g_.player.bags[4][0].item_key == 0x110002);  // the handed-in slot holds the reward now
  CHECK(c.g_.quest.rewards_received == 2);
  bool codonopsis = false, cook = false;
  for (const auto& it : c.g_.player.bags[2]) codonopsis |= it.item_key == 0x0A001C && it.count == 20;
  for (const auto& it : c.g_.player.bags[4]) cook |= it.item_key == 0x110002;
  CHECK(codonopsis);
  CHECK(cook);
  CHECK(std::count_if(c.chat_lines_.begin(), c.chat_lines_.end(),
                      [](const std::string& l) { return l.find(" has been acquired.") != std::string::npos; }) == 2);
  // The world agrees, item for item.
  const fw::CharacterRecord& ch = selected(w);
  int server_codonopsis = 0;
  for (const auto& [loc, it] : ch.inventory.all_items()) {
    if (it.key == 0x0A001C) {
      server_codonopsis += it.count;
      CHECK(c.g_.player.bags[2][static_cast<std::size_t>(loc.slot)].serial == static_cast<std::int32_t>(it.uid));
    }
  }
  CHECK(server_codonopsis == 20);
  CHECK(c.g_.quest.current_quest == 0);
  CHECK(c.g_.quest.available_count == 2);  // quests 1 and 51 still offered
}
