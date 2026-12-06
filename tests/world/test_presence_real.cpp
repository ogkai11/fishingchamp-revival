// L6 acceptance on the REAL maps and tables (labels world + assets): the headless client in The
// Sanctuary sees the NPC fishers arrive (AddPCNotify), walk, sit, cast, get bites, strike, fight
// and land fish in the original client's message order; the FLOtherAvatar state the ported
// handlers build follows them without an error line; bots never take the player's chair; the
// player's own actions reach a second session; the same seed gives the same bytes.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>

#include "fishing_test_support.h"
#include "headless_client.h"
#include "presence_test_support.h"
#include "fl_network/handlers/fishing_handlers.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/presence_handlers.h"
#include "world/bots.h"
#include "world/presence.h"

namespace fs = std::filesystem;
namespace msg = fc::net::msg;
using fc::test::HeadlessClient;
using fc::test::real_data;
using fc::test::real_vfs;
using fc::test::Seen;
using fc::world::BotDirector;
using fc::world::WorldConfig;
using fc::world::WorldService;

namespace {

constexpr int kFps = 60;

fs::path temp_profile(const std::string& name) {
  const fs::path dir = fs::temp_directory_path() / "fc_world_tests" / name;
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  return dir;
}

WorldConfig bot_config(const fs::path& dir, std::uint64_t seed) {
  WorldConfig cfg;
  cfg.save_file = dir / "profile.json";
  cfg.now = [] { return static_cast<std::time_t>(1180699200); };
  cfg.data = &real_data();
  cfg.seats = fc::world::flm_seat_source(real_vfs());
  cfg.bot_maps = fc::world::flm_bot_map_source(real_vfs());
  cfg.rules.fixed_time = true;  // 12:00: the same pools on every run
  cfg.rules.fixed_hour = 12;
  cfg.rules.fixed_minute = 0;
  cfg.seed = seed;
  return cfg;
}

// The client plus the L6 handlers and a per-object record of what arrived.
struct BotClient {
  HeadlessClient c;
  fc::net::OtherAvatars others;
  std::vector<Seen> seen;
  BotClient(WorldService& w) : c(w, &real_data()) {
    fc::net::register_presence_handlers(c.net_, c.g_, c, others);
    auto chairs = fc::world::flm_bot_map_source(real_vfs())(0);
    others.chair_lookup = [chairs](int seat) -> std::optional<fc::net::ChairPose> {
      if (!chairs) return std::nullopt;
      for (const auto& ch : chairs->chairs) {
        if (ch.seat == seat) return fc::net::ChairPose{{ch.x, ch.h, ch.z}, 0};
      }
      return std::nullopt;
    };
    c.net_.game().set_observer([this](const fc::net::Message& m, bool outgoing) {
      (outgoing ? c.sent_ : c.received_).emplace_back(m.get_name());
      if (!outgoing) seen.push_back(fc::test::describe(m));
    });
  }
};

void enter_world(HeadlessClient& c, const std::string& name) {
  REQUIRE(c.connect_login());
  c.frame(3);
  REQUIRE(c.click_slot(0));  // The Sanctuary (map 0)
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

std::map<std::int32_t, std::vector<Seen>> by_object(const std::vector<Seen>& seen) {
  std::map<std::int32_t, std::vector<Seen>> m;
  for (const Seen& s : seen) {
    if (s.object != 0) m[s.object].push_back(s);
  }
  return m;
}

// The free chair a bot would most like: nearest the spawn point among those bots may use.
int contested_seat(WorldService& w) {
  auto info = fc::world::flm_bot_map_source(real_vfs())(0);
  REQUIRE(info);
  const auto* mr = w.rules().map(0);
  std::vector<std::pair<double, int>> d;
  for (const auto& ch : info->chairs) d.emplace_back(std::hypot(ch.x - mr->spawn_x, ch.z - mr->spawn_z), ch.seat);
  std::sort(d.begin(), d.end());
  for (std::size_t i = static_cast<std::size_t>(w.rules().bots.keep_free_near_spawn); i < d.size(); ++i) {
    if (w.fishing().seat_holder(0, d[i].second) == 0 && w.rules().fishing.seat_min_level(0, d[i].second) <= 1) return d[i].second;
  }
  FAIL("no free chair");
  return -1;
}

}  // namespace

TEST_CASE("world.bots_seen_by_client", "[world][assets]") {
  const fs::path dir = temp_profile("bots_seen");
  WorldService w(bot_config(dir, 1));
  std::string err;
  REQUIRE(w.load(err));
  int frames = 0, bad_frames = 0;
  w.set_frame_tap([&](const std::string&, std::span<const std::uint8_t> f) {
    ++frames;
    if (auto e = fc::test::check_frame(f)) {
      ++bad_frames;
      UNSCOPED_INFO(*e);
    }
  });
  BotClient bc(w);
  HeadlessClient& c = bc.c;
  enter_world(c, "Watcher");

  // The player takes the chair the bots want most, right away.
  const int my_seat = contested_seat(w);
  REQUIRE(fc::net::send_take_chair(c.net_, my_seat) == fc::net::SendResult::kSent);
  c.frame(2);
  REQUIRE(c.g_.fishing.seated);

  // AddPC for every bot that had arrived during the prewarm, right after the world entry.
  const auto at_join = w.bots().bots(0);
  int present = 0;
  for (const auto* b : at_join) present += b->phase != BotDirector::Phase::kGone ? 1 : 0;
  REQUIRE(present >= 2);
  CHECK(static_cast<int>(bc.others.list.size()) == present);

  c.frame(kFps * 600);  // ten minutes of world time

  const auto per = by_object(bc.seen);
  const std::int32_t me = c.g_.my_object_id;
  int full_live_cycles = 0, catches = 0, motions_bob = 0, rises = 0;
  for (const auto& [id, v] : per) {
    if (id == me) continue;
    INFO("object " << id);
    REQUIRE_FALSE(v.empty());
    CHECK(v.front().name == "AddPCNotify");  // the client only applies notifies to known objects
    int last_seat = -1;
    bool walked_to_chair = false;
    for (std::size_t i = 0; i < v.size(); ++i) {
      const Seen& s = v[i];
      auto next = [&](std::size_t k) -> std::string { return i + k < v.size() ? v[i + k].name : std::string(); };
      if (s.name == "MoveNotify") walked_to_chair = true;
      if (s.name == "PCStateNotify") last_seat = s.seat;
      if (s.name == "TakeChairNotify") {
        CHECK(s.value != my_seat);  // never the player's chair
        last_seat = s.value;
        CHECK((next(1).empty() || next(1) == "MoveCompleteNotify"));  // the original client's order (oracle run4 #42, #43)
        CHECK((next(2).empty() || next(2) == "FishingReadyNotify"));
      }
      if (s.name == "ThrowCorkNotify") {
        CHECK((next(1).empty() || next(1) == "FightingMotionTrade"));
        if (!next(1).empty()) CHECK((v[i + 1].value == 8 || v[i + 1].value == 9));  // cast styles
      }
      if (s.name == "FightingMotionTrade" && s.value == 0x0D) ++motions_bob;
      if (s.name == "BiteFishNotify") CHECK((next(1).empty() || next(1) == "StrikeFishTrade"));
      if (s.name == "StrikeFishTrade" && s.value == 1) {
        CHECK((next(1).empty() || next(1) == "FightingStartTrade"));
        CHECK((next(2).empty() || next(2) == "FightingFinishNotify"));
      }
      if (s.name == "FightingFinishNotify") {
        CHECK((next(1).empty() || next(1) == "FishingReadyNotify"));
        if (s.value == 1) ++catches;
        if (s.value == 1 && walked_to_chair) ++full_live_cycles;
      }
      if (s.name == "RiseChairNotify") {
        CHECK(s.value == last_seat);  // reads the chair number
        ++rises;
      }
      if (s.name == "DeleteObjectNotify") CHECK(i + 1 == v.size());
    }
  }
  std::printf("bots_seen: %d frames, %zu notifies about %zu objects, %d live walk->catch cycles, %d catches, "
              "%d float-bob motions, %d rises, %zu other avatars now, %zu FishUp notices\n",
              frames, bc.seen.size(), per.size(), full_live_cycles, catches, motions_bob, rises,
              bc.others.list.size(), bc.others.notices.size());
  CHECK(bad_frames == 0);
  CHECK(frames > 0);
  CHECK(full_live_cycles >= 1);
  CHECK(catches >= 3);
  CHECK(w.fishing().seat_holder(0, my_seat) == me);
  for (const auto& e : bc.others.errors) UNSCOPED_INFO(e);
  CHECK(bc.others.errors.empty());

  // The FLOtherAvatar state matches the world's view of every bot that is there.
  for (const auto* b : w.bots().bots(0)) {
    if (b->phase == BotDirector::Phase::kGone) {
      CHECK(bc.others.find(b->id) == nullptr);
      continue;
    }
    const fc::net::OtherAvatar* a = bc.others.find(b->id);
    REQUIRE(a != nullptr);
    CHECK(a->name == b->name);
    CHECK(a->kind == b->avatar - 1);
    CHECK(a->equipment[8] == static_cast<std::int32_t>(0x080001u | (static_cast<std::uint32_t>(b->avatar) << 8)));
    using P = BotDirector::Phase;
    if (b->phase == P::kSeated || b->phase == P::kWaiting || b->phase == P::kBite || b->phase == P::kFight ||
        b->phase == P::kAfter) {
      CHECK(a->seat == b->seat);
    }
    if (b->phase == P::kWaiting) CHECK(a->fsm == fc::net::OtherFsm::kCast);
    if (b->phase == P::kBite) CHECK(a->fsm == fc::net::OtherFsm::kBite);
    if (b->phase == P::kFight) CHECK(a->fsm == fc::net::OtherFsm::kHookSet);
    if (b->phase == P::kWalkSeat || b->phase == P::kWalkOut || b->phase == P::kWalkWander) {
      CHECK(a->fsm == fc::net::OtherFsm::kWalk);
      CHECK(a->target.x == b->tx);
      CHECK(a->target.z == b->tz);
    }
  }
}

TEST_CASE("world.bots_yield_seat_to_player", "[world][assets]") {
  const fs::path dir = temp_profile("bots_yield");
  WorldService w(bot_config(dir, 3));
  std::string err;
  REQUIRE(w.load(err));
  BotClient bc(w);
  HeadlessClient& c = bc.c;
  enter_world(c, "Taker");
  // Wait until a bot walks to a chair, then ask for that chair.
  const BotDirector::Bot* walker = nullptr;
  for (int i = 0; i < kFps * 300 && !walker; ++i) {
    c.frame(1);
    for (const auto* b : w.bots().bots(0)) {
      if (b->phase == BotDirector::Phase::kWalkSeat && b->timer > 0.5) walker = b;
    }
  }
  REQUIRE(walker != nullptr);
  const std::int32_t bot_id = walker->id;
  const int seat = walker->seat;
  REQUIRE(w.fishing().seat_holder(0, seat) == bot_id);
  REQUIRE(fc::net::send_take_chair(c.net_, seat) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(c.g_.fishing.take_chair_status == 1);
  CHECK(w.fishing().seat_holder(0, seat) == c.g_.my_object_id);
  CHECK(w.bots().stats().yields == 1);
  c.frame(kFps * 120);
  for (const Seen& s : bc.seen) {
    if (s.name == "TakeChairNotify") CHECK(s.value != seat);
  }
  // A seated bot's chair is refused (TakeChairReply 0, GAMEIN 0x15).
  REQUIRE(fc::net::send_rise_chair(c.net_) == fc::net::SendResult::kSent);
  c.frame(2);
  int bot_seat = -1;
  for (const auto* b : w.bots().bots(0)) {
    if (b->phase == BotDirector::Phase::kWaiting || b->phase == BotDirector::Phase::kSeated) bot_seat = b->seat;
  }
  REQUIRE(bot_seat >= 0);
  REQUIRE(fc::net::send_take_chair(c.net_, bot_seat) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(c.g_.fishing.take_chair_status == 0);
}

TEST_CASE("world.presence_player_broadcast", "[world][assets]") {
  const fs::path dir = temp_profile("presence_player");
  WorldConfig cfg = bot_config(dir, 5);
  cfg.rules.bots.enabled = false;  // only the player and a second session
  WorldService w(std::move(cfg));
  std::string err;
  REQUIRE(w.load(err));
  BotClient bc(w);
  HeadlessClient& c = bc.c;
  enter_world(c, "Mover");
  const std::int32_t me = c.g_.my_object_id;

  // A second session on the same map (a listener in the world's presence, as a second
  // connected client would be).
  std::vector<std::unique_ptr<fc::net::Message>> got;
  auto listener = [&](const fc::net::Message& m) {
    std::vector<std::uint8_t> frame;
    REQUIRE(fc::net::encode_frame(m, frame));
    REQUIRE_FALSE(fc::test::check_frame(frame).has_value());
    auto copy = fc::net::msg::find_message_info(m.get_name())->create();
    fc::net::StreamReader r(std::span<const std::uint8_t>(frame).subspan(4));
    REQUIRE(copy->deserialize(r));
    got.push_back(std::move(copy));
  };
  fc::world::PcRecord other;
  other.object_id = 777;
  other.map = 0;
  other.name = "Second";
  other.x = 40, other.z = 80;
  w.presence().enter(other, listener);
  c.frame(1);
  REQUIRE(got.size() == 1);  // the player as an AddPCNotify
  auto* add = dynamic_cast<msg::AddPCNotify*>(got[0].get());
  REQUIRE(add);
  CHECK(add->object_id == me);
  CHECK(add->name == "Mover");
  CHECK(add->x == w.rules().map(0)->spawn_x);
  CHECK(add->y == w.rules().map(0)->spawn_z);  // wire slot 2 = z
  CHECK(add->equipment.size() == 4);           // the worn starter kit
  // The player in the second session's client:
  REQUIRE(bc.others.find(777) != nullptr);  // the player's client got the listener's AddPC
  got.clear();

  // Walk: MoveReq / MoveCompleteReq -> MoveNotify / MoveCompleteNotify (O1-BUG-3 fixed).
  const auto& seats = *w.fishing().seats_of(0);
  const auto& chair = seats[1];
  const fc::net::Vec3 from{47.93f, 0.17f, 82.83f}, to{chair.x, chair.y, chair.z};
  REQUIRE(fc::net::send_move(c.net_, from, to) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(fc::net::send_take_chair(c.net_, chair.seat) == fc::net::SendResult::kSent);
  REQUIRE(fc::net::send_move_complete(c.net_, to) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(w.state_json()["player"]["pos"][0].get<float>() == chair.x);
  CHECK(w.state_json()["player"]["pos"][1].get<float>() == chair.z);
  REQUIRE(fc::net::send_fishing_ready(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(fc::net::send_throw_cork(c.net_, chair.x + 4.0f, chair.z - 6.0f, 2.4f) == fc::net::SendResult::kSent);
  c.frame(1);
  msg::FightingMotionTrade mo;
  mo.object_id = me;
  mo.motion = 9;
  REQUIRE(fc::net::send_fighting_motion_trade(c.net_, mo) == fc::net::SendResult::kSent);
  c.frame(1);
  std::vector<std::string> names;
  for (const auto& m : got) names.emplace_back(m->get_name());
  const std::vector<std::string> expected = {"MoveNotify", "TakeChairNotify", "MoveCompleteNotify",
                                             "FishingReadyNotify", "ThrowCorkNotify", "FightingMotionTrade"};
  CHECK(names == expected);
  auto* mv = dynamic_cast<msg::MoveNotify*>(got[0].get());
  REQUIRE(mv);
  CHECK(mv->object_id == me);
  CHECK(mv->x1 == from.x);  // relayed as sent: (x, z, height) twice
  CHECK(mv->y1 == from.z);
  CHECK(mv->x2 == to.x);
  CHECK(mv->y2 == to.z);
  CHECK(mv->z2 == to.y);
  CHECK(mv->mode == 1);

  // A third session arriving now learns the player is seated with the cork out (PCState 2).
  std::vector<std::string> late;
  std::vector<std::unique_ptr<fc::net::Message>> late_msgs;
  fc::world::PcRecord third;
  third.object_id = 778;
  third.map = 0;
  third.name = "Third";
  third.x = 41, third.z = 80;
  w.presence().enter(third, [&](const fc::net::Message& m) {
    late.emplace_back(m.get_name());
    std::vector<std::uint8_t> frame;
    REQUIRE(fc::net::encode_frame(m, frame));
    auto copy = fc::net::msg::find_message_info(m.get_name())->create();
    fc::net::StreamReader r(std::span<const std::uint8_t>(frame).subspan(4));
    REQUIRE(copy->deserialize(r));
    late_msgs.push_back(std::move(copy));
  });
  // In entry order: the player (AddPC + PCState), then 777 (standing: AddPC only).
  CHECK(late == std::vector<std::string>{"AddPCNotify", "PCStateNotify", "AddPCNotify"});
  REQUIRE(late_msgs.size() == 3);
  auto* st = dynamic_cast<msg::PCStateNotify*>(late_msgs[1].get());
  REQUIRE(st);
  CHECK(st->object_id == me);
  CHECK(st->state == 2);
  CHECK(st->f2 == chair.seat);
  CHECK(st->x == chair.x + 4.0f);
  CHECK(st->z == chair.z - 6.0f);

  // Leaving: DeleteObjectNotify to the others.
  got.clear();
  REQUIRE(fc::net::send_zone_exit_req(c.net_, msg::ZoneExitReq{}) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE_FALSE(got.empty());
  auto* del = dynamic_cast<msg::DeleteObjectNotify*>(got.back().get());
  REQUIRE(del);
  CHECK(del->object_id == me);
}

TEST_CASE("world.bots_deterministic", "[world][assets]") {
  auto run = [](std::uint64_t seed) {
    const fs::path dir = temp_profile("bots_det_" + std::to_string(seed));
    WorldService w(bot_config(dir, seed));
    std::string err;
    REQUIRE(w.load(err));
    fc::test::Fnv64 h;
    std::uint64_t n = 0;
    w.set_frame_tap([&](const std::string& link, std::span<const std::uint8_t> f) {
      if (link != "game") return;
      h.bytes(f.data(), f.size());
      ++n;
    });
    BotClient bc(w);
    enter_world(bc.c, "Same");
    bc.c.frame(kFps * 240);
    std::printf("bots_deterministic: seed %llu -> %llu frames, hash 0x%016llX\n", static_cast<unsigned long long>(seed),
                static_cast<unsigned long long>(n), static_cast<unsigned long long>(h.h));
    return h.h;
  };
  const auto a = run(11), b = run(11), c = run(12);
  CHECK(a == b);
  CHECK(a != c);
}
