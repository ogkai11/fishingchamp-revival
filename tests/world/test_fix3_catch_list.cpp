// FIX3: the session's catch list (FLItemManager, fl_network/handlers/catch_list.h) between
// the REAL client handlers and the world service, on the real tables and maps:
//   world.fix3_catch_list three catches add {fish, keep-net slot} in catch order
//                           selling one keep-net fish removes its entry ItemSellReply
//                           SellAllFishReply 1 clears the list
//                           a catch after that starts it again; a CheckOut-free ZoneExit to the
//                           character select clears it.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

#include "fishing_test_support.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/catch_list.h"
#include "fl_network/handlers/fishing_handlers.h"
#include "fl_network/handlers/item_handlers.h"
#include "headless_client.h"
#include "world/world_service.h"

namespace fs = std::filesystem;
namespace msg = fc::net::msg;
using fc::test::HeadlessClient;
using fc::test::real_data;
using fc::test::real_vfs;
using fc::world::WorldConfig;
using fc::world::WorldService;

namespace {

fs::path temp_profile(const std::string& name) {
  const fs::path dir = fs::temp_directory_path() / "fc_world_tests" / ("fix3_" + name);
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  return dir;
}

WorldConfig real_config(const fs::path& dir) {
  WorldConfig cfg;
  cfg.save_file = dir / "profile.json";
  cfg.now = [] { return static_cast<std::time_t>(1180699200); };
  cfg.data = &real_data();
  cfg.seats = fc::world::flm_seat_source(real_vfs());
  cfg.rules.fixed_time = true;
  cfg.rules.fixed_hour = 12;
  cfg.rules.fixed_minute = 0;
  cfg.seed = 11;
  return cfg;
}

void enter_world(HeadlessClient& c, const std::string& name) {
  REQUIRE(c.connect_login());
  c.frame(3);
  REQUIRE(c.click_slot(0));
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

// One catch from the seat (already taken): ready, cast, bite, strike, won fight.
void catch_one(HeadlessClient& c, WorldService& w, int seat) {
  REQUIRE(fc::net::send_fishing_ready(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  const auto& seats = w.fishing().seats_of(w.state_json()["session"]["map_index"].get<int>());
  REQUIRE(seats.has_value());
  const auto& si = (*seats)[static_cast<std::size_t>(seat)];
  const int bites = c.g_.fishing.bite_count;
  REQUIRE(fc::net::send_throw_cork(c.net_, si.x + 4.0f, si.z + 4.0f, 2.4f) == fc::net::SendResult::kSent);
  c.frame(1);
  for (int f = 0; f < 60 * 30 && c.g_.fishing.bite_count == bites; ++f) c.frame(1);
  REQUIRE(c.g_.fishing.bite_count == bites + 1);
  REQUIRE(fc::net::send_strike(c.net_, c.g_, true) == fc::net::SendResult::kSent);
  c.frame(1);
  const int caught = c.g_.fishing.caught_count;
  REQUIRE(fc::net::send_fighting_finish(c.net_, c.g_, true, static_cast<std::uint32_t>(c.g_.fishing.fish_id), 100.0f) ==
          fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(c.g_.fishing.caught_count == caught + 1);
  REQUIRE(c.g_.fishing.finish_status == 1);
}

}  // namespace

TEST_CASE("world.fix3_catch_list", "[world][assets]") {
  const fs::path dir = temp_profile("catch_list");
  WorldService w(real_config(dir));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  enter_world(c, "Viewer");
  REQUIRE(fc::net::catch_list_count(c.g_) == 0);
  REQUIRE(fc::net::send_take_chair(c.net_, 0) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(c.g_.fishing.seated);

  for (int i = 0; i < 3; ++i) catch_one(c, w, 0);
  // per catch: {FightingFinishReply}, in catch order (the viewer draws the
  // last one on top).
  REQUIRE(fc::net::catch_list_count(c.g_) == 3);
  for (int i = 0; i < 3; ++i) {
    const fc::net::CatchEntry e = fc::net::catch_list_at(c.g_, i);
    INFO("entry " << i);
    CHECK(e.slot == i);
    CHECK(e.fish_id == c.g_.player.keep_net[static_cast<std::size_t>(i)].fish_id);
    CHECK(e.fish_id >= 0);
  }
  CHECK(fc::net::catch_list_at(c.g_, -1).fish_id == 0);  // {0, 0}

  // ItemSellReply 1 for keep-net slot 1: the middle entry goes, the rest moves down.
  const auto& kn = w.active_inventory()->keep_net();
  REQUIRE(kn[1].has_value());
  const std::int32_t fish0 = c.g_.player.keep_net[0].fish_id, fish2 = c.g_.player.keep_net[2].fish_id;
  REQUIRE(fc::net::send_item_sell(c.net_, 3, 1, static_cast<std::int32_t>(kn[1]->uid), 1) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(c.g_.player.keep_net[1].fish_id == -1);
  REQUIRE(fc::net::catch_list_count(c.g_) == 2);
  CHECK(fc::net::catch_list_at(c.g_, 0).slot == 0);
  CHECK(fc::net::catch_list_at(c.g_, 0).fish_id == fish0);
  CHECK(fc::net::catch_list_at(c.g_, 1).slot == 2);
  CHECK(fc::net::catch_list_at(c.g_, 1).fish_id == fish2);

  // SellAllFishReply 1: the list is empty; the next catch starts it again.
  REQUIRE(fc::net::send_sell_all_fish(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(fc::net::catch_list_count(c.g_) == 0);
  catch_one(c, w, 0);
  REQUIRE(fc::net::catch_list_count(c.g_) == 1);
  CHECK(fc::net::catch_list_at(c.g_, 0).fish_id == c.g_.player.keep_net[static_cast<std::size_t>(fc::net::catch_list_at(c.g_, 0).slot)].fish_id);

  // ZoneExitReply 1 with return state 4 (the system menu's CHARACTER-SELECT).
  REQUIRE(fc::net::send_rise_chair(c.net_) == fc::net::SendResult::kSent);
  c.frame(2);
  c.set_return_state(4);
  msg::ZoneExitReq zx;
  REQUIRE(fc::net::send_zone_exit_req(c.net_, zx) == fc::net::SendResult::kSent);
  c.frame(3);
  CHECK(c.state_ == 4);
  CHECK(fc::net::catch_list_count(c.g_) == 0);
}
