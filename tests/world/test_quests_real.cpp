// L2 acceptance (ctest -L world; also labelled assets: the REAL QUESTDATA / REWARDATA / SPEECHDATA,
// ITEM.FOB, FISH.FOB and the Sanctuary chairs from the install).
//
//   world.quest_tables_real       every QUESTDATA reward resolves (REWARDATA -> ping / grade exp /
//                                 ITEM.FOB item); quest 1 is the Sanctuary starter quest
//   world.quest_playthrough_real  quest 1 "Getting Started!" (3 Pale Chubs, fish 36) accepted
//                                 through the ported client logic, satisfied by W4 fishing in a
//                                 headless session, handed in, rewarded (10000 ping, 20 grade exp),
//                                 then the world restarts from profile.json and the client sees it
//                                 done; every frame of both runs decodes cleanly
//   world.quest_timeout_real      quest 2 (time limit 1200 s): a late hand-in -> QUEST_TIME_OUT,
//                                 then give up -> available again
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "fishing_test_support.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/fishing_handlers.h"
#include "fl_network/handlers/item_handlers.h"
#include "fl_network/handlers/quest_handlers.h"
#include "fl_network/packet_manager.h"
#include "fl_network/stream.h"
#include "headless_client.h"
#include "world/quests.h"
#include "world/world_service.h"

namespace fs = std::filesystem;
namespace msg = fc::net::msg;
using fc::test::HeadlessClient;
using fc::test::real_data;
using fc::test::real_vfs;
using fc::world::WorldConfig;
using fc::world::WorldService;

namespace {

constexpr std::int32_t kPaleChub = 36;  // QUESTDATA quest 1 RequestFishID

fs::path temp_profile(const std::string& name) {
  const fs::path dir = fs::temp_directory_path() / "fc_world_tests" / name;
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  return dir;
}

WorldConfig real_config(const fs::path& dir, std::time_t* clock) {
  WorldConfig cfg;
  cfg.save_file = dir / "profile.json";
  cfg.now = [clock] { return *clock; };
  cfg.data = &real_data();
  cfg.seats = fc::world::flm_seat_source(real_vfs());
  cfg.seed = 11;
  // The playthrough releases dozens of fish (lost fights) with one 50-durability rod; G4b's
  // lost-fight wear (A-G4B-01) would break it, so it is off here.
  cfg.rules.rod_wear_per_lost_fight = 0;
  return cfg;
}

void enter_world(HeadlessClient& c, const std::string& name, bool create) {
  REQUIRE(c.connect_login());
  c.frame(3);
  REQUIRE(c.click_slot(0));  // The Sanctuary (map 0)
  c.frame(3);
  if (create) {
    msg::CharCreateReq req;
    req.avatar_slot_1to4 = 1;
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

std::vector<std::string> since(const std::vector<std::string>& v, std::size_t from) {
  return std::vector<std::string>(v.begin() + static_cast<std::ptrdiff_t>(std::min(from, v.size())), v.end());
}

// Every frame the world sent decodes with the client codec and re-encodes to the same bytes.
std::map<std::string, int> decode_all(const std::vector<std::vector<std::uint8_t>>& frames) {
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
  return seen;
}

// The quest NPC, the list row of `number`, Accept (0x11).
void accept(HeadlessClient& c, std::int32_t number) {
  REQUIRE(fc::net::quest_talk(c.g_, c) == 1);  // the list opens
  int row = -1;
  for (int i = 0; i < c.g_.quest.available_count; ++i) {
    if (c.g_.quest.row(c.g_.quest.available[static_cast<std::size_t>(i)])->number == number) row = i;
  }
  REQUIRE(row >= 0);
  REQUIRE(fc::net::quest_pick(c.g_, c, row));
  CHECK(c.g_.quest.panel_mode == 1);
  REQUIRE(fc::net::quest_panel_button(c.net_, c.g_, c, 0x11) == fc::net::SendResult::kSent);
  c.frame(1);
}

}  // namespace

TEST_CASE("world.quest_tables_real", "[world][assets]") {
  const auto& d = real_data();
  REQUIRE(d.quests.quests.size() == 12);
  REQUIRE(d.quests.rewards.size() == 17);
  const fc::world::QuestRules rules = fc::world::default_rules().quests;
  int items = 0;
  for (const auto& q : d.quests.quests) {
    INFO("quest " << q.number);
    const auto rw = fc::world::resolve_rewards(d, rules, q);
    CHECK_FALSE(rw.empty());
    for (const auto& r : rw) {
      INFO("reward " << r.number << " '" << r.text << "'");
      CHECK(r.kind != fc::world::QuestReward::Kind::kUnknown);
      CHECK(r.amount > 0);
      if (r.kind == fc::world::QuestReward::Kind::kItem) {
        ++items;
        CHECK(fc::world::quest_item_container(fc::world::key_category(r.item_key)) != 0);
      }
    }
  }
  CHECK(items > 0);
  const auto* q1 = d.quests.find_quest(1);
  REQUIRE(q1 != nullptr);
  CHECK(q1->map == 0);
  CHECK(q1->req_level == 1);
  CHECK(q1->request_fish[0] == kPaleChub);
  CHECK(q1->quantity[0] == 3);
  const auto rw1 = fc::world::resolve_rewards(d, rules, *q1);
  REQUIRE(rw1.size() == 2);
  CHECK(rw1[0].kind == fc::world::QuestReward::Kind::kPing);
  CHECK(rw1[0].amount == 10000);
  CHECK(rw1[1].kind == fc::world::QuestReward::Kind::kGradeExp);
  CHECK(rw1[1].amount == 20);
  // REWARDATA 11 "Platycodon" = ITEM 0A001B (bait, 20 units into bag 2).
  const auto rw4 = fc::world::resolve_rewards(d, rules, *d.quests.find_quest(6));
  bool platycodon = false;
  for (const auto& r : rw4) platycodon |= r.kind == fc::world::QuestReward::Kind::kItem && r.item_key == 0x0A001B && r.amount == 20;
  CHECK(platycodon);
}

TEST_CASE("world.quest_playthrough_real", "[world][assets]") {
  const fs::path dir = temp_profile("quest_playthrough");
  std::time_t clock = 1180699200;  // 2007-06-01 12:00 UTC (day)
  std::int32_t gold_after = 0;
  std::uint32_t grade_exp_after = 0;
  int chubs_caught = 0, casts = 0, released = 0;
  {
    WorldService w(real_config(dir, &clock));
    std::vector<std::vector<std::uint8_t>> frames;
    w.set_frame_tap([&](const std::string&, std::span<const std::uint8_t> f) { frames.emplace_back(f.begin(), f.end()); });
    std::string err;
    REQUIRE(w.load(err));
    HeadlessClient c(w, &real_data());
    REQUIRE(c.g_.quest.loaded);
    REQUIRE(c.g_.quest.quests.size() == 12);
    enter_world(c, "Quester", true);

    // QuestListNotify at world entry: 12 records, all available; on map 0 at level 1 only
    // quest 1 is offered.
    CHECK(c.g_.quest.quest_list_records == 12);
    CHECK(c.g_.quest.current_quest == 0);
    REQUIRE(c.g_.quest.available_count == 1);
    CHECK(c.g_.quest.row(c.g_.quest.available[0])->number == 1);
    const std::int32_t gold0 = c.g_.player.info.gold;

    // Before accepting: the HUD button says "There are no current quests." (GAMEIN 0xDB).
    CHECK_FALSE(fc::net::quest_open_current(c.g_, c));
    CHECK(c.chat_lines_.back() == "There are no current quests.");

    std::size_t from = c.received_.size();
    accept(c, 1);
    CHECK(since(c.received_, from) == std::vector<std::string>{"StartQuestReply"});
    CHECK(c.g_.quest.last_start_status == 1);
    CHECK(c.g_.quest.current_quest == 1);
    CHECK(c.g_.quest.row(c.g_.quest.index_of(1))->state == fc::net::kQuestActive);
    CHECK(c.g_.quest.row(c.g_.quest.index_of(1))->start == static_cast<std::uint32_t>(clock));
    CHECK(c.g_.quest.available_count == 0);
    CHECK(w.state_json()["quests"]["active"] == 1);
    // Accepting again is refused (one quest at a time: INVALID_ADD).
    fc::net::quest_talk(c.g_, c);  // current quest -> panel (2)
    CHECK(fc::net::send_start_quest(c.net_, 1) == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(c.g_.quest.last_start_status == 3);
    fc::net::quest_panel_button(c.net_, c.g_, c, 0x10);  // close

    // Leeches for the small fish (A-W4-07 bait rule x2 for 36), bought in the Sanctuary shop and
    // put on equipment slot 10 (the Earthworms go to bag 2).
    REQUIRE(fc::net::send_item_buy(c.net_, 0x0A0004, 100) == fc::net::SendResult::kSent);
    c.frame(1);
    int leech_slot = -1;
    for (int s = 0; s < 24; ++s) {
      if (c.g_.player.bags[2][static_cast<std::size_t>(s)].item_key == 0x0A0004) leech_slot = s;
    }
    REQUIRE(leech_slot >= 0);
    REQUIRE(fc::net::send_item_move(c.net_, 2, leech_slot, 5, 10) == fc::net::SendResult::kSent);
    c.frame(1);
    REQUIRE(c.g_.player.equipment[10].item_key == 0x0A0004);

    // Fish from Sanctuary seat 0: keep the Pale Chubs and up to 4 other fish (they must not be
    // handed in), release the rest (a lost fight keeps nothing).
    REQUIRE(fc::net::send_take_chair(c.net_, 0) == fc::net::SendResult::kSent);
    c.frame(1);
    REQUIRE(fc::net::send_fishing_ready(c.net_) == fc::net::SendResult::kSent);
    c.frame(1);
    const auto& seat = (*w.fishing().seats_of(0))[0];
    int others_kept = 0;
    while (chubs_caught < 3 && casts < 120) {
      clock += 30;  // the world clock moves on (catch times after the start)
      const int bites = c.g_.fishing.bite_count;
      REQUIRE(fc::net::send_throw_cork(c.net_, seat.x + 4.0f, seat.z + 4.0f, 2.4f) == fc::net::SendResult::kSent);
      c.frame(1);
      REQUIRE(c.g_.fishing.cork_landed == casts + 1);
      ++casts;
      for (int i = 0; i < 60 * 22 && c.g_.fishing.bite_count == bites; ++i) c.frame(1);
      REQUIRE(c.g_.fishing.bite_count == bites + 1);
      const bool chub = c.g_.fishing.fish_id == kPaleChub;
      const bool keep = chub || others_kept < 4;
      REQUIRE(fc::net::send_strike(c.net_, c.g_, true) == fc::net::SendResult::kSent);
      c.frame(1);
      REQUIRE(fc::net::send_fighting_finish(c.net_, c.g_, keep, static_cast<std::uint32_t>(c.g_.fishing.fish_id), 50) ==
              fc::net::SendResult::kSent);
      c.frame(2);
      if (chub) {
        ++chubs_caught;
        // W4 catch -> quest progress (world view and the client's own count).
        const auto st = w.state_json()["quests"]["list"][0];
        CHECK(st["have"][0] == chubs_caught);
        CHECK(st["need"][0] == 3);
      } else if (keep) {
        ++others_kept;
      } else {
        ++released;
      }
    }
    REQUIRE(chubs_caught == 3);
    std::printf("quest_playthrough: %d casts, 3 Pale Chubs, %d other fish kept, %d released\n", casts, others_kept,
                released);
    CHECK(w.state_json()["quests"]["list"][0]["complete"] == true);

    // The HUD quest button: progress check selects the 3 chubs, Complete is enabled.
    REQUIRE(fc::net::quest_open_current(c.g_, c));
    CHECK(c.g_.quest.panel_mode == 3);
    CHECK(c.g_.quest.pending == std::array<int, 4>{0, 0, 0, 0});
    CHECK(c.g_.quest.progress_text.rfind("Pale Chub", 0) == 0);
    CHECK(c.g_.quest.progress_text.find("3/3") != std::string::npos);
    int selected = 0;
    for (const int s : c.g_.quest.fish_sel1) {
      if (s < 0) continue;
      ++selected;
      CHECK(c.g_.player.keep_net[static_cast<std::size_t>(s)].fish_id == kPaleChub);
    }
    CHECK(selected == 3);
    const int net_before = w.state_json()["char"]["keepnet"]["count"].get<int>();

    // Complete -> FinishQuestReq; the world answers with the reply, gold and grade exp.
    from = c.received_.size();
    REQUIRE(fc::net::quest_panel_button(c.net_, c.g_, c, 0x14) == fc::net::SendResult::kSent);
    REQUIRE(c.sent_.back() == "FinishQuestReq");
    c.frame(1);
    CHECK(since(c.received_, from) ==
          std::vector<std::string>{"FinishQuestReply", "UpdateGoldNotify", "UpdateExpNotify"});
    CHECK(c.g_.quest.last_finish_status == 1);
    CHECK(c.g_.quest.current_quest == 0);
    CHECK(c.g_.quest.row(c.g_.quest.index_of(1))->state == fc::net::kQuestDone);
    CHECK_FALSE(c.g_.quest.panel_open);
    CHECK(c.g_.player.info.gold == gold0 - 500 + 10000);  // 100 Leeches at 5 ping, then the reward
    CHECK(c.g_.player.info.grade_exp == 20);
    CHECK(c.chat_lines_.back().find("20") != std::string::npos);  // "%s %s %d" grade exp line
    int chubs_left = 0, fish_left = 0;
    for (const auto& e : c.g_.player.keep_net) {
      fish_left += e.fish_id >= 0 ? 1 : 0;
      chubs_left += e.fish_id == kPaleChub ? 1 : 0;
    }
    CHECK(chubs_left == 0);
    CHECK(fish_left == net_before - 3);
    const auto st = w.state_json();
    CHECK(st["char"]["keepnet"]["count"] == net_before - 3);
    CHECK(st["char"]["gold"] == c.g_.player.info.gold);
    CHECK(st["char"]["grade_exp"] == 20);
    CHECK(st["quests"]["active"] == 0);
    CHECK(st["quests"]["list"][0]["state"] == "done");
    CHECK(st["quests"]["list"][0]["completions"] == 1);
    // Nothing is offered here any more.
    CHECK(fc::net::quest_talk(c.g_, c) == 4);
    CHECK(c.chat_lines_.back() == "There are no possible quests");
    // A second hand-in of a finished quest is refused.
    CHECK(fc::net::send_finish_quest(c.net_, c.g_, 1) == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(c.g_.quest.last_finish_status == 3);
    gold_after = c.g_.player.info.gold;
    grade_exp_after = c.g_.player.info.grade_exp;

    const auto seen = decode_all(frames);
    CHECK(seen.at("QuestListNotify") == 1);
    CHECK(seen.at("StartQuestReply") == 2);
    CHECK(seen.at("FinishQuestReply") == 2);
    CHECK(c.net_.game().stats().frames_skipped_unknown == 0);
    CHECK(c.net_.game().stats().frames_bad_body == 0);
  }

  // Restart from profile.json: the quest is done, the gold and grade exp are kept.
  WorldService w(real_config(dir, &clock));
  std::vector<std::vector<std::uint8_t>> frames;
  w.set_frame_tap([&](const std::string&, std::span<const std::uint8_t> f) { frames.emplace_back(f.begin(), f.end()); });
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  enter_world(c, "Quester", false);
  CHECK(c.g_.quest.quest_list_records == 12);
  CHECK(c.g_.quest.row(c.g_.quest.index_of(1))->state == fc::net::kQuestDone);
  CHECK(c.g_.quest.available_count == 0);
  CHECK(c.g_.quest.current_quest == 0);
  CHECK(c.g_.player.info.gold == gold_after);
  const auto st = w.state_json();
  CHECK(st["char"]["grade_exp"] == grade_exp_after);
  CHECK(st["quests"]["list"][0]["state"] == "done");
  CHECK(st["char"]["quests"][0]["state"] == "done");
  CHECK(st["char"]["quests"][0]["finished"] > 0);
  decode_all(frames);
  CHECK(c.net_.game().stats().frames_bad_body == 0);
}

TEST_CASE("world.quest_timeout_real", "[world][assets]") {
  // Quest 2 "Chubs: Tastier than they sound" (level 5, 2 x fish 5 in 1200 s). The character is
  // given level 5 through the rules' starting level.
  const fs::path dir = temp_profile("quest_timeout");
  std::time_t clock = 1180699200;
  WorldConfig cfg = real_config(dir, &clock);
  cfg.rules.start.level = 5;
  WorldService w(std::move(cfg));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  enter_world(c, "Timer", true);
  REQUIRE(c.g_.player.info.level == 5);
  accept(c, 2);
  REQUIRE(c.g_.quest.current_quest == 2);
  CHECK(c.g_.quest.time_limit == 1200);
  CHECK(c.g_.quest.timer_running);
  CHECK(c.ui_.back().msg == 0x2082152u);  // the time window (FLCQuestTime) is shown
  // Two fish 5 in the keep-net after the start (W3's keep-net insert, as a catch does).
  clock += 60;
  REQUIRE(w.add_fish_to_keep_net(5, 30.0f, static_cast<std::uint32_t>(clock), 10) >= 0);
  REQUIRE(w.add_fish_to_keep_net(5, 31.0f, static_cast<std::uint32_t>(clock), 10) >= 0);
  // The client learns of them with the next FishList (the catch reply does that in play).
  c.g_.player.keep_net[0] = fc::net::FishEntry{5, 30.0f, 10, static_cast<std::uint32_t>(clock), ""};
  c.g_.player.keep_net[1] = fc::net::FishEntry{5, 31.0f, 10, static_cast<std::uint32_t>(clock), ""};
  // 21 minutes later the world refuses the hand-in (QUEST_TIME_OUT), the client keeps its state.
  clock += 21 * 60;
  REQUIRE(fc::net::quest_open_current(c.g_, c));
  CHECK(c.g_.quest.panel_mode == 3);
  REQUIRE(fc::net::quest_panel_button(c.net_, c.g_, c, 0x14) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(c.g_.quest.last_finish_status == 2);
  CHECK(c.g_.quest.current_quest == 2);
  CHECK(w.state_json()["char"]["keepnet"]["count"] == 2);
  // The client's own window ran out too: Complete then only says "Time's up!".
  fc::net::quest_timer_tick(c.g_.quest, 1201.0f);
  CHECK_FALSE(fc::net::quest_time_left(c.g_.quest));
  fc::net::quest_refresh_progress(c.g_, c);
  CHECK(c.g_.quest.panel_mode == 4);
  const std::size_t sent = c.sent_.size();
  fc::net::quest_panel_button(c.net_, c.g_, c, 0x14);
  CHECK(c.sent_.size() == sent);
  CHECK(c.chat_lines_.back() == "Time's up!");
  // Give up: FailQuestReply 1, the quest is offered again.
  REQUIRE(fc::net::quest_panel_button(c.net_, c.g_, c, 0x13) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(c.g_.quest.last_fail_status == 1);
  CHECK(c.g_.quest.current_quest == 0);
  CHECK(c.g_.quest.row(c.g_.quest.index_of(2))->state == fc::net::kQuestAvailable);
  CHECK(c.g_.quest.available_count == 2);  // quests 1 and 2 (level 5)
  CHECK_FALSE(c.g_.quest.timer_running);
  const auto st = w.state_json();
  CHECK(st["quests"]["active"] == 0);
  CHECK(st["quests"]["list"][1]["state"] == "available");
  CHECK(st["char"]["quests"][0]["abandoned"] == 1);
  // Giving up a quest that is not in progress: INVALID_DELETE (3).
  REQUIRE(fc::net::send_fail_quest(c.net_, 2) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(c.g_.quest.last_fail_status == 3);
}
