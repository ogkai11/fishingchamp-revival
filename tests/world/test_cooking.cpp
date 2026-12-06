// L3 rules without the install (ctest -L world): the rules JSON, the cooking gauge port and its
// timings against the server's minimum times, the temporary-inventory routing, the services
// against a synthetic map and recording host, and the client handlers on hand-made frames.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "fl_network/generated/messages.h"
#include "fl_network/handlers/cook_handlers.h"
#include "fl_network/handlers/register.h"
#include "fl_network/link.h"
#include "fl_network/message.h"
#include "fl_network/net_clock.h"
#include "fl_network/stream.h"
#include "world/bait_collection.h"
#include "world/cooking.h"
#include "world/inventory.h"
#include "world/rules.h"

namespace msg = fc::net::msg;
using Catch::Approx;
using fc::world::CookMap;

namespace {

// Records what a service sends (round-tripped through the codec like the client would see it).
struct Recorder {
  std::vector<std::unique_ptr<fc::net::Message>> sent;
  fc::world::CharacterRecord ch;
  std::array<float, 2> pos{0, 0};
  std::string blocked;
  std::uint32_t uid = 100;
  int saves = 0;
  fc::world::CookHost host() {
    fc::world::CookHost h;
    h.character = [this] { return &ch; };
    h.send = [this](const fc::net::Message& m) {
      std::vector<std::uint8_t> frame;
      REQUIRE(fc::net::encode_frame(m, frame));
      auto copy = m.create();
      fc::net::StreamReader r(std::span<const std::uint8_t>(frame.data() + 4, frame.size() - 4));
      REQUIRE(copy->deserialize(r));
      REQUIRE(r.remaining() == 0);
      sent.push_back(std::move(copy));
    };
    h.save = [this] { ++saves; };
    h.position = [this] { return pos; };
    h.blocked = [this] { return blocked; };
    h.next_uid = [this] { return uid++; };
    return h;  // no ITEM table: rewards keep the bare key
  }
  template <class T>
  const T* last() const {
    for (auto it = sent.rbegin(); it != sent.rend(); ++it) {
      if (auto* p = dynamic_cast<const T*>(it->get())) return p;
    }
    return nullptr;
  }
};

// A 10 x 10 map: bait spot box x 2..4, z 2..4; cooking area 401 on tiles (6..7, 6..7), 400 at (8, 8).
CookMap synthetic_map() {
  CookMap m;
  m.map = 0;
  m.has_bait_spot = true;
  m.bait_object = 1;
  m.bait_model = "Bait_collection_01.i3d";
  m.bait_min = {2.0f, 0.0f, 2.0f};
  m.bait_max = {4.0f, 1.0f, 4.0f};
  m.grid_x = m.grid_z = 10;
  m.tile_attribute.assign(100, 0);
  for (int z = 6; z <= 7; ++z)
    for (int x = 6; x <= 7; ++x) m.tile_attribute[static_cast<std::size_t>(z * 10 + x)] = 401;
  m.tile_attribute[88] = 400;
  return m;
}

}  // namespace

TEST_CASE("world.cooking_rules_json", "[world]") {
  const auto& r = fc::world::default_rules().cooking;
  CHECK(r.bait.enabled);
  CHECK(r.bait.min_seconds == 12.0);
  CHECK_FALSE(r.bait.found.empty());
  CHECK_FALSE(r.bait.special.empty());
  CHECK(r.bait.special.front().key == 0x0A001Bu);  // Platycodon
  CHECK(r.cook.dishes == std::vector<std::uint32_t>{0x110001, 0x110002, 0x110003, 0x110004});
  CHECK(r.cook.dish_count[0] == 0);
  fc::world::CookingRules out;
  std::string err;
  CHECK_FALSE(fc::world::parse_cooking_rules(nlohmann::json::parse(R"({"bait": {"result_weights": [0, 1, 0], "found": []}})"),
                                             out, err));
  CHECK_FALSE(err.empty());
  CHECK_FALSE(fc::world::parse_cooking_rules(nlohmann::json::parse(R"({"cook": {"dishes": []}})"), out, err));
  CHECK(fc::world::parse_cooking_rules(nlohmann::json::parse(R"({"cook": {"dishes": ["110003"], "dish_count": [0, 3, 4]}})"),
                                       out, err));
  CHECK(out.cook.dishes == std::vector<std::uint32_t>{0x110003});
  CHECK(out.cook.dish_count[2] == 4);
}

TEST_CASE("world.cooking_gauge_timing", "[world]") {
  // at 60 frames/s: 65 after 8.42 s, 95..99 after 13.28..15.18 s, 100 after 15.75 s.
  const float dt = 1.0f / 60.0f;
  const double t65 = fc::net::cooking_gauge_seconds(0x41, dt);
  const double t95 = fc::net::cooking_gauge_seconds(95, dt);
  const double t99 = fc::net::cooking_gauge_seconds(99, dt);
  const double t100 = fc::net::cooking_gauge_seconds(100, dt);
  CHECK(t65 == Approx(8.42).margin(0.05));
  CHECK(t95 == Approx(13.28).margin(0.05));
  CHECK(t99 == Approx(15.18).margin(0.05));
  CHECK(t100 == Approx(15.75).margin(0.05));
  // At 30 frames/s it takes a little longer (each step waits one whole frame past the interval).
  CHECK(fc::net::cooking_gauge_seconds(0x41, 1.0f / 30.0f) >= t65);
  // The server's minimum times (A-L3-09) stay below what an honest client needs.
  const auto& m = fc::world::default_rules().cooking.cook.min_seconds;
  CHECK(m[0] < t65);
  CHECK(m[1] < t95);
  CHECK(m[2] < t100);
  // The bait animation (A-L3-03): BC001 + 4 x BC002 = 380 frames at 30/s.
  CHECK(fc::world::default_rules().cooking.bait.min_seconds < 380.0 / 30.0);

  fc::net::CookingGauge g;
  g.start(1, 7);  // rand() % 5 = 2 -> 97
  CHECK(g.target() == 97);
  CHECK(g.finish_sound() == 0x1A);
  int finishes = 0, closes = 0;
  for (int i = 0; i < 60 * 20; ++i) {
    const auto s = g.update(dt);
    finishes += s == fc::net::CookingGauge::Step::kFinish ? 1 : 0;
    closes += s == fc::net::CookingGauge::Step::kClose ? 1 : 0;
  }
  CHECK(finishes == 1);
  CHECK(closes == 1);
  CHECK_FALSE(g.active());
  CHECK(g.value() == 97);
  g.start(0, 0);
  CHECK(g.target() == 0x41);
  CHECK(g.finish_sound() == 0x1C);
  g.start(2, 0);
  CHECK(g.finish_sound() == 0x1B);
  CHECK(fc::net::CookingGauge::cooking_sound(0) == 0x17);
  CHECK(fc::net::CookingGauge::cooking_sound(3) == 0x19);
}

TEST_CASE("world.cooking_temp_inventory", "[world]") {
  // category < 8 -> bag 1, < 0x0E -> bag 2, 0x11 -> bag 4.
  CHECK(fc::world::temp_take_container(2) == fc::world::kBag1);
  CHECK(fc::world::temp_take_container(10) == fc::world::kBag2);
  CHECK(fc::world::temp_take_container(0x11) == fc::world::kBag4);
  CHECK(fc::world::temp_take_container(0x10) == 0);
  fc::world::Inventory inv;
  REQUIRE(inv.at(fc::world::kTempInven, 0) != nullptr);
  CHECK(inv.at(fc::world::kTempInven, 1) == nullptr);
  fc::world::ItemInstance it;
  it.uid = 9;
  it.key = 0x0A001B;
  it.count = 2;
  inv.temp() = it;
  CHECK(inv.all_items().empty());  // never in ItemListNotify
  const auto back = fc::world::Inventory::from_json(inv.to_json());
  REQUIRE(back.temp().has_value());
  CHECK(back.temp()->key == 0x0A001Bu);
  CHECK(back.temp()->count == 2);
}

TEST_CASE("world.cooking_map_rules", "[world]") {
  const CookMap m = synthetic_map();
  CHECK(m.in_bait_spot(3.0f, 3.0f));
  CHECK(m.in_bait_spot(2.0f, 4.0f));  // on the edge (accepts -0.0001)
  CHECK_FALSE(m.in_bait_spot(4.3f, 3.0f));
  CHECK(m.in_bait_spot(4.3f, 3.0f, 0.5f));
  CHECK(m.in_cooking_area(6.5f, 7.9f));
  CHECK_FALSE(m.in_cooking_area(8.5f, 8.5f));  // 400: the cooker itself
  CHECK_FALSE(m.in_cooking_area(1.0f, 1.0f));
  CHECK(m.attribute_at(-1.0f, 2.0f) == -1);
  const auto pts = m.cooking_area_points();
  REQUIRE(pts.size() == 1);
  CHECK(pts[0][2] == 401.0f);
}

TEST_CASE("world.bait_collection_service", "[world]") {
  const auto& rules = fc::world::default_rules().cooking.bait;
  Recorder rec;
  fc::world::BaitCollectionService s(rules, rec.host(), 3);
  s.enter_zone(0, 1001, synthetic_map());
  rec.pos = {9.0f, 9.0f};
  msg::CollectBaitStartReq start;
  start.f0 = 1234;
  s.on_start(start);
  CHECK(rec.sent.empty());  // outside: no answer
  rec.pos = {3.0f, 3.0f};
  s.on_start(start);
  const auto* n = rec.last<msg::CollectBaitStartNotify>();
  REQUIRE(n != nullptr);
  CHECK(n->f0 == 1001);
  const std::uint32_t key = static_cast<std::uint32_t>(n->f1);
  CHECK(s.busy());
  // Results over many honest collections follow the weights; every reward lands in the temp slot.
  int results[3] = {0, 0, 0};
  for (int i = 0; i < 400; ++i) {
    if (i > 0) {
      rec.ch.inventory.temp().reset();
      s.on_start(start);
    }
    const auto* sn = rec.last<msg::CollectBaitStartNotify>();
    s.tick(rules.min_seconds + 0.1);
    msg::CollectBaitFinishReq fin;
    fin.f0 = static_cast<std::int32_t>(1234u ^ static_cast<std::uint32_t>(sn->f1));
    s.on_finish(fin);
    const auto* fn = rec.last<msg::CollectBaitFinishNotify>();
    REQUIRE(fn != nullptr);
    ++results[fn->f0];
    if (fn->f0 != 0) {
      REQUIRE(rec.ch.inventory.temp().has_value());
      const auto* reply = rec.last<msg::CollectBaitFinishReply>();
      CHECK(static_cast<std::uint32_t>(reply->at_08) == rec.ch.inventory.temp()->key);
      CHECK(reply->at_20 == 8);
      CHECK(reply->at_21 == 0);
      CHECK(reply->has_extra == 0);  // A-W1-05: the tail is never sent
    }
  }
  (void)key;
  CHECK(results[0] > 60);
  CHECK(results[1] > 180);
  CHECK(results[2] > 25);
  // Too early -> result 0.
  rec.ch.inventory.temp().reset();
  s.on_start(start);
  const auto* sn = rec.last<msg::CollectBaitStartNotify>();
  s.tick(1.0);
  msg::CollectBaitFinishReq fin;
  fin.f0 = static_cast<std::int32_t>(1234u ^ static_cast<std::uint32_t>(sn->f1));
  s.on_finish(fin);
  CHECK(rec.last<msg::CollectBaitFinishNotify>()->f0 == 0);
  CHECK(s.last_refusal().find("too early") != std::string::npos);
  // Abandoned after max_seconds.
  s.on_start(start);
  CHECK(s.busy());
  s.tick(rules.max_seconds + 1);
  CHECK_FALSE(s.busy());
}

TEST_CASE("world.cooking_service", "[world]") {
  const auto& rules = fc::world::default_rules().cooking.cook;
  Recorder rec;
  rec.ch.has_inventory = true;
  fc::world::FishInstance f;
  f.uid = 50;
  f.fish_id = 13;
  f.length_cm = 31.5f;
  rec.ch.inventory.keep_net()[4] = f;
  fc::world::CookingService s(rules, rec.host(), 4);
  s.enter_zone(0, 1001, synthetic_map());
  msg::StartCookingReq req;
  req.f1 = 13;
  req.f2 = 3;
  req.f3 = 4;
  rec.pos = {3.0f, 3.0f};  // not a cooking area
  s.on_start(req);
  CHECK(rec.last<msg::StartCookingReply>()->status == 0);
  CHECK(rec.ch.inventory.keep_net()[4].has_value());
  rec.pos = {6.5f, 6.5f};
  req.f1 = 14;  // another fish
  s.on_start(req);
  CHECK(rec.last<msg::StartCookingReply>()->status == 0);
  req.f1 = 13;
  s.set_kind_override(1);
  s.on_start(req);
  const auto* r = rec.last<msg::StartCookingReply>();
  REQUIRE(r->status == 1);
  CHECK(r->at_05 == 1);
  CHECK(rec.last<msg::StartCookingNotify>()->f0 == 1001);
  CHECK_FALSE(rec.ch.inventory.keep_net()[4].has_value());  // used at the start
  s.tick(rules.min_seconds[1] + 0.01);
  msg::FinishCookingReq fin;
  fin.f0 = static_cast<std::int32_t>(13u ^ r->at_08);
  s.on_finish(fin);
  const auto* fn = rec.last<msg::FinishCookingNotify>();
  REQUIRE(fn != nullptr);
  CHECK(fn->f0 == 1);
  CHECK(fn->f1 == 1001);
  REQUIRE(rec.ch.inventory.temp().has_value());
  CHECK(rec.ch.inventory.temp()->key == fc::world::dish_of_fish(rules, 13));  // 13 % 4 = 1 -> 110002
  CHECK(rec.ch.inventory.temp()->key == 0x110002u);
  CHECK(rec.ch.inventory.temp()->count == 1);
  CHECK(rec.saves >= 2);
}

TEST_CASE("world.cooking_client_handlers", "[world]") {
  // The six ported handlers on frames from an in-process link (no world).
  fc::net::FakeClock clock;
  fc::net::NetClient net(clock);
  fc::net::register_client_packets(net.packets());
  fc::net::GameGlobals g;
  struct App final : fc::net::ClientApp {
    int state() const override { return 7; }
    void set_state(int) override {}
    void state_tick() override {}
    int return_state() const override { return 0; }
    void set_login_expected(bool) override {}
    void set_game_expected(bool) override {}
    void start_clock(int, int) override {}
    void ui_broadcast(std::uint32_t m, int, int, int) override { ui.push_back(m); }
    bool connect_login() override { return true; }
    bool connect_game(const std::string&, std::uint32_t) override { return true; }
    bool cook_event(fc::net::CookEvent ev, std::int32_t id, std::int32_t) override {
      events.push_back(ev);
      return id == 2000;  // one other avatar exists
    }
    std::vector<std::uint32_t> ui;
    std::vector<fc::net::CookEvent> events;
  } app;
  fc::net::register_cook_handlers(net, g, app);
  fc::net::Link link("game");
  net.game().attach(&link.client());
  link.connect();
  g.my_object_id = 1001;
  auto push = [&](const fc::net::Message& m) {
    std::vector<std::uint8_t> frame;
    REQUIRE(fc::net::encode_frame(m, frame));
    REQUIRE(link.server().send(frame));
    net.pump();
  };
  msg::CollectBaitStartNotify sn;
  sn.f0 = 1001;
  sn.f1 = 0x1234;
  push(sn);
  CHECK(g.cook.bait_key == 0x1234u);
  CHECK(g.cook.bait_state == 1);
  sn.f0 = 3000;  // nobody: logged "Character Not Found.. Bait Start Fail!!"
  push(sn);
  CHECK(g.cook.bait_starts == 1);
  msg::CollectBaitFinishNotify fn;
  fn.f0 = 2;
  fn.f1 = 1001;
  push(fn);
  CHECK(g.cook.bait_result == 2);
  msg::CollectBaitFinishReply rep;
  rep.at_04 = 77;
  rep.at_08 = 0x0A001D;
  rep.at_0c = 1;
  rep.at_20 = 8;
  rep.at_21 = 0;
  push(rep);
  CHECK(g.cook.temp.valid);
  CHECK(g.cook.temp.item.serial == 77);
  CHECK(g.cook.temp.item.item_key == 0x0A001D);
  CHECK(g.cook.item_unprocessed == 1);
  CHECK(app.ui.back() == 0x2082104u);
  CHECK(fc::net::bait_start_gate(g) == 0x1C);
  CHECK(fc::net::cooking_start_gate(g, true, false) == fc::net::CookGate::kPending);
  CHECK(fc::net::cooking_start_gate(g, false, false) == fc::net::CookGate::kNotHere);
  // StartCookingReply 1 clears the selected keep-net slot.
  g.player.keep_net[3].fish_id = 21;
  g.cook.cook_slot = 3;
  msg::StartCookingReply cr;
  cr.status = 1;
  cr.at_05 = 2;
  cr.at_08 = 0xABCD;
  push(cr);
  CHECK(g.cook.cook_kind == 2);
  CHECK(g.cook.cook_key == 0xABCDu);
  CHECK(g.player.keep_net[3].fish_id == -1);
  msg::FinishCookingNotify fc_;
  fc_.f0 = 1;
  fc_.f1 = 1001;
  push(fc_);
  CHECK(g.cook.cook_kind == 1);
  CHECK(g.cook.cook_finished == 1);
  fc_.f0 = 9;  // outside 0..2: stays
  push(fc_);
  CHECK(g.cook.cook_kind == 1);
  msg::StartCookingNotify on;
  on.f0 = 2000;  // the other avatar
  push(on);
  CHECK(app.events.back() == fc::net::CookEvent::kCookStart);
  CHECK(net.game().stats().frames_bad_body == 0);
}
