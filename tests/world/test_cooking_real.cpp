// L3 acceptance (ctest -L world; also label assets: the REAL maps, models and tables).
//
//   world.cooking_maps        every map's bait spot (Bait_collection_01.i3d box) and cooking areas
//   world.cooking_acceptance  a headless session on The Sanctuary: catch a real fish, collect bait
//                             at the real bait spot, cook the fish in a real cooking area, take
//                             both rewards out of the temporary inventory, restart and find them
//                             saved; every frame the world sent decodes cleanly
//   world.cooking_refusals    outside the spot / area, too early, wrong check value, seated,
//                             pending reward, wrong keep-net slot
//   world.cooking_pending_reward  a reward left in the temporary inventory survives a restart
//                             and is offered again at world entry
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "engine/assets/flm.h"
#include "fishing_test_support.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/cook_handlers.h"
#include "fl_network/handlers/fishing_handlers.h"
#include "fl_network/handlers/register.h"
#include "fl_network/stream.h"
#include "headless_client.h"
#include "world/cooking.h"
#include "world/cooking_map.h"
#include "world/rules.h"
#include "world/world_service.h"

namespace fs = std::filesystem;
namespace msg = fc::net::msg;
using fc::test::HeadlessClient;
using fc::test::real_data;
using fc::test::real_vfs;
using fc::world::CookMap;
using fc::world::WorldConfig;
using fc::world::WorldService;

namespace {

constexpr float kDt = 1.0f / 60.0f;  // HeadlessClient::frame: one world tick of 1/60 s
// The client's bait animation before CollectBaitFinishReq: BC001 (20 frames) + 4 x BC002 (90)
// at 30 frames/s = 12.67 s (counter).
constexpr int kBaitFrames = (20 + 4 * 90) * 2 + 1;

fs::path temp_profile(const std::string& name) {
  const fs::path dir = fs::temp_directory_path() / "fc_world_tests" / name;
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  return dir;
}

WorldConfig real_config(const fs::path& dir, std::uint64_t seed = 11) {
  WorldConfig cfg;
  cfg.save_file = dir / "profile.json";
  cfg.now = [] { return static_cast<std::time_t>(1180699200); };
  cfg.data = &real_data();
  cfg.seats = fc::world::flm_seat_source(real_vfs());
  cfg.cook_maps = fc::world::flm_cook_map_source(real_vfs());
  cfg.rules.fixed_time = true;
  cfg.rules.fixed_hour = 12;
  cfg.rules.fixed_minute = 0;
  cfg.seed = seed;
  return cfg;
}

// A headless client with the L3 handlers on top of the W2..W4 ones.
struct CookClient {
  HeadlessClient c;
  CookClient(WorldService& w) : c(w, &real_data()) { fc::net::register_cook_handlers(c.net_, c.g_, c); }
};

void enter_world(HeadlessClient& c, const std::string& name, bool create = true, int slot = 0) {
  REQUIRE(c.connect_login());
  c.frame(3);
  REQUIRE(c.click_slot(slot));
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

// The avatar walked and stopped at (x, z): MoveCompleteReq as the move step sends it
// (+4 x, +8 z, y).
void stop_at(HeadlessClient& c, float x, float z) {
  msg::MoveCompleteReq m;
  m.x = x;
  m.y = z;
  m.z = 0.0f;
  REQUIRE(fc::net::send_move_complete_req(c.net_, m) == fc::net::SendResult::kSent);
  c.frame(1);
}

// Catches one real fish on seat `seat` of the current map and stands up again. Returns its
// keep-net slot.
int catch_fish(HeadlessClient& c, WorldService& w, int seat) {
  REQUIRE(fc::net::send_take_chair(c.net_, seat) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(fc::net::send_fishing_ready(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  const auto& seats = w.fishing().seats_of(w.state_json()["session"]["map_index"].get<int>());
  REQUIRE(seats.has_value());
  const auto& si = (*seats)[static_cast<std::size_t>(seat)];
  const int bites = c.g_.fishing.bite_count;
  REQUIRE(fc::net::send_throw_cork(c.net_, si.x + 4.0f, si.z + 4.0f, 2.4f) == fc::net::SendResult::kSent);
  c.frame(1);
  for (int i = 0; i < 60 * 30 && c.g_.fishing.bite_count == bites; ++i) c.frame(1);
  REQUIRE(c.g_.fishing.bite_count == bites + 1);
  REQUIRE(fc::net::send_strike(c.net_, c.g_, true) == fc::net::SendResult::kSent);
  c.frame(1);
  const int caught = c.g_.fishing.caught_count;
  REQUIRE(fc::net::send_fighting_finish(c.net_, c.g_, true, static_cast<std::uint32_t>(c.g_.fishing.fish_id), 50.0f) ==
          fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(c.g_.fishing.caught_count == caught + 1);
  const int slot = c.g_.fishing.last_catch.slot;
  REQUIRE(fc::net::send_rise_chair(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(w.fishing().seat() < 0);
  return slot;
}

// One bait collection the way the client runs it; returns the result byte.
int collect_once(HeadlessClient& c) {
  REQUIRE(fc::net::bait_start_gate(c.g_) == 0);
  const int starts = c.g_.cook.bait_starts;
  REQUIRE(fc::net::send_collect_bait_start(c.net_, c.g_, 5000 + starts * 1000) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(c.g_.cook.bait_starts == starts + 1);  // CollectBaitStartNotify: key stored, bait state
  REQUIRE(c.g_.cook.bait_key != 0);
  c.frame(kBaitFrames);
  const int finishes = c.g_.cook.bait_finishes;
  REQUIRE(fc::net::send_collect_bait_finish(c.net_, c.g_) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(c.g_.cook.bait_finishes == finishes + 1);
  return c.g_.cook.bait_result;
}

struct Frame {
  std::string link;
  std::vector<std::uint8_t> bytes;
};

// Every frame decodes with the W1 codec into a registered client message, no bytes left over,
// and re-encodes to the same bytes. Returns the count per message name.
std::map<std::string, int> decode_all(const std::vector<Frame>& frames) {
  fc::net::PacketManager pm;
  fc::net::register_client_packets(pm);
  std::map<std::string, int> seen;
  for (const Frame& f : frames) {
    REQUIRE(f.bytes.size() >= 4);
    const auto opcode = static_cast<std::uint16_t>(f.bytes[0] | (f.bytes[1] << 8));
    const auto body_len = static_cast<std::uint16_t>(f.bytes[2] | (f.bytes[3] << 8));
    INFO("opcode " << opcode << " on " << f.link);
    REQUIRE(f.bytes.size() == 4u + body_len);
    auto m = pm.create_packet(opcode);
    REQUIRE(m);
    fc::net::StreamReader r(std::span<const std::uint8_t>(f.bytes.data() + 4, body_len));
    REQUIRE(m->deserialize(r));
    REQUIRE(r.ok());
    CHECK(r.consumed() == body_len);
    std::vector<std::uint8_t> again;
    REQUIRE(fc::net::encode_frame(*m, again));
    CHECK(again == f.bytes);
    ++seen[std::string(m->get_name())];
  }
  return seen;
}

const fc::world::ItemInstance* bag_item(const fc::world::Inventory& inv, int bag, std::uint32_t key) {
  for (int s = 0; s < fc::world::kBagRecords; ++s) {
    const auto* it = inv.at(bag, s);
    if (it && *it && (*it)->key == key) return &**it;
  }
  return nullptr;
}

}  // namespace

TEST_CASE("world.cooking_maps", "[world][assets]") {
  const auto source = fc::world::flm_cook_map_source(real_vfs());
  int with_spot = 0, with_areas = 0;
  for (int map = 0; map < fc::assets::kMapCount; ++map) {
    INFO("map " << map);
    const auto m = source(map);
    REQUIRE(m.has_value());
    // The bait object of the FLM (flag 0x400 and the "Bait" name) is the one the client keeps.
    std::vector<std::uint8_t> bytes;
    std::string err;
    REQUIRE(real_vfs().read_loose(std::string(fc::assets::kMapDir) + fc::assets::kMapFiles[map], bytes, err));
    fc::assets::FlmMap flm;
    REQUIRE(fc::assets::load_flm(bytes, flm, err));
    int bait_objects = 0;
    for (const auto& o : flm.objects) bait_objects += o.role == fc::assets::FlmObjectRole::BaitSpot ? 1 : 0;
    CHECK(m->has_bait_spot == (bait_objects > 0));
    if (m->has_bait_spot) {
      ++with_spot;
      const auto& o = flm.objects[static_cast<std::size_t>(m->bait_object)];
      CHECK(o.role == fc::assets::FlmObjectRole::BaitSpot);
      CHECK(m->bait_model == "Bait_collection_01.i3d");
      CHECK(m->in_bait_spot(o.matrix[12], o.matrix[14]));  // the model sits around its origin
      const auto ctr = m->bait_spot_centre();
      CHECK(m->in_bait_spot(ctr[0], ctr[1]));
      CHECK_FALSE(m->in_bait_spot(ctr[0] + 10.0f, ctr[1]));
      const float w = m->bait_max[0] - m->bait_min[0], d = m->bait_max[2] - m->bait_min[2];
      CHECK(w > 0.5f);
      CHECK(w < 10.0f);
      CHECK(d > 0.5f);
      CHECK(d < 10.0f);
      std::printf("map %2d bait spot object %d: x %.2f..%.2f z %.2f..%.2f\n", map, m->bait_object, m->bait_min[0],
                  m->bait_max[0], m->bait_min[2], m->bait_max[2]);
    }
    const auto areas = m->cooking_area_points();
    if (!m->cookers.empty()) {
      ++with_areas;
      CHECK(areas.size() >= 1);
    }
    for (const auto& a : areas) CHECK(m->in_cooking_area(a[0], a[1]));
    std::printf("map %2d: %zu cooker(s), %zu cooking tile object(s), %zu cooking area(s)\n", map, m->cookers.size(),
                m->cook_tiles.size(), areas.size());
  }
  CHECK(with_spot == 7);   // Sanctuary, Paradise, Piscis, Pangaia, Paradise2, BDriver2, Pangaia2
  CHECK(with_areas == 8);  // every map with an am_cook cooker
}

TEST_CASE("world.cooking_acceptance", "[world][assets]") {
  const fs::path dir = temp_profile("cooking_acceptance");
  const auto& rules = fc::world::default_rules().cooking;
  std::uint32_t bait_key = 0, dish_key = 0;
  int bait_count = 0, dish_count = 0;
  std::uint32_t cooked_fish = 0;
  std::vector<Frame> frames;
  {
    WorldService w(real_config(dir));
    std::string err;
    REQUIRE(w.load(err));
    w.set_frame_tap([&](const std::string& link, std::span<const std::uint8_t> f) {
      frames.push_back({link, std::vector<std::uint8_t>(f.begin(), f.end())});
    });
    CookClient cc(w);
    HeadlessClient& c = cc.c;
    enter_world(c, "Cook");  // The Sanctuary (map 0): one bait spot, six cookers
    const auto& map = w.cook_map(0);
    REQUIRE(map.has_value());
    REQUIRE(map->has_bait_spot);

    // 1. A real fish into the keep-net (W4 rules, real FISH.FOB).
    const int fish_slot = catch_fish(c, w, 0);
    cooked_fish = static_cast<std::uint32_t>(c.g_.player.keep_net[static_cast<std::size_t>(fish_slot)].fish_id);
    REQUIRE(w.state_json()["char"]["keepnet"]["count"] == 1);

    // 2. Bait collection at the real bait spot until something is found.
    const auto spot = map->bait_spot_centre();
    stop_at(c, spot[0], spot[1]);
    CHECK(w.player_position()[0] == spot[0]);
    int result = 0, tries = 0;
    while (result == 0 && tries < 10) {
      const std::size_t from = c.received_.size();
      result = collect_once(c);
      ++tries;
      const auto got = since(c.received_, from);
      if (result == 0) {
        CHECK(got == std::vector<std::string>{"CollectBaitStartNotify", "CollectBaitFinishNotify"});
      } else {
        CHECK(got == std::vector<std::string>{"CollectBaitStartNotify", "CollectBaitFinishNotify",
                                              "CollectBaitFinishReply"});
      }
    }
    REQUIRE(result != 0);
    std::printf("bait collection: result %d after %d tries\n", result, tries);
    // The reward waits in the temporary inventory (client, server container 8).
    REQUIRE(c.g_.cook.temp.valid);
    CHECK(c.g_.cook.temp.container == 8);
    CHECK(c.g_.cook.item_unprocessed == 1);
    CHECK(c.ui_.back().msg == 0x2082104);
    bait_key = static_cast<std::uint32_t>(c.g_.cook.temp.item.item_key);
    bait_count = c.g_.cook.temp.item.count;
    const auto& pool = result == 1 ? rules.bait.found : rules.bait.special;
    CHECK(std::any_of(pool.begin(), pool.end(), [&](const auto& e) { return e.key == bait_key; }));
    CHECK(fc::world::key_category(bait_key) == 10);  // a bait
    REQUIRE(w.active_inventory()->temp().has_value());
    // While it is pending the client refuses another collection (GAMEIN 0x1C).
    CHECK(fc::net::bait_start_gate(c.g_) == 0x1C);
    // Take it: ItemMoveReq(2, free slot, 8, 0) -> bag 2 (fishing gear).
    {
      const std::size_t from = c.received_.size();
      REQUIRE(fc::net::send_take_temp_item(c.net_, c.g_) == fc::net::SendResult::kSent);
      c.frame(1);
      CHECK(since(c.received_, from) == std::vector<std::string>{"ItemMoveReply"});
      CHECK_FALSE(w.active_inventory()->temp().has_value());
      const auto* it = bag_item(*w.active_inventory(), fc::world::kBag2, bait_key);
      REQUIRE(it != nullptr);
      CHECK(it->count == bait_count);
      bool in_client_bag = false;
      for (const auto& b : c.g_.player.bags[2]) in_client_bag |= b.item_key == static_cast<std::int32_t>(bait_key);
      CHECK(in_client_bag);
      CHECK(c.g_.cook.item_unprocessed == 0);
    }

    // 3. Cooking the fish in a real cooking area.
    const auto areas = map->cooking_area_points();
    REQUIRE_FALSE(areas.empty());
    stop_at(c, areas[0][0], areas[0][1]);
    const bool in_area = map->in_cooking_area(areas[0][0], areas[0][1]);  // the client's
    REQUIRE(in_area);
    REQUIRE(fc::net::cooking_start_gate(c.g_, in_area, false) == fc::net::CookGate::kAsk);
    const std::size_t from = c.received_.size();
    REQUIRE(fc::net::send_start_cooking(c.net_, c.g_, fish_slot) == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(since(c.received_, from) == std::vector<std::string>{"StartCookingReply", "StartCookingNotify"});
    REQUIRE(c.g_.cook.cook_replies == 1);
    CHECK(c.g_.player.keep_net[static_cast<std::size_t>(fish_slot)].fish_id == -1);
    CHECK(w.state_json()["char"]["keepnet"]["count"] == 0);
    const int kind = c.g_.cook.cook_kind;
    // The cooking frame runs its gauge; it sends FinishCookingReq when the target is reached.
    fc::net::CookingGauge gauge;
    gauge.start(kind, 2);
    bool sent = false;
    for (int i = 0; i < 60 * 30 && !sent; ++i) {
      c.frame(1);
      if (gauge.update(kDt) == fc::net::CookingGauge::Step::kFinish) {
        REQUIRE(fc::net::send_finish_cooking(c.net_, c.g_) == fc::net::SendResult::kSent);
        sent = true;
      }
    }
    REQUIRE(sent);
    c.frame(1);
    std::printf("cooking: fish %u, kind %d, gauge target %d after %.2f s\n", cooked_fish, kind, gauge.target(),
                gauge.elapsed());
    REQUIRE(c.g_.cook.cook_finishes == 1);
    CHECK(c.g_.cook.cook_finished == 1);
    CHECK(c.g_.cook.cook_kind == kind);
    CHECK(w.cooking().last_kind() == kind);
    CHECK(w.cooking().last_refusal().empty());
    const int dishes = rules.cook.dish_count[static_cast<std::size_t>(kind)];
    if (dishes > 0) {
      REQUIRE(c.g_.cook.temp.valid);
      dish_key = static_cast<std::uint32_t>(c.g_.cook.temp.item.item_key);
      dish_count = c.g_.cook.temp.item.count;
      CHECK(dish_key == fc::world::dish_of_fish(rules.cook, cooked_fish));
      CHECK(dish_count == dishes);
      CHECK(fc::world::key_category(dish_key) == 0x11);
      // Take it: category 0x11 -> bag 4.
      REQUIRE(fc::net::send_take_temp_item(c.net_, c.g_) == fc::net::SendResult::kSent);
      c.frame(1);
      const auto* it = bag_item(*w.active_inventory(), fc::world::kBag4, dish_key);
      REQUIRE(it != nullptr);
      CHECK(it->count == dish_count);
    } else {
      CHECK_FALSE(c.g_.cook.temp.valid);
    }
    // The seed of real_config gives a dish (kind 1 or 2); the acceptance needs one.
    REQUIRE(dishes > 0);
    CHECK(c.net_.game().stats().frames_bad_body == 0);
    CHECK(c.net_.game().stats().frames_skipped_unknown == 0);
  }

  // 4. Persistence: a fresh world from the same profile.json has the bait and the dish in their
  // bags, no fish in the keep-net, nothing pending.
  {
    WorldService w(real_config(dir));
    std::string err;
    REQUIRE(w.load(err));
    CookClient cc(w);
    enter_world(cc.c, "Cook", false);
    const auto* inv = w.active_inventory();
    REQUIRE(inv != nullptr);
    const auto* b = bag_item(*inv, fc::world::kBag2, bait_key);
    REQUIRE(b != nullptr);
    CHECK(b->count == bait_count);
    const auto* d = bag_item(*inv, fc::world::kBag4, dish_key);
    REQUIRE(d != nullptr);
    CHECK(d->count == dish_count);
    CHECK(inv->keep_net_count() == 0);
    CHECK_FALSE(inv->temp().has_value());
    bool client_has_dish = false;
    for (const auto& it : cc.c.g_.player.bags[4]) client_has_dish |= it.item_key == static_cast<std::int32_t>(dish_key);
    CHECK(client_has_dish);  // ItemListNotify at world entry
    std::printf("persisted: bait %06x x%d in bag 2, dish %06x x%d in bag 4\n", bait_key, bait_count, dish_key,
                dish_count);
  }

  // 5. Every frame of the first session decodes cleanly.
  const auto seen = decode_all(frames);
  CHECK(seen.at("CollectBaitStartNotify") >= 1);
  CHECK(seen.at("CollectBaitFinishNotify") >= 1);
  CHECK(seen.at("CollectBaitFinishReply") == 2);  // the bait and the dish
  CHECK(seen.at("StartCookingReply") == 1);
  CHECK(seen.at("StartCookingNotify") == 1);
  CHECK(seen.at("FinishCookingNotify") == 1);
  CHECK(seen.at("ItemMoveReply") == 2);
  std::printf("frames decoded: %zu\n", frames.size());
}

TEST_CASE("world.cooking_refusals", "[world][assets]") {
  const fs::path dir = temp_profile("cooking_refusals");
  WorldService w(real_config(dir, 5));
  std::string err;
  REQUIRE(w.load(err));
  CookClient cc(w);
  HeadlessClient& c = cc.c;
  enter_world(c, "Picky");
  const auto& map = w.cook_map(0);
  REQUIRE(map.has_value());
  const int fish_slot = catch_fish(c, w, 1);

  // Bait: away from the spot nothing happens (no reply at all).
  const auto spot = map->bait_spot_centre();
  stop_at(c, spot[0] + 20.0f, spot[1]);
  std::size_t from = c.received_.size();
  fc::net::send_collect_bait_start(c.net_, c.g_, 1);
  c.frame(1);
  CHECK(since(c.received_, from).empty());
  CHECK(w.bait_collection().last_refusal().find("outside the bait spot") != std::string::npos);

  // At the spot: a finish that comes too early or with a wrong check value ends with result 0.
  stop_at(c, spot[0], spot[1]);
  fc::net::send_collect_bait_start(c.net_, c.g_, 2);
  c.frame(1);
  REQUIRE(c.g_.cook.bait_starts == 1);
  c.frame(60);  // 1 s instead of 12.67
  from = c.received_.size();
  fc::net::send_collect_bait_finish(c.net_, c.g_);
  c.frame(1);
  CHECK(since(c.received_, from) == std::vector<std::string>{"CollectBaitFinishNotify"});
  CHECK(c.g_.cook.bait_result == 0);
  CHECK(w.bait_collection().last_refusal().find("too early") != std::string::npos);
  fc::net::send_collect_bait_start(c.net_, c.g_, 3);
  c.frame(kBaitFrames);
  c.g_.cook.bait_time ^= 0x55;  // a tampered check value
  fc::net::send_collect_bait_finish(c.net_, c.g_);
  c.frame(1);
  CHECK(c.g_.cook.bait_result == 0);
  CHECK(w.bait_collection().last_refusal().find("wrong check value") != std::string::npos);
  CHECK_FALSE(w.active_inventory()->temp().has_value());

  // Cooking outside a cooking area: StartCookingReply {0}, the fish stays.
  from = c.received_.size();
  fc::net::send_start_cooking(c.net_, c.g_, fish_slot);
  c.frame(1);
  CHECK(since(c.received_, from) == std::vector<std::string>{"StartCookingReply"});
  CHECK(c.g_.cook.cook_refused == 1);
  CHECK(w.state_json()["char"]["keepnet"]["count"] == 1);
  CHECK(w.cooking().last_refusal().find("not in a cooking area") != std::string::npos);
  // In an area, but the wrong slot / an empty slot.
  const auto areas = map->cooking_area_points();
  stop_at(c, areas.back()[0], areas.back()[1]);
  fc::net::send_start_cooking(c.net_, c.g_, fish_slot + 1);
  c.frame(1);
  CHECK(c.g_.cook.cook_refused == 2);
  CHECK(w.cooking().last_refusal().find("is empty") != std::string::npos);
  // Seated for fishing: refused too.
  fc::net::send_take_chair(c.net_, 2);
  c.frame(1);
  REQUIRE(w.fishing().seat() == 2);
  fc::net::send_start_cooking(c.net_, c.g_, fish_slot);
  c.frame(1);
  CHECK(c.g_.cook.cook_refused == 3);
  CHECK(w.cooking().last_refusal().find("seated") != std::string::npos);
  fc::net::send_rise_chair(c.net_);
  c.frame(1);
  // A finish before the gauge could have reached its target burns the dish: kind 0, no reward.
  w.cooking().set_kind_override(2);
  fc::net::send_start_cooking(c.net_, c.g_, fish_slot);
  c.frame(1);
  REQUIRE(c.g_.cook.cook_replies == 1);
  CHECK(c.g_.cook.cook_kind == 2);
  c.frame(60 * 5);  // 5 s < 15.75 s
  fc::net::send_finish_cooking(c.net_, c.g_);
  c.frame(1);
  CHECK(c.g_.cook.cook_finishes == 1);
  CHECK(c.g_.cook.cook_kind == 0);
  CHECK(w.cooking().last_refusal().find("too early") != std::string::npos);
  CHECK_FALSE(w.active_inventory()->temp().has_value());
  CHECK(w.state_json()["char"]["keepnet"]["count"] == 0);  // the fish was used at the start
}

TEST_CASE("world.cooking_pending_reward", "[world][assets]") {
  const fs::path dir = temp_profile("cooking_pending");
  std::uint32_t key = 0;
  {
    WorldService w(real_config(dir, 23));
    std::string err;
    REQUIRE(w.load(err));
    CookClient cc(w);
    HeadlessClient& c = cc.c;
    enter_world(c, "Keeper", true, 1);  // Paradise Island (map 1) has a bait spot too
    const auto& map = w.cook_map(1);
    REQUIRE(map.has_value());
    REQUIRE(map->has_bait_spot);
    const auto spot = map->bait_spot_centre();
    stop_at(c, spot[0], spot[1]);
    int result = 0;
    for (int i = 0; i < 10 && result == 0; ++i) result = collect_once(c);
    REQUIRE(result != 0);
    key = static_cast<std::uint32_t>(c.g_.cook.temp.item.item_key);
    // Not taken. A second collection is refused by the server as well (the client would not ask).
    const std::size_t from = c.received_.size();
    fc::net::send_collect_bait_start(c.net_, c.g_, 77);
    c.frame(1);
    CHECK(since(c.received_, from).empty());
    CHECK(w.bait_collection().last_refusal().find("pending") != std::string::npos);
  }
  WorldService w(real_config(dir, 23));
  std::string err;
  REQUIRE(w.load(err));
  REQUIRE(w.profile().chars[0].has_value());
  REQUIRE(w.profile().chars[0]->inventory.temp().has_value());
  CHECK(w.profile().chars[0]->inventory.temp()->key == key);
  CookClient cc(w);
  enter_world(cc.c, "Keeper", false, 1);
  // Offered again with the world-entry pushes: the client's temporary record is back.
  CHECK(cc.c.g_.cook.temp.valid);
  CHECK(static_cast<std::uint32_t>(cc.c.g_.cook.temp.item.item_key) == key);
  CHECK(cc.c.g_.cook.item_unprocessed == 1);
  REQUIRE(fc::net::send_take_temp_item(cc.c.net_, cc.c.g_) == fc::net::SendResult::kSent);
  cc.c.frame(1);
  CHECK(bag_item(*w.active_inventory(), fc::world::kBag2, key) != nullptr);
  CHECK_FALSE(w.active_inventory()->temp().has_value());
}
