// L1b acceptance (ctest -L world; also label assets: the REAL ITEM.FOB, FISH.FOB, AQUASHOP.FOB and
// the maps' chairs from the install). The real client handlers (session, items, fishing and the
// L1a aquarium handlers) talk to the world service over the in-process links:
//
//   world.aquarium_session   catch a fish in a zone; restart; character select -> aquarium
//                            (state 5); exhibit the fish from the keep-net; feed; freshness and
//                            water change over simulated days; water change; the aquarium shop
//                            (AQUASHOP.FOB) and an upgrade; rankings, visit, recommend, favourite;
//                            everything persists across a second restart. Every frame the world
//                            sends is decoded again on its own and must re-encode to the same
//                            bytes (AquaStatusReply / AquaRankingListReply use layout_overrides).
//   world.aquarium_from_game the in-game path: ZoneExitReq + AquaSelectReq
//   world.aquarium_refusals  the statuses of docs/aquarium_rules.md §3 the client can see
//   world.aquarium_ageing    the ageing rule is independent of how often it is applied
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cstdio>
#include <fstream>
#include <functional>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "fishing_test_support.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/aqua_handlers.h"
#include "fl_network/handlers/item_handlers.h"
#include "fl_network/handlers/register.h"
#include "fl_network/stream.h"
#include "headless_client.h"
#include "world/aquarium.h"
#include "world/aquarium_rules.h"
#include "world/world_service.h"

namespace fs = std::filesystem;
namespace msg = fc::net::msg;
using Catch::Matchers::WithinAbs;
using fc::test::HeadlessClient;
using fc::test::real_data;
using fc::test::real_vfs;
using fc::world::WorldConfig;
using fc::world::WorldService;

namespace {

constexpr std::time_t kStart = 1180699200;  // 2007-06-01 12:00 UTC
constexpr std::time_t kDay = 86400;

fs::path temp_profile(const std::string& name) {
  const fs::path dir = fs::temp_directory_path() / "fc_world_tests" / name;
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  return dir;
}

WorldConfig real_config(const fs::path& dir, const std::time_t* clock) {
  WorldConfig cfg;
  cfg.save_file = dir / "profile.json";
  cfg.now = [clock] { return *clock; };
  cfg.data = &real_data();
  cfg.seats = fc::world::flm_seat_source(real_vfs());
  cfg.rules.fixed_time = true;  // fishing at 12:00; the aquarium ages with the raw clock
  cfg.rules.fixed_hour = 12;
  cfg.rules.fixed_minute = 0;
  cfg.seed = 7;
  return cfg;
}

std::vector<std::string> since(const std::vector<std::string>& v, std::size_t from) {
  return std::vector<std::string>(v.begin() + static_cast<std::ptrdiff_t>(std::min(from, v.size())), v.end());
}

// Decodes every frame the world sends with a fresh client packet table, on its own, and checks
// that the body is consumed exactly and re-encodes to the same bytes.
struct FrameAudit {
  fc::net::PacketManager pm;
  std::map<std::string, int> count;
  int bad = 0;
  std::vector<std::string> problems;
  FrameAudit() { fc::net::register_client_packets(pm); }
  void attach(WorldService& w) {
    w.set_frame_tap([this](const std::string&, std::span<const std::uint8_t> f) { check(f); });
  }
  void check(std::span<const std::uint8_t> f) {
    if (f.size() < 4) {
      ++bad;
      return;
    }
    const std::uint16_t op = static_cast<std::uint16_t>(f[0] | (f[1] << 8));
    const std::size_t len = static_cast<std::size_t>(f[2] | (f[3] << 8));
    auto m = pm.create_packet(op);
    if (!m || len != f.size() - 4) {
      ++bad;
      problems.push_back("opcode " + std::to_string(op) + ": no prototype or bad length");
      return;
    }
    fc::net::StreamReader r(f.subspan(4));
    if (!m->deserialize(r) || r.remaining() != 0) {
      ++bad;
      problems.push_back(std::string(m->get_name()) + ": body not consumed exactly");
      return;
    }
    std::vector<std::uint8_t> again;
    if (!fc::net::encode_frame(*m, again) || !std::equal(again.begin(), again.end(), f.begin(), f.end())) {
      ++bad;
      problems.push_back(std::string(m->get_name()) + ": re-encode differs");
      return;
    }
    ++count[std::string(m->get_name())];
  }
};

void clean_frames(HeadlessClient& c) {
  const auto& s = c.net_.game().stats();
  CHECK(s.frames_bad_body == 0);
  CHECK(s.frames_skipped_unknown == 0);
  CHECK(c.net_.login().stats().frames_bad_body == 0);
}

// Login -> Map Select slot 0 -> state 4.
void to_char_select(HeadlessClient& c) {
  REQUIRE(c.connect_login());
  c.frame(3);
  REQUIRE(c.click_slot(0));
  c.frame(3);
  REQUIRE(c.state_ == 4);
}

void create(HeadlessClient& c, const std::string& name, int avatar) {
  msg::CharCreateReq req;
  req.avatar_slot_1to4 = static_cast<std::uint8_t>(avatar);
  req.name = name;
  REQUIRE(fc::net::send_char_create_req(c.net_, req) == fc::net::SendResult::kSent);
  c.frame(2);
}

// CharSelectReq for `name`; with `aquarium` the "Aquarium" button of character select
// (case 6: return state 5, then CharSelectReq).
void select(HeadlessClient& c, const std::string& name, bool aquarium) {
  for (std::uint32_t i = 0; i < 4; ++i) {
    if (c.g_.chars[i].name == name) c.g_.selected_char = i;
  }
  if (aquarium) c.set_return_state(5);
  msg::CharSelectReq sel;
  sel.name = name;
  REQUIRE(fc::net::send_char_select_req(c.net_, sel) == fc::net::SendResult::kSent);
  c.frame(4);
}

// One catch on seat `seat` of the current map: the keep-net slot of the fish.
int catch_fish(HeadlessClient& c, WorldService& w, int seat) {
  REQUIRE(fc::net::send_take_chair(c.net_, seat) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(fc::net::send_fishing_ready(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  const auto& seats = w.fishing().seats_of(w.state_json()["session"]["map_index"].get<int>());
  REQUIRE(seats.has_value());
  const auto& si = (*seats)[static_cast<std::size_t>(seat)];
  REQUIRE(fc::net::send_throw_cork(c.net_, si.x + 4.0f, si.z + 4.0f, 2.4f) == fc::net::SendResult::kSent);
  c.frame(1);
  int frames = 0;
  while (c.g_.fishing.bite_count == 0 && frames < 60 * 30) {
    c.frame(1);
    ++frames;
  }
  REQUIRE(c.g_.fishing.bite_count == 1);
  REQUIRE(fc::net::send_strike(c.net_, c.g_, true) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(fc::net::send_fighting_finish(c.net_, c.g_, true, static_cast<std::uint32_t>(c.g_.fishing.fish_id), 100.0f) ==
          fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(c.g_.fishing.finish_status == 1);
  REQUIRE(fc::net::send_rise_chair(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  return c.g_.fishing.last_catch.slot;
}

// Edits the save file between two runs of the world (like a longer fishing career would).
void edit_save(const fs::path& dir, const std::function<void(nlohmann::json&)>& fn) {
  const fs::path f = dir / "profile.json";
  nlohmann::json j;
  {
    std::ifstream in(f, std::ios::binary);
    REQUIRE(in);
    in >> j;
  }
  fn(j);
  std::ofstream out(f, std::ios::binary | std::ios::trunc);
  out << j.dump(2);
}

nlohmann::json& char_named(nlohmann::json& profile, const std::string& name) {
  for (auto& c : profile["characters"])
    if (c.is_object() && c["name"] == name) return c;
  FAIL("no character " << name);
  static nlohmann::json none;
  return none;
}

// The first body byte (the status of every Aqua*/Item* reply) of each frame the world sends.
struct StatusTap {
  std::vector<std::pair<std::uint16_t, int>> seen;
  void attach(WorldService& w) {
    w.set_frame_tap([this](const std::string&, std::span<const std::uint8_t> f) {
      seen.emplace_back(static_cast<std::uint16_t>(f[0] | (f[1] << 8)), f.size() > 4 ? f[4] : -1);
    });
  }
  int last(std::uint16_t op) const {
    for (auto it = seen.rbegin(); it != seen.rend(); ++it)
      if (it->first == op) return it->second;
    return -1;
  }
};

bool box(const HeadlessClient& c, int text) {
  for (const auto& u : c.ui_)
    if (u.msg == 0x2089000u && u.a == 2 && u.b == text) return true;
  return false;
}

std::uint32_t first_key(const HeadlessClient& c) {
  REQUIRE_FALSE(c.aqua_.my_aquariums.empty());
  return c.aqua_.my_aquariums[static_cast<std::size_t>(c.aqua_.ui.list_index)].key;
}

}  // namespace

TEST_CASE("world.aquarium_session", "[world][assets]") {
  const fs::path dir = temp_profile("aquarium_session");
  std::time_t clock = kStart;
  FrameAudit audit;

  // ---- 1) a zone: create two characters, catch a fish with the first
  std::uint32_t fish_id = 0;
  float fish_len = 0.0f;
  {
    WorldService w(real_config(dir, &clock));
    audit.attach(w);
    std::string err;
    REQUIRE(w.load(err));
    HeadlessClient c(w, &real_data());
    to_char_select(c);
    create(c, "Neighbor", 2);
    create(c, "Aquarist", 1);
    select(c, "Aquarist", false);
    REQUIRE(c.state_ == 7);
    // CharSelectReply 1 is followed by AquaListNotify (docs/aquarium_rules.md §2) before the zone.
    REQUIRE(c.aqua_.my_aquariums.size() == 1);
    CHECK(c.aqua_.my_aquariums[0].v04 == 0x0E0009);
    const int slot = catch_fish(c, w, 0);
    fish_id = static_cast<std::uint32_t>(c.g_.player.keep_net[static_cast<std::size_t>(slot)].fish_id);
    fish_len = c.g_.player.keep_net[static_cast<std::size_t>(slot)].length_cm;
    REQUIRE(w.state_json()["char"]["keepnet"]["count"] == 1);
    clean_frames(c);
  }

  // ---- 2) restart; character select -> "Aquarium" -> state 5. A richer character (the save
  //         edited like a longer fishing career): 100,000 ping for the shop and the upgrade.
  edit_save(dir, [](nlohmann::json& j) { char_named(j, "Aquarist")["gold"] = 100000; });
  clock += 3600;
  WorldService w(real_config(dir, &clock));
  audit.attach(w);
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  to_char_select(c);
  std::size_t mark = c.received_.size();
  std::size_t smark = c.sent_.size();
  select(c, "Aquarist", true);
  CHECK(c.state_ == 5);
  CHECK(c.return_state_ == 0);  // cleared it
  CHECK(since(c.sent_, smark) == std::vector<std::string>{"CharSelectReq", "AquaSelectReq"});  // no ZoneJoinReq
  CHECK(since(c.received_, mark) ==
        std::vector<std::string>{"CharSelectReply", "AquaListNotify", "AquaSelectReply", "InvenSizeNotify",
                                 "FishListNotify", "UpdateGoldNotify", "AquaRankingListReply",
                                 "FavoriteAquaListNotify", "AquaStatusReply"});
  REQUIRE(c.aqua_.my_aquariums.size() == 1);
  const std::uint32_t key = first_key(c);
  CHECK(w.aquarium().selected_key() == key);
  CHECK(c.g_.chars[c.g_.selected_char].f60 == 0);
  CHECK(c.g_.player.aqua_fish_capacity == w.rules().aqua_fish);
  int ks = -1;
  for (int s = 0; s < 50; ++s)
    if (c.g_.player.keep_net[static_cast<std::size_t>(s)].fish_id == static_cast<std::int32_t>(fish_id)) ks = s;
  REQUIRE(ks >= 0);  // the keep-net reached the aquarium screen
  CHECK(c.aqua_.ui.rankings.size() == 22);

  // ---- 3 exhibit: ItemMoveReq {10, free aquarium slot, 3, keep-net slot}
  mark = c.received_.size();
  REQUIRE(fc::net::send_item_move(c.net_, 10, 0, 3, ks, true) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"ItemMoveReply", "AquaStatusReply"});
  CHECK(c.items_moved_ == 1);
  CHECK(c.g_.player.keep_net[static_cast<std::size_t>(ks)].fish_id == -1);
  CHECK(c.g_.player.aqua_fish[0].fish_id == static_cast<std::int32_t>(fish_id));
  CHECK(c.g_.player.aqua_fish[0].length_cm == fish_len);
  CHECK(c.aqua_.fish_stats[0].freshness == 100.0f);
  auto st = w.state_json();
  CHECK(st["char"]["keepnet"]["count"] == 0);
  CHECK(st["aquarium"]["tanks"][0]["count"] == 1);

  // ---- 4) three days later: hungry fish lose freshness, the water gets dirtier
  clock += 3 * kDay;
  mark = c.received_.size();
  REQUIRE(fc::net::send_aqua_status(c.net_, key) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"AquaStatusReply"});
  const float fresh_3d = c.aqua_.fish_stats[0].freshness;
  CHECK_THAT(fresh_3d, WithinAbs(100.0 - 3 * 10.0, 1e-3));  // 10 per day without food (A-L1B-06)
  const float water_3d = std::bit_cast<float>(c.aqua_.my_aquariums[0].v24);
  // 5 per day (A-L1B-07) since the starter tank was made at character select in step 1
  CHECK_THAT(water_3d, WithinAbs(5.0 * static_cast<double>(clock - kStart) / kDay, 1e-3));

  // ---- 5 feed (box OK): 2 herbivore + 1 carnivore + 1 complex = 5 units, 20 ping
  const std::int32_t gold0 = c.g_.player.info.gold;
  c.aqua_.ui.feed = {2, 1, 1};
  mark = c.received_.size();
  REQUIRE(fc::net::aqua_confirm_feed(c.net_, c.aqua_) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"AquaFeedReply", "UpdateGoldNotify"});
  CHECK(box(c, 0x69));  // "The fish have received food."
  CHECK(c.aqua_.fish_stats[0].food == 5.0f);
  CHECK(c.g_.player.info.gold == gold0 - (2 * 5 + 1 * 5 + 1 * 10));
  CHECK_FALSE(c.aqua_.ui.waiting);

  // ---- 6) a day later: the food lasts half a day, then hunger again
  clock += kDay;
  REQUIRE(fc::net::send_aqua_status(c.net_, key) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(c.aqua_.fish_stats[0].food == 0.0f);
  CHECK_THAT(c.aqua_.fish_stats[0].freshness, WithinAbs(fresh_3d + 5.0 - 0.5 * 10.0, 1e-3));
  CHECK(c.aqua_.fish_stats[0].freshness > 0.0f);

  // ---- 7 water change (box 0x67 OK): 1000 ping, water 0
  const std::int32_t gold1 = c.g_.player.info.gold;
  mark = c.received_.size();
  REQUIRE(fc::net::aqua_confirm_replace_water(c.net_, c.aqua_) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"AquaReplaceWaterReply", "UpdateGoldNotify"});
  CHECK(box(c, 0x68));
  CHECK(c.aqua_.my_aquariums[0].v24 == 0u);
  CHECK(c.g_.player.info.gold == gold1 - 1000);

  // ---- 8 the aquarium shop (AQUASHOP.FOB, -> ItemBuyReq {key, 1, name}):
  //         Waterweed 1 = 3000 ping (ITEM v70)
  const std::int32_t gold2 = c.g_.player.info.gold;
  msg::ItemBuyReq buy;
  buy.shop_item_key = 0x0E000A;
  buy.qty = 1;
  buy.text_empty = "Reef";
  mark = c.received_.size();
  REQUIRE(fc::net::send_item_buy_req(c.net_, buy) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"AquaAddNotify", "AquaListNotify", "UpdateGoldNotify"});
  CHECK(box(c, 0x4F));  // "Purchase completed."
  REQUIRE(c.aqua_.my_aquariums.size() == 2);
  CHECK(c.aqua_.my_aquariums[1].name == "Reef");
  CHECK(c.aqua_.my_aquariums[1].v04 == 0x0E000A);
  CHECK(c.g_.player.info.gold == gold2 - 3000);

  // ---- 9 upgrade: the Basic Tank is not part of the Seaweed theme (6);
  //         "Reef" goes from level 1 to level 2 (Waterweed 2, 6000 ping)
  mark = c.received_.size();
  REQUIRE(fc::net::send_aqua_upgrade(c.net_, c.aqua_, 0) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"AquaUpgradeReply"});
  REQUIRE(fc::net::send_aqua_upgrade(c.net_, c.aqua_, 1) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"AquaUpgradeReply", "AquaUpgradeReply",
                                                             "AquaListNotify", "UpdateGoldNotify"});
  CHECK(box(c, 0x61));  // "Upgrade complete."
  CHECK(c.aqua_.my_aquariums[0].key == key);
  CHECK(c.aqua_.my_aquariums[0].v04 == 0x0E0009);
  CHECK(c.aqua_.my_aquariums[1].v04 == 0x0E000B);
  CHECK(c.g_.player.info.gold == gold2 - 3000 - 6000);

  // ---- 10) rankings (the client never asks; the world also pushes them on open)
  REQUIRE(fc::net::send_aqua_ranking_list(c.net_) == fc::net::SendResult::kSent);
  c.frame(2);
  const auto& rk = c.aqua_.ui.rankings;
  REQUIRE(rk.size() == 22);
  // list 3 newest first: Reef, then the two starter tanks (Neighbor's is made on the first
  // ranking, Aquarist's was made at the first character select)
  CHECK(rk[10].name == "Reef");
  std::uint32_t neighbour = 0;
  for (std::size_t i = 10; i < 13; ++i)
    if (rk[i].name2 == "Neighbor") neighbour = rk[i].key;
  REQUIRE(neighbour != 0);
  CHECK(rk[13].key == 0);  // the rest of the ring is empty

  // ---- 11) visit, recommend, favourite
  REQUIRE(fc::net::send_aqua_recommend(c.net_, key) == fc::net::SendResult::kSent);  // own: 0
  c.frame(2);
  c.aqua_.ui.pending = 100;
  REQUIRE(fc::net::send_aqua_view(c.net_, neighbour) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(c.aqua_.ui.viewed_key == neighbour);
  CHECK(c.aqua_.ui.tank_item == 0x0E0009);
  CHECK(c.g_.player.aqua_fish[0].fish_id == -1);  // the visited tank is empty
  mark = c.received_.size();
  REQUIRE(fc::net::aqua_confirm_recommend(c.net_, c.aqua_) == fc::net::SendResult::kSent);
  c.frame(2);
  REQUIRE(fc::net::aqua_confirm_recommend(c.net_, c.aqua_) == fc::net::SendResult::kSent);  // same day: 3
  c.frame(2);
  REQUIRE(fc::net::aqua_confirm_add_favourite(c.net_, c.aqua_) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"AquaRecommendReply", "AquaRecommendReply",
                                                             "AquaRegistFavoriteReply", "FavoriteAquaListNotify"});
  REQUIRE(c.aqua_.favourites.size() == 1);
  CHECK(c.aqua_.favourites[0].key == neighbour);
  CHECK(c.aqua_.favourites[0].name2 == "Neighbor");
  CHECK(c.aqua_.favourites[0].v20 == 1u);  // one recommendation this week
  // visit by owner name (key 0 and a string)
  c.aqua_.ui.pending = 100;
  msg::AquaViewReq byname;
  byname.f1 = "neighbor";
  REQUIRE(fc::net::send_aqua_view_req_46dcd0(c.net_, byname) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(c.aqua_.ui.viewed_key == neighbour);
  CHECK(c.aqua_.ui.recommend == 1u);
  // back home: the status reply refills the bag the visit overwrote
  REQUIRE(fc::net::send_aqua_status(c.net_, key) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(c.g_.player.aqua_fish[0].fish_id == static_cast<std::int32_t>(fish_id));
  CHECK(c.aqua_.fish_stats[0].freshness > 0.0f);

  st = w.state_json()["aquarium"];
  CHECK(st["count"] == 2);
  CHECK(st["favourites"].size() == 1);
  const double fresh_saved = st["tanks"][0]["fish"][0]["freshness"].get<double>();
  clean_frames(c);

  // ---- 12) restart: everything is still there; the aquarium opens with the same fish
  {
    WorldService w2(real_config(dir, &clock));
    audit.attach(w2);
    REQUIRE(w2.load(err));
    HeadlessClient c2(w2, &real_data());
    to_char_select(c2);
    select(c2, "Aquarist", true);
    REQUIRE(c2.state_ == 5);
    REQUIRE(c2.aqua_.my_aquariums.size() == 2);
    CHECK(c2.aqua_.my_aquariums[0].v04 == 0x0E0009);
    CHECK(c2.aqua_.my_aquariums[1].v04 == 0x0E000B);  // upgraded
    CHECK(c2.aqua_.my_aquariums[1].name == "Reef");
    CHECK(c2.g_.player.aqua_fish[0].fish_id == static_cast<std::int32_t>(fish_id));
    CHECK(c2.aqua_.fish_stats[0].freshness == static_cast<float>(fresh_saved));
    CHECK(c2.aqua_.favourites.size() == 1);
    CHECK(c2.g_.player.info.gold == gold2 - 9000);
    const auto a = w2.state_json()["aquarium"];
    CHECK(a["tanks"][0]["count"] == 1);
    CHECK(w2.state_json()["char"]["keepnet"]["count"] == 0);
    // Neighbor kept the recommendation
    bool found = false;
    for (const auto& r : c2.aqua_.ui.rankings)
      if (r.key == neighbour && r.v20 == 1u) found = true;
    CHECK(found);
    clean_frames(c2);
  }

  CHECK(audit.bad == 0);
  for (const auto& p : audit.problems) UNSCOPED_INFO(p);
  for (const char* name : {"AquaListNotify", "AquaSelectReply", "AquaStatusReply", "AquaFeedReply",
                           "AquaReplaceWaterReply", "AquaUpgradeReply", "AquaRankingListReply", "AquaViewReply",
                           "AquaRecommendReply", "AquaRegistFavoriteReply", "FavoriteAquaListNotify",
                           "AquaAddNotify", "ItemMoveReply"}) {
    INFO(name);
    CHECK(audit.count[name] > 0);
  }
  int total = 0;
  for (const auto& [n, k] : audit.count) total += k;
  std::printf("aquarium_session: fish %u (%.2f cm) exhibited; freshness after 3 days %.2f, after feeding and a "
              "day %.2f; %d world frames decoded and re-encoded, %d bad\n",
              fish_id, static_cast<double>(fish_len), static_cast<double>(fresh_3d), fresh_saved, total, audit.bad);
}

TEST_CASE("world.aquarium_from_game", "[world][assets]") {
  const fs::path dir = temp_profile("aquarium_from_game");
  std::time_t clock = kStart;
  WorldService w(real_config(dir, &clock));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  to_char_select(c);
  create(c, "Walker", 1);  // avatars 3/4 are locked until bought (L5 A-L5-06)
  select(c, "Walker", false);
  REQUIRE(c.state_ == 7);
  const int ks = catch_fish(c, w, 1);
  // in state 7: ZoneExitReq, AquaSelectReq for entry 0, state 5.
  REQUIRE(fc::net::send_zone_exit_req(c.net_, msg::ZoneExitReq{}) == fc::net::SendResult::kSent);
  REQUIRE(fc::net::send_aqua_select(c.net_, c.g_, c.aqua_, 0));
  c.set_state(5);
  const std::size_t mark = c.received_.size();
  c.frame(3);
  CHECK(since(c.received_, mark) ==
        std::vector<std::string>{"ZoneExitReply", "AquaSelectReply", "InvenSizeNotify", "FishListNotify",
                                 "UpdateGoldNotify", "AquaRankingListReply", "FavoriteAquaListNotify",
                                 "AquaStatusReply"});
  CHECK_FALSE(w.state_json()["session"]["in_zone"].get<bool>());
  // exhibit, then take the fish back ({3, free keep-net slot, 10, aquarium slot})
  REQUIRE(fc::net::send_item_move(c.net_, 10, 2, 3, ks, true) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(c.g_.player.aqua_fish[2].fish_id >= 0);
  REQUIRE(fc::net::send_item_move(c.net_, 3, 5, 10, 2, true) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(c.g_.player.aqua_fish[2].fish_id == -1);
  CHECK(c.g_.player.keep_net[5].fish_id >= 0);
  CHECK(w.state_json()["char"]["keepnet"]["count"] == 1);
  CHECK(w.state_json()["aquarium"]["tanks"][0]["count"] == 0);
  clean_frames(c);
}

TEST_CASE("world.aquarium_refusals", "[world][assets]") {
  const fs::path dir = temp_profile("aquarium_refusals");
  std::time_t clock = kStart;
  StatusTap tap;
  std::uint32_t key = 0;
  {
    WorldService w(real_config(dir, &clock));
    tap.attach(w);
    std::string err;
    REQUIRE(w.load(err));
    HeadlessClient c(w, &real_data());
    to_char_select(c);
    create(c, "Picky", 2);  // avatars 3/4 are locked until bought (L5 A-L5-06)
    select(c, "Picky", true);
    REQUIRE(c.state_ == 5);
    key = first_key(c);
    auto run = [&](fc::net::SendResult r) {
      REQUIRE(r == fc::net::SendResult::kSent);
      c.frame(2);
    };
    run(fc::net::send_aqua_status(c.net_, key + 1000));
    CHECK(tap.last(msg::AquaStatusReply::kOpcode) == 2);      // INVALIDKEY
    msg::AquaSelectReq sel;
    sel.aquarium_id = key + 1000;
    run(fc::net::send_aqua_select_req(c.net_, sel));
    CHECK(tap.last(msg::AquaSelectReply::kOpcode) == 0);      // "FAIELD - AQUA_SELECT_REPLY"
    run(fc::net::send_aqua_upgrade(c.net_, c.aqua_, 0));      // the Basic Tank: not upgradable
    CHECK(tap.last(msg::AquaUpgradeReply::kOpcode) == 6);     // AQUA_UP_INVALID_AQUA
    c.aqua_.ui.feed = {0, 0, 0};
    run(fc::net::aqua_confirm_feed(c.net_, c.aqua_));
    CHECK(tap.last(msg::AquaFeedReply::kOpcode) == 4);        // INVALIDFEED
    c.aqua_.ui.feed = {1, 0, 0};
    run(fc::net::aqua_confirm_feed(c.net_, c.aqua_));
    CHECK(tap.last(msg::AquaFeedReply::kOpcode) == 0);        // no fish: nothing sold
    run(fc::net::send_item_move(c.net_, 3, 0, 10, 0, true));  // empty aquarium slot
    CHECK(tap.last(msg::ItemMoveReply::kOpcode) == 0);
    c.aqua_.ui.pending = 100;
    run(fc::net::send_aqua_view(c.net_, 0x7FFFFF01u));
    CHECK(tap.last(msg::AquaViewReply::kOpcode) == 2);
    CHECK(box(c, 0x62));                                      // "Aquarium can not be found."
    run(fc::net::send_aqua_recommend(c.net_, key));
    CHECK(tap.last(msg::AquaRecommendReply::kOpcode) == 0);   // own aquarium
    run(fc::net::send_aqua_recommend(c.net_, 0x7FFFFF01u));
    CHECK(tap.last(msg::AquaRecommendReply::kOpcode) == 2);
    run(fc::net::send_aqua_regist_favorite(c.net_, 0x7FFFFF01u, 1));
    CHECK(tap.last(msg::AquaRegistFavoriteReply::kOpcode) == 2);
    run(fc::net::send_aqua_regist_favorite(c.net_, key, 0));  // delete a non-favourite: 1
    CHECK(tap.last(msg::AquaRegistFavoriteReply::kOpcode) == 1);
    CHECK(c.received_.back() == "FavoriteAquaListNotify");
    msg::ItemBuyReq buy;
    buy.shop_item_key = 0x0E000A;
    buy.qty = 1;
    buy.text_empty = "picky";  // the starter tank's name (case-insensitive, the shop's box 7)
    run(fc::net::send_item_buy_req(c.net_, buy));
    CHECK(tap.last(msg::ItemBuyReply::kOpcode) == 0);
    buy.text_empty = "Second";
    run(fc::net::send_item_buy_req(c.net_, buy));
    CHECK(tap.last(msg::ItemBuyReply::kOpcode) == 3);         // 3000 > 1000 ping
    // a water change needs 1000 ping: 1 now (1000 ping), 0 after (0 ping)
    run(fc::net::aqua_confirm_replace_water(c.net_, c.aqua_));
    CHECK(tap.last(msg::AquaReplaceWaterReply::kOpcode) == 1);
    run(fc::net::aqua_confirm_replace_water(c.net_, c.aqua_));
    CHECK(tap.last(msg::AquaReplaceWaterReply::kOpcode) == 0);
    CHECK(c.g_.player.info.gold == 0);
    clean_frames(c);
  }
  // The upgrade chain, a full aquarium list and the tank's fish length limit: the save edited to
  // a Waterweed10 tank, 700,000 ping and two fish in the keep-net (40 cm and 15 cm).
  edit_save(dir, [](nlohmann::json& j) {
    auto& c = char_named(j, "Picky");
    c["gold"] = 700000;
    c["aquarium"]["tanks"][0]["tank_item"] = 0x0E0013;  // Waterweed10 (Seaweed theme level 10)
    c["keepnet"] = {{"count", 2},
                    {"fish", {{{"slot", 0}, {"uid", 900}, {"fish_id", 0}, {"length_cm", 40.0}, {"value", 30}},
                              {{"slot", 1}, {"uid", 901}, {"fish_id", 36}, {"length_cm", 15.0}, {"value", 9}}}}};
  });
  WorldService w(real_config(dir, &clock));
  tap.attach(w);
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  to_char_select(c);
  select(c, "Picky", true);
  REQUIRE(c.state_ == 5);
  auto run = [&](fc::net::SendResult r) {
    REQUIRE(r == fc::net::SendResult::kSent);
    c.frame(2);
  };
  run(fc::net::send_aqua_upgrade(c.net_, c.aqua_, 0));   // level 10 -> 11: 600,000 ping (Waterweed11 v70)
  CHECK(tap.last(msg::AquaUpgradeReply::kOpcode) == 1);
  CHECK(c.aqua_.my_aquariums[0].v04 == 0x0E0014);
  run(fc::net::send_aqua_upgrade(c.net_, c.aqua_, 0));
  CHECK(tap.last(msg::AquaUpgradeReply::kOpcode) == 5);  // AQUA_UP_LIMIT
  CHECK(c.g_.player.info.gold == 100000);
  for (int i = 0; i < 5; ++i) {  // Waterweed 2..6: 6000 + 9000 + 12000 + 15000 (the fifth: full)
    msg::ItemBuyReq buy;
    buy.shop_item_key = 0x0E000B + i;
    buy.qty = 1;
    buy.text_empty = "Tank" + std::to_string(i);
    run(fc::net::send_item_buy_req(c.net_, buy));
  }
  CHECK(c.aqua_.my_aquariums.size() == 5);               // max_aquariums (A-L1B-04)
  CHECK(tap.last(msg::ItemBuyReply::kOpcode) == 5);      // the fifth purchase: full
  CHECK(w.state_json()["aquarium"]["count"] == 5);
  CHECK(c.g_.player.info.gold == 100000 - 42000);
  run(fc::net::send_aqua_upgrade(c.net_, c.aqua_, 4));   // Tank3 = Waterweed5 -> 6: 30,000
  CHECK(tap.last(msg::AquaUpgradeReply::kOpcode) == 1);
  run(fc::net::send_aqua_upgrade(c.net_, c.aqua_, 4));   // -> 7: 60,000 > 28,000
  CHECK(tap.last(msg::AquaUpgradeReply::kOpcode) == 3);
  CHECK(box(c, 0x0A));                                   // "Insufficient ping."
  // Tank0 = Waterweed 2 takes fish up to 20 cm (ITEM v54): the 40 cm fish is refused, 15 cm fits
  REQUIRE(fc::net::send_aqua_select(c.net_, c.g_, c.aqua_, 1));
  c.frame(2);
  CHECK(w.aquarium().selected_key() == c.aqua_.my_aquariums[1].key);
  run(fc::net::send_item_move(c.net_, 10, 0, 3, 0, true));
  CHECK(tap.last(msg::ItemMoveReply::kOpcode) == 0);
  run(fc::net::send_item_move(c.net_, 10, 0, 3, 1, true));
  CHECK(tap.last(msg::ItemMoveReply::kOpcode) == 1);
  CHECK(c.g_.player.aqua_fish[0].fish_id == 36);
  CHECK(c.g_.player.keep_net[0].fish_id == 0);  // the 40 cm fish stayed
  clean_frames(c);
}

TEST_CASE("world.aquarium_ageing", "[world]") {
  fc::world::AquariumRules r;
  auto make = [&] {
    fc::world::Tank t;
    t.updated = static_cast<std::uint32_t>(kStart);
    fc::world::AquaFish f;
    f.fish_id = 1;
    f.freshness = 100.0;
    f.food = 25.0;
    t.fish[0] = f;
    t.fish[3] = f;
    t.fish[3]->freshness = 0.0;  // dead
    return t;
  };
  // 11 days in one step == 11 days in 264 hourly steps (piecewise-linear rule)
  fc::world::Tank a = make(), b = make();
  CHECK(fc::world::age_tank(a, r, kStart + 11 * kDay));
  for (int h = 1; h <= 11 * 24; ++h) fc::world::age_tank(b, r, kStart + h * 3600);
  CHECK_THAT(a.fish[0]->freshness, WithinAbs(b.fish[0]->freshness, 1e-6));
  CHECK_THAT(a.water, WithinAbs(b.water, 1e-6));
  // food 25 lasts 2.5 days; water 5/day reaches dirty 50 on day 10: hungry 8.5 days, 1 of them
  // dirty (twice the loss)
  CHECK_THAT(a.fish[0]->freshness, WithinAbs(100.0 - 10.0 * (8.5 + 1.0 * 1.0), 1e-6));
  CHECK(a.water == 55.0);
  CHECK(a.fish[3]->freshness == 0.0);  // dead stays dead, never fed
  CHECK_FALSE(fc::world::age_tank(a, r, kStart + 10 * kDay));  // never backwards
  // feeding
  const auto fed = fc::world::feed_tank(a, r, fc::world::feed_units(r, {2, 1, 1}));
  CHECK(fed == std::vector<int>{0});
  CHECK(a.fish[0]->food == 5.0);
  CHECK_THAT(a.fish[0]->freshness, WithinAbs(10.0, 1e-6));  // +1 freshness per unit
  // death and the chain
  CHECK(fc::world::age_tank(a, r, kStart + 30 * kDay));
  CHECK_FALSE(a.fish[0]->alive());
  CHECK(a.fish[0]->freshness == 0.0);
  CHECK(fc::world::next_tank(r, 0x0E0009) == -1);  // the Basic Tank is not in the Seaweed theme
  CHECK(fc::world::next_tank(r, 0x0E000A) == 0x0E000B);
  CHECK(fc::world::next_tank(r, 0x0E0014) == 0);
  CHECK(fc::world::next_tank(r, 0x123456) == -1);
  CHECK(fc::world::aqua_week(kStart) == fc::world::aqua_week(kStart + 2 * kDay));   // Fri -> Sun
  CHECK(fc::world::aqua_week(kStart) != fc::world::aqua_week(kStart + 3 * kDay));   // -> Mon
}
