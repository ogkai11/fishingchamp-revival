// L6 without the game folder (label world): the ported FLOtherAvatar handlers fed with real
// frames over a link, the presence encoder (AddPC / PCState / the late-join snapshot) and the
// "bots" rules.
#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "presence_test_support.h"
#include "fl_network/generated/messages.h"
#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/presence_handlers.h"
#include "fl_network/handlers/register.h"
#include "fl_network/link.h"
#include "fl_network/net_clock.h"
#include "fl_network/send_message.h"
#include "world/presence.h"
#include "world/rules.h"

namespace msg = fc::net::msg;
using fc::net::OtherFsm;

namespace {

class FakeApp final : public fc::net::ClientApp {
 public:
  int state() const override { return 7; }
  void set_state(int) override {}
  void state_tick() override {}
  int return_state() const override { return 0; }
  void set_login_expected(bool) override {}
  void set_game_expected(bool) override {}
  void start_clock(int, int) override {}
  void ui_broadcast(std::uint32_t m, int a, int, int) override { ui.emplace_back(m, a); }
  bool connect_login() override { return true; }
  bool connect_game(const std::string&, std::uint32_t) override { return true; }
  std::optional<fc::net::FishInfo> fish_info(std::uint32_t id) override {
    if (id != 5) return std::nullopt;
    fc::net::FishInfo f;
    f.name = "Carp";
    return f;
  }
  std::string string_data(int id) override { return id == 0x40 ? "caught a" : ""; }
  std::vector<std::pair<std::uint32_t, int>> ui;
};

struct Rig {
  fc::net::FakeClock clock;
  fc::net::Link link{"game", clock};
  fc::net::NetClient net{clock};
  fc::net::GameGlobals g;
  FakeApp app;
  fc::net::OtherAvatars others;
  Rig() {
    fc::net::register_client_packets(net.packets());
    fc::net::register_presence_handlers(net, g, app, others);
    net.game().attach(&link.client());
    link.connect();
    g.my_object_id = 1001;
    others.chair_lookup = [](int seat) -> std::optional<fc::net::ChairPose> {
      if (seat == 3) return fc::net::ChairPose{{30.0f, 0.1f, 40.0f}, 0};
      return std::nullopt;
    };
  }
  void push(const fc::net::Message& m) {
    std::vector<std::uint8_t> f;
    REQUIRE(fc::net::encode_frame(m, f));
    REQUIRE_FALSE(fc::test::check_frame(f).has_value());
    REQUIRE(link.server().send(f));
    net.pump();
  }
};

}  // namespace

TEST_CASE("world.other_avatar_handlers", "[world]") {
  Rig r;
  msg::AddPCNotify add;
  add.object_id = 5001;
  add.avatar_slot = 2;
  add.name = "Bobber";
  add.f3 = 7;
  add.f4 = 1;
  add.x = 10.0f;
  add.y = 20.0f;  // wire slot 2 = z
  add.z = 0.5f;   // wire slot 3 = height
  add.equipment.push_back({8, 0x080201});
  r.push(add);
  REQUIRE(r.others.list.size() == 1);
  fc::net::OtherAvatar* a = r.others.find(5001);
  REQUIRE(a);
  CHECK(a->kind == 1);
  CHECK(a->name == "Bobber");
  CHECK(a->level == 7);
  CHECK(a->pos.x == 10.0f);
  CHECK(a->pos.y == 0.5f);
  CHECK(a->pos.z == 20.0f);
  CHECK(a->equipment[8] == 0x080201);
  CHECK(a->default_hair);
  CHECK(a->fsm == OtherFsm::kStand);
  r.push(add);  // the same id again: ignored
  CHECK(r.others.list.size() == 1);

  msg::MoveNotify mv;
  mv.object_id = 5001;
  mv.x1 = 10.0f, mv.y1 = 20.0f, mv.z1 = 0.5f;
  mv.x2 = 30.0f, mv.y2 = 40.0f, mv.z2 = 0.1f;
  mv.mode = 1;
  r.push(mv);
  CHECK(a->fsm == OtherFsm::kWalk);
  CHECK(a->target.x == 30.0f);
  CHECK(a->target.z == 40.0f);
  CHECK(a->target.y == 0.1f);
  CHECK_FALSE(a->run);
  CHECK(a->animation == 1);

  msg::TakeChairNotify tc;
  tc.object_id = 5001;
  tc.seat = 3;
  r.push(tc);
  msg::MoveCompleteNotify mc;
  mc.object_id = 5001;
  mc.x = 30.0f, mc.y = 40.0f, mc.z = 0.1f;
  r.push(mc);
  msg::FishingReadyNotify rd;
  rd.object_id = 5001;
  r.push(rd);
  CHECK(a->seat == 3);
  CHECK(a->fsm == OtherFsm::kSeated);
  CHECK(a->pos.x == 30.0f);
  CHECK(a->pos.z == 40.0f);

  msg::ThrowCorkNotify tk;
  tk.object_id = 5001;
  tk.x = 33.0f;
  tk.z = 50.0f;
  r.push(tk);
  msg::FightingMotionTrade mo;
  mo.object_id = 5001;
  mo.motion = 9;
  r.push(mo);
  CHECK(a->cork.x == 33.0f);
  CHECK(a->cork.y == -0.2f);
  CHECK(a->cork.z == 50.0f);
  CHECK(a->fsm == OtherFsm::kCast);
  CHECK(a->animation == 9);

  msg::BiteFishNotify bt;
  bt.object_id = 5001;
  bt.fish_id = 5;
  bt.size_factor_f32 = 42.5f;
  r.push(bt);
  CHECK(a->fsm == OtherFsm::kBite);
  CHECK(a->fish_id == 5);
  CHECK(a->fish_size == 42.5f);
  CHECK(r.g.fishing.bite_count == 0);  // not the local fisher

  msg::StrikeFishTrade st;
  st.object_id = 5001;
  st.strike_flag = 1;
  r.push(st);
  CHECK(a->animation == 0x12);
  CHECK(a->strike_flag == 1);
  msg::FightingStartTrade fs;
  fs.object_id = 5001;
  fs.f1 = 5;
  r.push(fs);
  CHECK(a->fsm == OtherFsm::kHookSet);
  mo.motion = 0x16;
  r.push(mo);
  CHECK(a->fsm == OtherFsm::kFight);
  msg::FightingFinishNotify ff;
  ff.object_id = 5001;
  ff.flag = 1;
  ff.fish_id = 5;
  r.push(ff);
  CHECK(a->finish_result == 1);
  r.push(rd);
  CHECK(a->fsm == OtherFsm::kSeated);

  msg::FishUpNotify up;
  up.player_name = "Bobber";
  up.fish_id = 5;
  up.length_cm = 99.5f;
  r.push(up);
  REQUIRE(r.others.notices.size() == 1);
  CHECK(r.others.notices[0] == "Bobber caught a 99.50Cm Carp");
  REQUIRE_FALSE(r.app.ui.empty());
  CHECK(r.app.ui.back().first == 0x2082131u);

  msg::RiseChairNotify rc;
  rc.object_id = 5001;
  rc.flag = 3;
  r.push(rc);
  CHECK(a->fsm == OtherFsm::kStand);
  CHECK(r.others.errors.empty());
  rc.flag = 9;  // no chair 9: the original's error line
  r.push(rc);
  REQUIRE(r.others.errors.size() == 1);
  CHECK(r.others.errors[0].find("Couldn't Find Chair in RiseChairResult!") != std::string::npos);

  // Late-join state: PCState 3 = cork, chair, bite with the fish.
  msg::PCStateNotify ps;
  ps.object_id = 5001;
  ps.state = 3;
  ps.f2 = 3;
  ps.x = 31.0f;
  ps.z = 45.0f;
  ps.f5 = 5;
  ps.f6 = 12.0f;
  r.push(ps);
  CHECK(a->fsm == OtherFsm::kBite);
  CHECK(a->seat == 3);
  CHECK(a->cork.x == 31.0f);
  CHECK(a->fish_size == 12.0f);
  ps.state = 9;
  r.push(ps);
  REQUIRE(r.others.errors.size() == 2);
  CHECK(r.others.errors[1].find("No Match Other Character's State in PCStateResult()") != std::string::npos);

  msg::DeleteObjectNotify del;
  del.object_id = 5001;
  r.push(del);
  CHECK(r.others.list.empty());
  r.push(del);
  CHECK(r.others.errors.size() == 3);

  // AddPC with an avatar the client cannot build, and x == 0.
  add.object_id = 5002;
  add.avatar_slot = 9;
  r.push(add);
  CHECK(r.others.find(5002) == nullptr);
  add.avatar_slot = 1;
  add.x = 0.0f;
  r.push(add);
  CHECK(r.others.find(5002) != nullptr);
  CHECK(r.others.errors.back().find("Positon X == 0") != std::string::npos);
}

TEST_CASE("world.presence_snapshot", "[world]") {
  fc::world::Presence p;
  std::vector<std::unique_ptr<fc::net::Message>> to_a, to_b;
  auto sink = [](std::vector<std::unique_ptr<fc::net::Message>>& v) {
    return [&v](const fc::net::Message& m) {
      std::vector<std::uint8_t> f;
      REQUIRE(fc::net::encode_frame(m, f));
      REQUIRE_FALSE(fc::test::check_frame(f).has_value());
      auto c = fc::net::msg::find_message_info(m.get_name())->create();
      fc::net::StreamReader rd(std::span<const std::uint8_t>(f).subspan(4));
      REQUIRE(c->deserialize(rd));
      v.push_back(std::move(c));
    };
  };
  fc::world::PcRecord bot;
  bot.object_id = 50000;
  bot.map = 0;
  bot.bot = true;
  bot.avatar_slot = 3;
  bot.name = "Pike";
  bot.x = 46.2f, bot.z = 78.1f, bot.h = 0.03f;
  bot.equipment = {{8, 0x080301}};
  p.enter(bot, nullptr);
  p.take_chair(50000, 0);
  p.throw_cork(50000, 44.0f, 70.0f);
  p.bite(50000, 22, 31.5f);
  fc::world::PcRecord walker = bot;
  walker.object_id = 50001;
  walker.name = "Finn";
  p.enter(walker, nullptr);
  p.move(50001, {40.0f, 80.0f, 0.1f}, {47.9f, 77.5f, 0.04f}, 1);

  fc::world::PcRecord a;
  a.object_id = 1001;
  a.map = 0;
  a.name = "Me";
  a.x = 47.9f, a.z = 82.8f;
  p.enter(a, sink(to_a));
  // The joiner: each PC, then what it is doing.
  REQUIRE(to_a.size() == 4);
  auto* add0 = dynamic_cast<msg::AddPCNotify*>(to_a[0].get());
  REQUIRE(add0);
  CHECK(add0->object_id == 50000);
  CHECK(add0->avatar_slot == 3);
  CHECK(add0->x == 46.2f);
  CHECK(add0->y == 78.1f);
  CHECK(add0->z == 0.03f);
  CHECK(add0->state == 0);
  REQUIRE(add0->equipment.size() == 1);
  auto* st = dynamic_cast<msg::PCStateNotify*>(to_a[1].get());
  REQUIRE(st);
  CHECK(st->state == 3);  // bite
  CHECK(st->f2 == 0);
  CHECK(st->x == 44.0f);
  CHECK(st->z == 70.0f);
  CHECK(st->f5 == 22);
  CHECK(st->f6 == 31.5f);
  auto* add1 = dynamic_cast<msg::AddPCNotify*>(to_a[2].get());
  REQUIRE(add1);
  CHECK(add1->state == 1);  // walking
  CHECK(add1->f8 == 47.9f);
  auto* mv = dynamic_cast<msg::MoveNotify*>(to_a[3].get());
  REQUIRE(mv);
  CHECK(mv->x2 == 47.9f);
  CHECK(mv->y2 == 77.5f);

  // A second session: learns about everyone; the first learns about it; events go to both
  // sessions but never back to their own PC.
  fc::world::PcRecord b = a;
  b.object_id = 1002;
  b.name = "You";
  to_a.clear();
  p.enter(b, sink(to_b));
  CHECK(to_b.size() == 5);  // bot (AddPC + PCState), walker (AddPC + Move), me (AddPC)
  REQUIRE(to_a.size() == 1);
  CHECK(dynamic_cast<msg::AddPCNotify*>(to_a[0].get())->object_id == 1002);
  to_a.clear();
  to_b.clear();
  p.strike(50000, true);
  p.fight_start(50000);
  p.fight_finish(50000, true, 22, 31.5f);
  p.fish_up(50000, 22, 31.5f);
  CHECK(to_a.size() == 4);
  CHECK(to_b.size() == 4);
  auto* up = dynamic_cast<msg::FishUpNotify*>(to_a.back().get());
  REQUIRE(up);
  CHECK(up->player_name == "Pike");
  to_a.clear();
  p.rise(50000);
  auto* rc = dynamic_cast<msg::RiseChairNotify*>(to_a.back().get());
  REQUIRE(rc);
  CHECK(rc->flag == 0);  // the chair number
  to_a.clear();
  to_b.clear();
  p.move(1001, {1, 2, 3}, {4, 5, 6}, 1);
  CHECK(to_a.empty());
  CHECK(to_b.size() == 1);
  p.leave(1002);
  REQUIRE(to_a.size() == 1);
  CHECK(dynamic_cast<msg::DeleteObjectNotify*>(to_a[0].get())->object_id == 1002);
}

TEST_CASE("world.bot_rules", "[world]") {
  const fc::world::WorldRules& r = fc::world::default_rules();
  CHECK(r.bots.enabled);
  CHECK(r.bots.count[0] > 0);
  CHECK(r.bots.count[10] == 0);  // Tournament: L4
  CHECK(r.bots.walk_speed == 3.191);
  CHECK(r.bots.names.size() >= 8);
  fc::world::WorldRules out;
  std::string err;
  nlohmann::json j = nlohmann::json::parse(fc::world::embedded_rules_text(), nullptr, true, true);
  REQUIRE(fc::world::parse_rules(j.dump(), out, err));
  CHECK(out.bots.count == r.bots.count);
  j["bots"]["avatars"] = {7};
  CHECK_FALSE(fc::world::parse_rules(j.dump(), out, err));
  fc::world::BotRules b;
  CHECK_FALSE(fc::world::parse_bot_rules(nlohmann::json::parse(R"({"count_per_map": [1, 2]})"), b, err));
  CHECK_FALSE(fc::world::parse_bot_rules(nlohmann::json::parse(R"({"think_s": [3, 1]})"), b, err));
  CHECK(fc::world::parse_bot_rules(nlohmann::json::parse(R"({"count_per_map": [1,1,1,1,1,1,1,1,1,1,1], "names": ["A1"]})"), b, err));
  CHECK(b.count[10] == 1);
}
