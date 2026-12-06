// W2 acceptance (ctest -L world): the session flow between the real client handlers and the
// world service, the save file, and the bytes on the links.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/register.h"
#include "fl_network/packet_manager.h"
#include "fl_network/stream.h"
#include "headless_client.h"
#include "world/profile.h"
#include "world/rules.h"
#include "world/shop.h"
#include "world/world_service.h"

namespace fs = std::filesystem;
namespace msg = fc::net::msg;
using fc::test::HeadlessClient;
using fc::world::WorldConfig;
using fc::world::WorldService;

namespace {

// A fresh folder under the build tree's test output for each test.
fs::path temp_profile(const std::string& name) {
  const fs::path dir = fs::temp_directory_path() / "fc_world_tests" / name;
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  return dir;
}

WorldConfig config_for(const fs::path& dir) {
  WorldConfig cfg;
  cfg.save_file = dir / "profile.json";
  cfg.now = [] { return static_cast<std::time_t>(1180699200); };  // 2007-06-01 12:00 UTC
  return cfg;
}

struct Frame {
  std::string link;
  std::vector<std::uint8_t> bytes;
};

// Names of the messages received since the given index.
std::vector<std::string> since(const std::vector<std::string>& v, std::size_t from) {
  return std::vector<std::string>(v.begin() + static_cast<std::ptrdiff_t>(std::min(from, v.size())), v.end());
}

bool has_ui(const HeadlessClient& c, std::uint32_t msg, int b = -1) {
  return std::any_of(c.ui_.begin(), c.ui_.end(), [&](const auto& u) { return u.msg == msg && (b < 0 || u.b == b); });
}

// Login connection up to CheckInReply (state 2).
void login(HeadlessClient& c) {
  REQUIRE(c.connect_login());
  c.frame(3);
}

// Map Select slot click up to ChannelListReply (state 4).
void enter_map_server(HeadlessClient& c, int slot) {
  REQUIRE(c.click_slot(slot));
  c.frame(3);
}

void create(HeadlessClient& c, int avatar, const std::string& name) {
  msg::CharCreateReq req;
  req.avatar_slot_1to4 = static_cast<std::uint8_t>(avatar);
  req.name = name;
  REQUIRE(fc::net::send_char_create_req(c.net_, req) == fc::net::SendResult::kSent);
  c.frame(2);
}

void select_and_join(HeadlessClient& c, const std::string& name) {
  // The character select UI sets the selection index before sending (CharSelect.mpd, G2).
  for (std::uint32_t i = 0; i < 4; ++i) {
    if (c.g_.chars[i].name == name) c.g_.selected_char = i;
  }
  msg::CharSelectReq req;
  req.name = name;
  REQUIRE(fc::net::send_char_select_req(c.net_, req) == fc::net::SendResult::kSent);
  c.frame(4);
}

}  // namespace

TEST_CASE("world.rules_embedded", "[world]") {
  const auto& r = fc::world::default_rules();
  REQUIRE(r.maps.size() == 11);
  // Slot <- server id (A4b §6): the rules must give each slot
  // the id that the client maps back to the same slot.
  static constexpr int kSlotOfId[11] = {4, 2, 1, 3, 5, 0, 6, 7, 8, 9, 10};
  for (const auto& m : r.maps) {
    INFO("map " << m.index);
    REQUIRE(m.server_id >= 10);
    REQUIRE(m.server_id <= 20);
    CHECK(kSlotOfId[m.server_id - 10] == m.index);
  }
  CHECK(r.gs_key != 0);
  CHECK(r.start.hp > 0);
  CHECK(r.start.hp_max >= r.start.hp);
  std::string err;
  fc::world::WorldRules bad;
  CHECK_FALSE(fc::world::parse_rules(R"({"maps": []})", bad, err));
  CHECK_FALSE(err.empty());
}

// Q1: a rules file with "$extends": "builtin" is a JSON merge patch over the embedded rules.
TEST_CASE("world.rules_overlay", "[world]") {
  std::string merged, err;
  REQUIRE(fc::world::resolve_rules_overlay(R"({"maps": []})", merged, err));
  CHECK(merged == R"({"maps": []})");  // no "$extends": unchanged
  REQUIRE(fc::world::resolve_rules_overlay(
      R"({"$extends": "builtin", "time": {"mode": "fixed", "hour": 14},
          "fishing": {"bite_delay_s": [12.0, 12.0]}, "progression": {"exp_curve": {"base": 45.0}}})",
      merged, err));
  fc::world::WorldRules r;
  REQUIRE(fc::world::parse_rules(merged, r, err));
  const fc::world::WorldRules& d = fc::world::default_rules();
  CHECK(r.maps.size() == d.maps.size());          // untouched sections stay
  CHECK(r.start.gold == d.start.gold);
  CHECK(r.fixed_time);
  CHECK(r.fixed_hour == 14);
  CHECK(r.fixed_minute == d.fixed_minute);        // objects merge key by key
  CHECK(r.progression.base == Catch::Approx(45.0));
  CHECK(r.progression.exponent == Catch::Approx(d.progression.exponent));
  CHECK_FALSE(fc::world::resolve_rules_overlay(R"({"$extends": "other"})", merged, err));
  CHECK_FALSE(fc::world::resolve_rules_overlay(R"({"$extends": )", merged, err));
  // The committed Q1 rules file loads.
  const fs::path q1 = fs::path(FC_SOURCE_DIR) / "tests" / "data" / "q1_rules.json";
  if (fs::exists(q1)) {
    REQUIRE(fc::world::load_rules_file(q1, r, err));
    CHECK(r.fishing.bite_delay_min_s == Catch::Approx(12.0));
  }
}

TEST_CASE("world.session_fresh", "[world]") {
  const fs::path dir = temp_profile("session_fresh");
  WorldService w(config_for(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w);

  // 1) login connection: 03 -> LoginReq -> 05, 08 -> CheckInReq -> 07 => state 2
  login(c);
  CHECK(c.received_ == std::vector<std::string>{"LoginConnectedNotify", "LoginReply", "ServerListNotify",
                                                 "CheckInReply"});
  CHECK(c.sent_ == std::vector<std::string>{"LoginReq", "CheckInReq"});
  CHECK(c.states_ == std::vector<int>{2});
  CHECK(c.g_.gs_key == w.rules().gs_key);
  CHECK(c.g_.checked_in == 1);
  CHECK(c.login_expected_);
  CHECK(c.clock_hm_.first >= 0);  // ServerListNotify started the game clock
  // 11 records, each in the slot gives (A4b §6 table).
  int enabled = 0;
  for (int s = 0; s < 11; ++s) {
    const auto& e = c.g_.servers[static_cast<std::size_t>(s)];
    if (!e.disabled()) ++enabled;
    CHECK(e.port == w.rules().port_of_slot(s));
  }
  CHECK(enabled == 11);
  CHECK(c.g_.servers[0].id == 15);
  CHECK(c.g_.servers[0].name == "The Sanctuary");
  CHECK(c.g_.servers[6].id == 16);

  // 2) Map Select slot 0 (The Sanctuary): 09 -> GSLoginReq -> 0B, 33, 12D.., 3D => state 4.
  //    No ZoneListReply unasked: the original throws in state 2 and the client loses
  //    the ChannelListReply behind it (oracle O1-BUG-1, A-W2-18).
  std::size_t mark = c.received_.size();
  enter_map_server(c, 0);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"GameConnectedNotify", "GSLoginReply", "MyCharListNotify",
                                                              "ChannelListReply"});
  CHECK(c.states_ == std::vector<int>{2, 4});
  CHECK(c.char_list_flag_);              // MyCharList arrived while still in state 2
  CHECK(c.g_.selected_char == 0xFF);     // empty list -> character creation
  CHECK(c.g_.channel_count == 1);
  CHECK(c.g_.channels[0].map_index == 0);
  CHECK(c.g_.channels[0].channel_id == 1);
  CHECK(c.g_.zones[6].name.empty());     // not sent yet
  // The select screen's slot click asks for the zone list with row 0's channel id,
  // exactly as the original client did over TCP (oracle run3: 3E "01 00" -> 3F).
  mark = c.received_.size();
  msg::ZoneListReq ask;
  ask.f0 = static_cast<std::int16_t>(c.g_.channels[0].channel_id);
  fc::net::send_zone_list_req(c.net_, ask);
  c.frame(2);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"ZoneListReply"});
  CHECK(c.g_.zones[6].name == "Bamboo Forest");
  CHECK(c.states_ == std::vector<int>{2, 4});
  CHECK(c.game_expected_);
  CHECK_FALSE(c.login_expected_);

  // 3) CharCreateReq(avatar 1, "Tester") -> 36 = 1, 37 (+ 78 for the select screen)
  mark = c.received_.size();
  create(c, 1, "Tester");
  CHECK(since(c.received_, mark) ==
        std::vector<std::string>{"CharCreateReply", "CharCreateNotify", "UpdateAbilityNotify", "ItemListNotify"});
  CHECK(has_ui(c, 0x2082603));
  CHECK(has_ui(c, 0x2089000, 8));  // "Character created"
  CHECK(c.g_.chars[0].name == "Tester");
  CHECK(c.g_.chars[0].level == 1);
  CHECK(c.g_.chars[0].hp > 0);
  CHECK_FALSE(c.net_.limiter().pending(1));  // CharCreateReply released limiter slot 1

  // 4) CharSelectReq -> 3B = 1 -> (client) ZoneJoinReq -> 41 = 1 => state 7, then the pushes
  mark = c.received_.size();
  const std::size_t sent_mark = c.sent_.size();
  select_and_join(c, "Tester");
  CHECK(since(c.sent_, sent_mark) == std::vector<std::string>{"CharSelectReq", "ZoneJoinReq"});
  CHECK(since(c.received_, mark) ==
        std::vector<std::string>{"CharSelectReply", "AquaListNotify" /* L1b */, "ZoneJoinReply", "GameTimeNotify",
                                 "WeatherNotify",
                                 "UpdateAbilityNotify", "InvenSizeNotify", "ItemListNotify", "FishListNotify",
                                 "FunctionListNotify", "QuestListNotify", "CatalogListNotify",
                                 "UpdateGoldNotify"});
  CHECK(c.states_ == std::vector<int>{2, 4, 7});
  CHECK(c.state_ticks_ == 1);  // ticks the state manager at once
  const auto& rule = *w.rules().map(0);
  CHECK(c.g_.spawn_x == rule.spawn_x);
  CHECK(c.g_.spawn_z == rule.spawn_z);
  CHECK(c.g_.my_object_id == w.rules().object_id_base + 1);
  CHECK(c.g_.zone_char_slot == 1);
  CHECK(c.g_.new_player == 1);  // level 1, no exp
  // UpdateAbility in state 7 sets HP (the only HP source, R03 §5 step 21).
  CHECK(c.g_.ability_received == 1);
  CHECK(c.g_.player.info.hp > 0);
  CHECK(c.g_.player.info.hp == w.rules().start.hp);
  CHECK(c.g_.player.info.hp_max == w.rules().start.hp_max);
  CHECK(c.g_.player.info.gold == w.rules().start.gold);
  CHECK(c.g_.player.bag_capacity[1] == w.rules().bag1);
  CHECK(c.g_.player.keep_net_capacity == w.rules().keep_net);
  CHECK(c.g_.game_time_received == 1);
  CHECK(c.net_.login().stats().frames_bad_body == 0);
  CHECK(c.net_.game().stats().frames_bad_body == 0);

  // World state as the scenario probe sees it.
  const auto st = w.state_json();
  CHECK(st.at("session").at("in_zone").get<bool>());
  CHECK(st.at("char").at("name").get<std::string>() == "Tester");
  CHECK(st.at("char").at("gold").get<int>() == w.rules().start.gold);
  CHECK(fs::exists(dir / "profile.json"));
  CHECK_FALSE(fs::exists(dir / "profile.json.tmp"));
}

TEST_CASE("world.session_persist", "[world]") {
  const fs::path dir = temp_profile("session_persist");
  int level = 0, gold = 0;
  {
    WorldService w(config_for(dir));
    std::string err;
    REQUIRE(w.load(err));
    HeadlessClient c(w);
    login(c);
    enter_map_server(c, 0);
    create(c, 1, "Tester");
    select_and_join(c, "Tester");
    REQUIRE(c.state_ == 7);
    level = c.g_.player.info.level;
    gold = c.g_.player.info.gold;
    REQUIRE(w.saves() >= 2);
  }
  // A new world on the same profile folder (a restart).
  WorldService w(config_for(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w);
  login(c);
  enter_map_server(c, 0);
  REQUIRE(c.state_ == 4);
  const auto& slot = c.g_.chars[0];
  CHECK(slot.name == "Tester");
  CHECK(slot.slot == 1);
  CHECK(slot.level == level);
  CHECK(slot.gold == gold);
  CHECK(slot.hp == w.rules().start.hp);   // UpdateAbility outside state 7 wrote the slot
  CHECK(c.g_.selected_char == 0);        // last selected character is preselected
  // The same character enters the world again.
  select_and_join(c, "Tester");
  CHECK(c.state_ == 7);
  CHECK(c.g_.player.info.gold == gold);
  // The file itself.
  std::ifstream in(dir / "profile.json");
  const auto j = nlohmann::json::parse(in);
  CHECK(j.at("version").get<int>() == 1);
  CHECK(j.at("characters").size() == 1);
  CHECK(j.at("characters")[0].at("name").get<std::string>() == "Tester");
  CHECK(j.at("characters")[0].at("last_map").get<int>() == 0);
}

TEST_CASE("world.frames_decode_cleanly", "[world]") {
  // Every byte the world sends, during a full session with errors, decodes with the W1 codec
  // into a registered client message with no leftover bytes and re-encodes to the same bytes.
  const fs::path dir = temp_profile("frames");
  WorldService w(config_for(dir));
  std::string err;
  REQUIRE(w.load(err));
  std::vector<Frame> frames;
  w.set_frame_tap([&](const std::string& link, std::span<const std::uint8_t> f) {
    frames.push_back({link, std::vector<std::uint8_t>(f.begin(), f.end())});
  });
  HeadlessClient c(w);
  login(c);
  enter_map_server(c, 0);
  create(c, 1, "x");          // invalid name
  create(c, 1, "Tester");
  create(c, 1, "Other");      // slot taken
  create(c, 2, "tester");     // name taken
  create(c, 2, "Rory2");
  msg::ZoneListReq zl;
  fc::net::send_zone_list_req(c.net_, zl);
  c.frame(2);
  select_and_join(c, "Tester");
  REQUIRE(c.state_ == 7);

  fc::net::PacketManager pm;
  fc::net::register_client_packets(pm);
  std::map<std::string, int> seen;
  std::size_t total = 0;
  for (const Frame& f : frames) {
    REQUIRE(f.bytes.size() >= 4);
    const auto opcode = static_cast<std::uint16_t>(f.bytes[0] | (f.bytes[1] << 8));
    const auto body_len = static_cast<std::uint16_t>(f.bytes[2] | (f.bytes[3] << 8));
    INFO("opcode " << opcode << " on " << f.link);
    REQUIRE(f.bytes.size() == 4u + body_len);
    auto m = pm.create_packet(opcode);
    REQUIRE(m);  // a message the client has registered
    fc::net::StreamReader r(std::span<const std::uint8_t>(f.bytes.data() + 4, body_len));
    REQUIRE(m->deserialize(r));
    REQUIRE(r.ok());
    CHECK(r.consumed() == body_len);
    std::vector<std::uint8_t> again;
    REQUIRE(fc::net::encode_frame(*m, again));
    CHECK(again == f.bytes);
    ++seen[std::string(m->get_name())];
    total += f.bytes.size();
  }
  CHECK(frames.size() > 20);
  CHECK(total > 200);
  CHECK(seen["CharCreateReply"] == 5);
  CHECK(seen["ZoneListReply"] == 1);  // only the requested one (A-W2-18)
  // The client's receive loops agree: nothing skipped, nothing malformed.
  CHECK(c.net_.login().stats().frames_skipped_unknown == 0);
  CHECK(c.net_.game().stats().frames_skipped_unknown == 0);
  CHECK(c.net_.login().stats().frames_bad_body == 0);
  CHECK(c.net_.game().stats().frames_bad_body == 0);
  CHECK(c.net_.login().stats().frames_dispatched + c.net_.game().stats().frames_dispatched == frames.size());
}

TEST_CASE("world.char_create_rules", "[world]") {
  const fs::path dir = temp_profile("create_rules");
  WorldService w(config_for(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w);
  login(c);
  enter_map_server(c, 0);
  auto last_box = [&] { return c.ui_.empty() ? 0 : c.ui_.back().b; };

  create(c, 1, "x");  // too short -> status 0 -> "Invalid character name" (6)
  CHECK(last_box() == 6);
  create(c, 1, "bad name");  // space -> 0
  CHECK(last_box() == 6);
  create(c, 5, "Tester");  // avatar 5 is not playable -> 0
  CHECK(last_box() == 6);
  create(c, 1, "Tester");
  CHECK(c.g_.chars[0].name == "Tester");
  create(c, 1, "Second");  // slot 1 taken -> 2 -> 0x51
  CHECK(last_box() == 0x51);
  create(c, 3, "TESTER");  // name taken (case-insensitive) -> 5 -> 7
  CHECK(last_box() == 7);
  create(c, 3, "Kinyo1");  // L5: Kinyo needs its cash unlock first (A-L5-06) -> 0 -> 6
  CHECK(last_box() == 6);
  CHECK(c.g_.chars[2].name.empty());
  // The create screen's Kinyo frame buys it (CashItemBuyGameClientReq, free offline cash).
  REQUIRE(fc::net::send_kinyo_buy(c.net_, c.g_, c, "Kinyo1") == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(c.g_.chars[2].name == "Kinyo1");
  CHECK(w.profile().chars[2]->char_id == 2);

  // Delete and select of an unknown name.
  msg::CharSelectReq sel;
  sel.name = "Nobody";
  fc::net::send_char_select_req(c.net_, sel);
  c.frame(2);
  CHECK(has_ui(c, 0x2089000, 2));  // CharSelectReply 0 -> box text 2
  msg::CharDeleteReq del;
  del.name = "kinyo1";
  fc::net::send_char_delete_req(c.net_, del);
  c.frame(2);
  CHECK_FALSE(w.profile().chars[2].has_value());
}

TEST_CASE("world.zone_join_rules", "[world]") {
  const fs::path dir = temp_profile("zone_rules");
  WorldService w(config_for(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w);
  login(c);
  // Bamboo Forest (slot 6) asks for level 100 on its tile: a level-1 character is refused with
  // ZoneJoinReply 5 -> "Invalid level" (0x4E), and the client stays in state 4.
  enter_map_server(c, 6);
  REQUIRE(c.state_ == 4);
  CHECK(c.g_.channels[0].map_index == 6);
  create(c, 1, "Tester");
  select_and_join(c, "Tester");
  CHECK(c.state_ == 4);
  CHECK(has_ui(c, 0x2089000, 0x4E));
  CHECK_FALSE(w.state_json().at("session").at("in_zone").get<bool>());
}

TEST_CASE("world.walk_updates_position", "[world]") {
  // Oracle O1-BUG-3: the original client reports every walk with MoveReq + MoveCompleteReq and
  // needs no reply; the world records the arrival point. Bytes are a real frame of the original
  // client (oracle run4 #40: arrival x 47.67, z 82.0, height 0.11, mode 0).
  const fs::path dir = temp_profile("walk");
  WorldService w(config_for(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w);
  login(c);
  enter_map_server(c, 0);
  create(c, 1, "Walker");
  select_and_join(c, "Walker");
  REQUIRE(c.state_ == 7);
  const std::size_t sent_before = c.received_.size();
  const std::vector<std::uint8_t> body = {0x12, 0xAC, 0x3E, 0x42, 0x47, 0x00, 0xA4, 0x42,
                                          0x20, 0xCE, 0xE6, 0x3D, 0x00};
  msg::MoveCompleteReq mc;
  fc::net::StreamReader r(body);
  REQUIRE(mc.deserialize(r));
  REQUIRE(c.net_.game().send(mc));
  msg::MoveReq mv;  // a walk start: accepted silently
  REQUIRE(c.net_.game().send(mv));
  c.frame(2);
  const auto pos = w.state_json().at("player").at("pos");
  CHECK(pos.at(0).get<float>() == Catch::Approx(47.668f).epsilon(1e-4));
  CHECK(pos.at(1).get<float>() == Catch::Approx(82.0005f).epsilon(1e-4));
  CHECK(c.received_.size() == sent_before);  // no reply: the client walks on its own
}

TEST_CASE("world.gs_login_needs_the_key", "[world]") {
  WorldService w(config_for(temp_profile("gs_key")));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w);
  login(c);
  c.g_.gs_key ^= 0x55;  // a wrong key
  REQUIRE(c.click_slot(0));
  c.frame(3);
  CHECK(c.state_ == 2);  // no character list, no channel list
  CHECK(std::find(c.received_.begin(), c.received_.end(), "ChannelListReply") == c.received_.end());
  CHECK_FALSE(c.click_slot(0));  // checked_in was cleared by the first click
}

TEST_CASE("world.profile_atomic_and_corrupt", "[world]") {
  const fs::path dir = temp_profile("profile_io");
  const fs::path file = dir / "profile.json";
  fc::world::ProfileData p;
  fc::world::CharacterRecord r;
  r.char_id = 7;
  r.slot = 2;
  r.name = "Sonya";
  r.gold = 1234;
  p.chars[1] = r;
  p.last_selected_slot = 2;
  std::string err;
  REQUIRE(fc::world::save_profile(file, p, err));
  REQUIRE(fc::world::save_profile(file, p, err));  // replacing an existing file
  CHECK_FALSE(fs::exists(dir / "profile.json.tmp"));
  fc::world::ProfileData q;
  REQUIRE(fc::world::load_profile(file, q, err) == fc::world::LoadResult::kLoaded);
  REQUIRE(q.chars[1].has_value());
  CHECK(q.chars[1]->name == "Sonya");
  CHECK(q.chars[1]->gold == 1234);
  CHECK(q.next_char_id == 8);
  CHECK(q.last_selected_slot == 2);

  // A corrupt file is reported and never overwritten.
  {
    std::ofstream out(file, std::ios::trunc);
    out << "{ not json";
  }
  WorldConfig cfg = config_for(dir);
  WorldService w(cfg);
  CHECK_FALSE(w.load(err));
  HeadlessClient c(w);
  login(c);
  enter_map_server(c, 0);
  create(c, 1, "Tester");
  std::ifstream in(file);
  std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  CHECK(text == "{ not json");
}

// FIX2: the ways back. ZoneExitReq with return state 4 (system menu CHARACTER-SELECT)
// -> ZoneExitReply -> state 4 with the player info copied back; CheckOutReq (select
// screen "Back" / MAP-SELECT) -> CheckOutReply -> a new login connection ->
// LoginConnectedNotify ... CheckInReply -> state 2; Map Select works again; LogoutReq is answered
// by nothing but no longer "unhandled".
TEST_CASE("world.fix2_zone_exit_and_check_out", "[world][fix2]") {
  const fs::path dir = temp_profile("fix2_check_out");
  WorldService w(config_for(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w);
  login(c);
  enter_map_server(c, 0);
  create(c, 1, "Tester");
  select_and_join(c, "Tester");
  REQUIRE(c.states_ == std::vector<int>{2, 4, 7});
  c.g_.player.info.gold = 4321;  // the copy-back below must carry the player info into the slot

  // ZoneExitReq with return state 4
  c.set_return_state(4);
  std::size_t mark = c.received_.size();
  REQUIRE(fc::net::send_zone_exit_req(c.net_, msg::ZoneExitReq{}) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"ZoneExitReply"});
  CHECK(c.states_ == std::vector<int>{2, 4, 7, 4});
  CHECK(c.return_state() == 0);
  CHECK(c.g_.chars[0].gold == 4321);
  CHECK(c.g_.char_equipment[0][8].item.item_key == c.g_.player.equipment[8].item_key);
  CHECK_FALSE(w.state_json()["session"]["in_zone"].get<bool>());

  // CheckOutReq -> CheckOutReply -> login reconnect -> state 2
  mark = c.received_.size();
  REQUIRE(fc::net::send_check_out_req(c.net_, msg::CheckOutReq{}) == fc::net::SendResult::kSent);
  c.frame(4);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"CheckOutReply", "LoginConnectedNotify", "LoginReply",
                                                              "ServerListNotify", "CheckInReply"});
  CHECK(c.states_ == std::vector<int>{2, 4, 7, 4, 2});
  CHECK(c.g_.checked_in == 1);
  CHECK_FALSE(c.net_.limiter().pending(2));
  CHECK_FALSE(w.state_json()["session"]["gs_logged_in"].get<bool>());

  // Map Select again
  enter_map_server(c, 0);
  CHECK(c.states_ == std::vector<int>{2, 4, 7, 4, 2, 4});
  CHECK(c.g_.chars[0].name == "Tester");

  // GAME EXIT's LogoutReq: handled (saved), no reply
  mark = c.received_.size();
  REQUIRE(fc::net::send_logout_req(c.net_, msg::LogoutReq{}) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(since(c.received_, mark).empty());
}

// FIX2: the repair price FlCDurability shows and the world charges.
TEST_CASE("world.fix2_repair_price", "[world][fix2]") {
  using fc::world::repair_price;
  CHECK(repair_price(50, 10, 30) == 0);          // Basic Rod: 40 * 30 * 0.01 / 50 = 0.24
  CHECK(repair_price(100, 0, 5000) == 49);       // 100 * (5000 * 0.01f / 100): 0.01f is 0.0099999998
  CHECK(repair_price(100, 50, 5000) == 24);
  CHECK(repair_price(100, 100, 5000) == 0);
  CHECK(repair_price(100, 120, 5000) == 1);      // below 0 -> 1
  CHECK(repair_price(0, 0, 5000) == 1);          // no max durability (NaN) -> 1
}
