// L1a acceptance: the Aqua* handlers decode replies built byte by byte in the layout of the
// original deserializers (., layout_overrides for 0x167 and 0x171) and write
// the aquarium state; the senders put the original request layouts on the wire. The last test
// follows a feed/status cycle into the fish behaviour (dead fish float).
#include <windows.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <bit>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "engine/core/log.h"
#include "fl_data/item_manager.h"
#include "fl_main/procs/aquarium_scene.h"
#include "fl_network/connection.h"
#include "fl_network/generated/messages.h"
#include "fl_network/handlers/aqua_handlers.h"
#include "fl_network/handlers/register.h"
#include "fl_network/link.h"
#include "fl_network/net_clock.h"
#include "fl_objects/aqua/aqua_fish_mng.h"

using namespace fc;
using namespace fc::net;
using Catch::Matchers::WithinAbs;

namespace {

// Little-endian body builder in the wire layout of the original Serialize/Deserialize pairs.
struct Bytes {
  std::vector<std::uint8_t> b;
  Bytes& u8(std::uint8_t v) {
    b.push_back(v);
    return *this;
  }
  Bytes& u32(std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
    return *this;
  }
  Bytes& i32(std::int32_t v) { return u32(static_cast<std::uint32_t>(v)); }
  Bytes& f32(float v) { return u32(std::bit_cast<std::uint32_t>(v)); }
  Bytes& str8(const std::string& s) {
    u8(static_cast<std::uint8_t>(s.size()));
    b.insert(b.end(), s.begin(), s.end());
    return *this;
  }
  std::vector<std::uint8_t> frame(std::uint16_t op) const {
    std::vector<std::uint8_t> f = {static_cast<std::uint8_t>(op), static_cast<std::uint8_t>(op >> 8),
                                   static_cast<std::uint8_t>(b.size()), static_cast<std::uint8_t>(b.size() >> 8)};
    f.insert(f.end(), b.begin(), b.end());
    return f;
  }
};

struct FakeApp final : ClientApp {
  int state_ = 5;
  int return_state_ = 5;
  struct Ui {
    std::uint32_t msg;
    int a, b, c;
  };
  std::vector<Ui> ui;
  int state() const override { return state_; }
  void set_state(int s) override { state_ = s; }
  void state_tick() override {}
  int return_state() const override { return return_state_; }
  void set_return_state(int s) override { return_state_ = s; }
  void set_login_expected(bool) override {}
  void set_game_expected(bool) override {}
  void start_clock(int, int) override {}
  void ui_broadcast(std::uint32_t msg, int a, int b, int c) override { ui.push_back({msg, a, b, c}); }
  bool connect_login() override { return true; }
  bool connect_game(const std::string&, std::uint32_t) override { return true; }
  bool box_shown(int text) const {
    for (const auto& u : ui)
      if (u.msg == 0x2089000 && u.a == 2 && u.b == text) return true;
    return false;
  }
};

// Reads the lines written to a temporary Log.txt during the fixture's life.
struct LogFile {
  std::filesystem::path path =
      std::filesystem::temp_directory_path() / ("fc_l1a_aqua_" + std::to_string(GetCurrentProcessId()) + ".txt");
  LogFile() {
    fc::log::set_echo(false);
    REQUIRE(fc::log::open(path));
  }
  ~LogFile() {
    fc::log::close();
    std::error_code ec;
    std::filesystem::remove(path, ec);
    fc::log::set_echo(true);
  }
  bool contains(const std::string& s) const {
    std::ifstream in(path, std::ios::binary);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str().find(s) != std::string::npos;
  }
};

struct Fixture {
  FakeClock clock{1000};
  Link link{"game", clock};
  NetClient net{clock};
  GameGlobals g;
  AquaGlobals aqua;
  FakeApp app;
  Fixture() {
    REQUIRE(register_client_packets(net.packets()) == 148);
    register_aqua_handlers(net, g, aqua, app);
    net.game().attach(&link.client());
    link.connect();
    g.selected_char = 0;
    g.chars[0].f60 = -1;
    for (auto& f : g.player.aqua_fish) f.fish_id = -1;
    g.player.aqua_fish_capacity = 10;
  }
  void deliver(const Bytes& body, std::uint16_t op) {
    REQUIRE(link.server().send(body.frame(op)));
    REQUIRE(net.pump() == 1);
    REQUIRE(net.game().stats().frames_bad_body == 0);
  }
  // Frames the client sent to the server, as raw bytes.
  std::vector<std::uint8_t> sent() {
    std::vector<std::uint8_t> out;
    link.server().receive(out);
    return out;
  }
};

std::vector<std::uint8_t> expected_frame(std::uint16_t op, const Bytes& body) { return body.frame(op); }

// One FishListNotify-style record (deser): 44 bytes on the wire.
Bytes& fish_record(Bytes& b, std::uint32_t uid, std::uint32_t fish_id, float length, std::uint32_t caught,
                   std::uint32_t value, std::uint8_t slot, float freshness, float food) {
  return b.u32(uid).u32(fish_id).f32(length).u32(caught).u32(value).u8(10).u8(slot).f32(freshness).f32(2.5f).u32(7)
      .f32(food).u8(1).u8(2).u32(99);
}

constexpr std::uint32_t kJune1st2007Noon = 1180699200;  // 2007-06-01 12:00 UTC

}  // namespace

TEST_CASE("protocol.aqua.list_notify_orders_tanks_and_selects_the_first", "[protocol]") {
  Fixture fx;
  Bytes b;
  b.u8(0).u32(3);
  b.u32(7).i32(0xE000A).u8(0).str8("Pond").f32(0.5f);
  b.u32(5).i32(0xE0009).u8(1).str8("Basic").f32(0.25f);
  b.u32(9).i32(0xE0009).u8(0).str8("Second").f32(0.0f);
  fx.deliver(b, 0x160);
  REQUIRE(fx.aqua.my_aquariums.size() == 3);
  CHECK(fx.aqua.my_aquariums[0].key == 5);  // the 0xE0009 tanks first (two passes)
  CHECK(fx.aqua.my_aquariums[1].key == 9);
  CHECK(fx.aqua.my_aquariums[2].key == 7);
  CHECK(fx.aqua.my_aquariums[0].name == "Basic");
  CHECK(fx.aqua.my_aquariums[0].v24 == std::bit_cast<std::uint32_t>(0.25f));
  // Entering the aquarium: return state cleared, entry 0 selected on the wire.
  CHECK(fx.app.return_state_ == 0);
  CHECK(fx.g.chars[0].f60 == 0);
  CHECK(fx.sent() == expected_frame(0x162, Bytes{}.u32(5)));
  // Selecting the same index again sends nothing.
  CHECK_FALSE(send_aqua_select(fx.net, fx.g, fx.aqua, 0));
}

TEST_CASE("protocol.aqua.select_add_upgrade_water_replies", "[protocol]") {
  Fixture fx;
  LogFile log;
  fx.aqua.my_aquariums.push_back({5, 0xE0009, "Basic", "", 0, std::bit_cast<std::uint32_t>(0.7f)});
  fx.deliver(Bytes{}.u8(1).u32(5).f32(0.0f).u32(17), 0x163);  // AquaSelectReply
  CHECK(fx.aqua.ui.recommend == 17);
  CHECK(fx.aqua.my_aquariums[0].v20 == 17);
  CHECK(log.contains("Basic, SelectAquaOK!!(AQUA_SELECT_REPLY)"));
  fx.deliver(Bytes{}.u8(1).u32(5).f32(0.0f).u32(0xFFFFFFFFu), 0x163);
  CHECK(log.contains("AquaSelectReply - nRecommend Fail"));
  fx.deliver(Bytes{}.u8(0).u32(0).f32(0.0f).u32(0), 0x163);
  CHECK(log.contains("FAIELD - AQUA_SELECT_REPLY"));

  fx.aqua.ui.waiting = true;
  fx.deliver(Bytes{}.u32(11).i32(0xE000B).str8("New"), 0x161);  // AquaAddNotify
  REQUIRE(fx.aqua.my_aquariums.size() == 2);
  CHECK(fx.aqua.my_aquariums[1].key == 11);
  CHECK(fx.app.box_shown(0x4F));  // "Purchase completed."
  CHECK_FALSE(fx.aqua.ui.waiting);

  fx.deliver(Bytes{}.u8(1), 0x16F);  // AquaUpgradeReply
  CHECK(fx.app.box_shown(0x61));     // "Upgrade complete."
  CHECK(log.contains("AQUA_UP_SUCCESS"));
  fx.deliver(Bytes{}.u8(3), 0x16F);
  CHECK(fx.app.box_shown(0x0A));     // "Insufficient ping."
  fx.deliver(Bytes{}.u8(5), 0x16F);
  CHECK(log.contains("Reply Fail - AQUA_UP_LIMIT"));

  fx.aqua.ui.page = 0;
  fx.deliver(Bytes{}.u8(1), 0x16D);  // AquaReplaceWaterReply
  CHECK(fx.aqua.my_aquariums[0].v24 == 0);
  CHECK(fx.app.box_shown(0x68));     // "The water has been purified."
  REQUIRE(fx.aqua.events.size() >= 2);
  CHECK(fx.aqua.events[fx.aqua.events.size() - 2].call == AquaUiCall::kWaterRefresh);
  CHECK(fx.aqua.events.back().call == AquaUiCall::kShowPage);
  fx.deliver(Bytes{}.u8(2), 0x16D);
  CHECK(log.contains("Reply Fail - AquaReplaceWaterReply::INVALIDKEY"));
}

TEST_CASE("protocol.aqua.status_reply_fills_the_aquarium_bag", "[protocol]") {
  Fixture fx;
  fx.aqua.my_aquariums.push_back({5, 0xE0009, "Basic", "", 0, 0});
  fx.aqua.ui.page = 6;
  Bytes b;
  b.u8(1).u32(2);  // status, embedded FishListNotify count
  fish_record(b, 1001, 0, 31.5f, kJune1st2007Noon, 120, 0, 0.8f, 4.0f);
  fish_record(b, 1002, 11, 22.0f, kJune1st2007Noon, 80, 3, 0.0f, 0.0f);
  b.f32(0.375f);
  REQUIRE(b.b.size() == 1 + 4 + 2 * 44 + 4);
  fx.deliver(b, 0x167);
  const auto& bag = fx.g.player.aqua_fish;
  CHECK(bag[0].fish_id == 0);
  CHECK(bag[0].length_cm == 31.5f);
  CHECK(bag[0].value == 120);
  CHECK(bag[0].caught_time == kJune1st2007Noon);
  CHECK(bag[0].date == "2007/06/01");
  CHECK(bag[3].fish_id == 11);
  CHECK(fx.aqua.fish_stats[0].freshness == 0.8f);
  CHECK(fx.aqua.fish_stats[0].f1c == 2.5f);
  CHECK(fx.aqua.fish_stats[0].u20 == 7);
  CHECK(fx.aqua.fish_stats[0].food == 4.0f);
  CHECK(fx.aqua.fish_stats[0].u28 == 1);
  CHECK(fx.aqua.fish_stats[0].u29 == 2);
  CHECK(fx.aqua.fish_stats[0].u2c == 99);
  CHECK(fx.aqua.fish_stats[3].freshness == 0.0f);
  CHECK(fx.aqua.my_aquariums[0].v24 == std::bit_cast<std::uint32_t>(0.375f));
  REQUIRE(fx.aqua.events.size() == 2);
  CHECK(fx.aqua.events[0].call == AquaUiCall::kStatusRefresh);
  CHECK(fx.aqua.events[1].arg == 6);
  CHECK(fx.aqua.status_records == 2);
}

TEST_CASE("protocol.aqua.feed_reply_updates_food_values", "[protocol]") {
  Fixture fx;
  fx.aqua.ui.waiting = true;
  fx.aqua.ui.page = 6;
  fx.g.player.aqua_fish[0].fish_id = 0;
  fx.g.player.aqua_fish[3].fish_id = 11;
  Bytes b;
  b.u8(1).u32(2).u8(0).f32(3.5f).u8(3).f32(1.25f);
  fx.deliver(b, 0x16B);
  CHECK(fx.aqua.fish_stats[0].food == 3.5f);
  CHECK(fx.aqua.fish_stats[3].food == 1.25f);
  CHECK(fx.app.box_shown(0x69));               // "The fish have received food."
  CHECK_FALSE(fx.aqua.ui.waiting);
  REQUIRE(fx.aqua.events.size() == 1);         // page 6 is the feed page: no page switch
  CHECK(fx.aqua.events[0].call == AquaUiCall::kFeedRefresh);
  fx.deliver(Bytes{}.u8(3).u32(0), 0x16B);
  CHECK(fx.app.box_shown(0x0A));               // "Insufficient ping."
}

TEST_CASE("protocol.aqua.ranking_reply_three_fixed_lists", "[protocol]") {
  Fixture fx;
  Bytes b;
  auto rec = [&](std::uint32_t key, std::int32_t i0c, std::int32_t i10, const std::string& n, std::int32_t score) {
    b.u32(900).u32(key).i32(i0c).i32(i10).str8(n).str8("owner" + n).i32(score);
  };
  for (int i = 0; i < 5; ++i) rec(100 + i, 10 + i, 20 + i, "a" + std::to_string(i), 1000 - i);
  for (int i = 0; i < 5; ++i) rec(200 + i, 30 + i, 40 + i, "b" + std::to_string(i), 2000 - i);
  for (int i = 0; i < 12; ++i) rec(300 + i, 50 + i, 60 + i, "c" + std::to_string(i), 3000 - i);
  b.u8(3);  // current index of the ring
  fx.deliver(b, 0x171);
  const auto& r = fx.aqua.ui.rankings;
  REQUIRE(r.size() == 22);
  CHECK(r[0].key == 100);  // record +4
  CHECK(r[0].v04 == 1000); // score
  CHECK(r[0].v20 == 10);   // +8 for the first list
  CHECK(r[0].name == "a0");
  CHECK(r[0].name2 == "ownera0");
  CHECK(r[5].key == 200);
  CHECK(r[5].v20 == 40);   // for the second list
  // The ring of 12, newest first from current_index - 1 = 2: 2, 1, 0, 11, 10, ..., 3.
  CHECK(r[10].key == 302);
  CHECK(r[12].key == 300);
  CHECK(r[13].key == 311);
  CHECK(r[21].key == 303);
}

TEST_CASE("protocol.aqua.view_recommend_favourites", "[protocol]") {
  Fixture fx;
  fx.aqua.ui.pending = 100;
  fx.aqua.ui.waiting = true;
  fx.g.player.aqua_fish[7].fish_id = 33;  // overwritten by the visit
  Bytes b;
  b.u8(1).u32(77).i32(0xE0009).u32(4).u32(2);
  b.u32(5).f32(40.0f).f32(0.9f);
  b.u32(6).f32(12.0f).f32(-1.0f);
  fx.deliver(b, 0x173);  // AquaViewReply
  CHECK(fx.aqua.ui.viewed_key == 77);
  CHECK(fx.aqua.ui.tank_item == 0xE0009);
  CHECK(fx.aqua.ui.recommend == 4);
  CHECK(fx.aqua.ui.pending == 0);
  CHECK_FALSE(fx.aqua.ui.waiting);
  CHECK(fx.g.player.aqua_fish_capacity == 40);
  CHECK(fx.g.player.aqua_fish[0].fish_id == 5);
  CHECK(fx.g.player.aqua_fish[1].length_cm == 12.0f);
  CHECK(fx.g.player.aqua_fish[7].fish_id == -1);
  CHECK(fx.aqua.fish_stats[1].freshness == -1.0f);
  CHECK(fx.aqua.events.back().call == AquaUiCall::kViewEnter);
  fx.deliver(Bytes{}.u8(2).u32(0).i32(0).u32(0).u32(0), 0x173);
  CHECK(fx.app.box_shown(0x62));  // "Aquarium can not be found..."

  fx.deliver(Bytes{}.u8(1), 0x175);  // AquaRecommendReply
  CHECK(fx.aqua.events.back().call == AquaUiCall::kRecommendDone);

  // A batch delete of two favourites: two replies, the second refreshes the list.
  fx.aqua.ui.pending = 2;
  fx.aqua.ui.waiting = true;
  fx.deliver(Bytes{}.u8(1), 0x177);
  CHECK(fx.aqua.ui.pending == 1);
  CHECK(fx.aqua.ui.waiting);
  fx.deliver(Bytes{}.u8(1), 0x177);
  CHECK(fx.aqua.ui.pending == 0);
  CHECK_FALSE(fx.aqua.ui.waiting);
  CHECK(fx.aqua.events.back().call == AquaUiCall::kFavouritesRefresh);

  Bytes fav;
  fav.u32(1).u32(901).u32(55).i32(3).i32(4).str8("Reef").str8("Kim").i32(12);
  fx.deliver(fav, 0x178);  // FavoriteAquaListNotify
  REQUIRE(fx.aqua.favourites.size() == 1);
  CHECK(fx.aqua.favourites[0].key == 55);
  CHECK(fx.aqua.favourites[0].v04 == 12);
  CHECK(fx.aqua.favourites[0].name2 == "Kim");
}

TEST_CASE("protocol.aqua.request_layouts", "[protocol]") {
  Fixture fx;
  fx.aqua.my_aquariums.push_back({5, 0xE0009, "Basic", "", 0, 0});
  fx.aqua.ui.feed = {2, 0, 1};
  REQUIRE(aqua_confirm_feed(fx.net, fx.aqua) == SendResult::kSent);
  CHECK(fx.aqua.ui.waiting);
  CHECK(fx.sent() == expected_frame(0x16A, Bytes{}.i32(0x100001).u32(2).i32(0x100004).u32(0).i32(0x100007).u32(1).u32(5)));
  fx.aqua.ui.viewed_key = 77;
  REQUIRE(aqua_confirm_add_favourite(fx.net, fx.aqua) == SendResult::kSent);
  CHECK(fx.aqua.ui.pending == 100);
  CHECK(fx.sent() == expected_frame(0x176, Bytes{}.u32(1).u32(77)));
  REQUIRE(aqua_confirm_replace_water(fx.net, fx.aqua) == SendResult::kSent);
  CHECK(fx.sent() == expected_frame(0x16C, Bytes{}.u32(5)));
  REQUIRE(send_aqua_view(fx.net, 77) == SendResult::kSent);
  CHECK(fx.sent() == expected_frame(0x172, Bytes{}.u32(77).str8("").str8("")));
  REQUIRE(send_aqua_ranking_list(fx.net) == SendResult::kSent);
  CHECK(fx.sent() == expected_frame(0x170, Bytes{}));
}

// The client side of feeding: the server's status reply decides each fish's freshness; a fish
// at freshness <= 0 is loaded dead and floats belly up at the water line
// instead of swimming; FeedReply only stores the food value (read by no fish code).
TEST_CASE("protocol.aqua.feed_and_status_drive_the_fish", "[protocol]") {
  Fixture fx;
  fx.aqua.my_aquariums.push_back({5, 0xE0009, "Basic", "", 0, 0});
  Bytes b;
  b.u8(1).u32(2);
  fish_record(b, 1, 0, 20.0f, kJune1st2007Noon, 1, 0, 0.6f, 1.0f);
  fish_record(b, 2, 1, 20.0f, kJune1st2007Noon, 1, 1, 0.0f, 0.0f);
  b.f32(0.0f);
  fx.deliver(b, 0x167);
  fx.deliver(Bytes{}.u8(1).u32(1).u8(1).f32(9.0f), 0x16B);  // food for the dead one: no revival
  CHECK(fx.aqua.fish_stats[1].food == 9.0f);

  data::FishTable table;
  for (int id = 0; id < 2; ++id) {
    data::FishRecord r;
    r.id = static_cast<std::uint16_t>(id);
    r.s5115 = "C";
    r.s5116 = "E";
    r.f5117 = std::bit_cast<std::uint32_t>(0.1f);
    r.f5118 = std::bit_cast<std::uint32_t>(0.3f);
    r.f5119 = std::bit_cast<std::uint32_t>(0.5f);
    r.mesh = id == 0 ? "F000100_H.i3d" : "F000300_H.i3d";
    table.records.push_back(r);
  }
  bool any_dead = false;
  const auto list = aquarium_fish_list(fx.g.player, fx.aqua, table, std::nullopt, &any_dead);
  REQUIRE(list.size() == 2);
  CHECK(list[0].model_file == "F000100_A.i3d");
  CHECK_FALSE(list[0].spec.dead);
  CHECK(list[1].spec.dead);
  CHECK(any_dead);
  CHECK(list[0].spec.speeds[1] == 0.3f);

  aqua::AquTankFields f;
  f.size_x = 1.0f;
  f.size_z = 0.4f;
  f.size_y = 0.2f;
  f.fish_y_min = 0.01f;
  f.fish_y_max = 0.18f;
  f.wall_count = 4;
  f.grid_w = f.grid_h = 2;
  f.grid_count = 4;
  f.floor_heights = {0.04f, 0.04f, 0.04f, 0.04f};
  aqua::AquaTank tank;
  REQUIRE(tank.init(f));
  MsvcRand rng(1);
  std::uint32_t ms = 5000;
  aqua::AquaEnv env{&tank, &rng, [&] { return ms; }, [](int, const std::string&) {}};
  aqua::AquaFishMng mng;
  for (const auto& af : list) {
    aqua::AquaFish::Spec s = af.spec;
    s.box_min = {-0.13f, -0.13f, -0.53f};
    s.box_max = {0.13f, 0.14f, 0.46f};
    mng.add_fish(s, env);
  }
  const aqua::Vec3 alive0 = mng.fish(0).pose.translation();
  for (int i = 0; i < 120; ++i) {
    ms += 50;
    mng.update(0.05f, env);
  }
  // The live fish swims; the dead one floats at the water line within the band.
  const aqua::Vec3 alive1 = mng.fish(0).pose.translation();
  CHECK(aqua::distance(alive0, alive1) > 0.01f);
  const float y = mng.fish(1).pose.translation().y;
  CHECK(y <= tank.fish_y_max() + 1e-4f);
  CHECK(y >= tank.fish_y_max() - 0.02f);
  CHECK(mng.fish(1).pose.up().y < 0.0f);  // belly up
}
