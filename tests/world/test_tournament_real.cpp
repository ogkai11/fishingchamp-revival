// L4 acceptance (ctest -L world; also labelled assets: the real TournamentMap chairs and terrain,
// FISH.FOB, TXTDATA ;TournamentName and GAMEINMESSAGE from the install).
//
//   world.tournament_logic         the ported client logic: rank sort per mode, the integer quarter
//                                  TMTFinishNotify taking scores by position
//   world.tournament_real          a headless session enters the Tournament map, sees the hosted
//                                  room announced, lists, reviews, joins, gets ready; the bot room
//                                  master starts; the player and the bots fish (W4 rules, L6 bots);
//                                  every counted catch is followed by TMTRankNotify AFTER the catch's
//                                  own messages; time runs out; TMTFinishNotify carries the prizes
//                                  of the pot rule; the gold and the tournament log persist across a
//                                  restart; every frame decodes cleanly
//   world.tournament_player_room   the player's own room: refusals (start before 2 users / before
//                                  ready), bots joining and getting ready, kick (and the master
//                                  cannot be kicked), start by the master, leave -> room closed
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "fishing_test_support.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/fishing_handlers.h"
#include "fl_network/handlers/tmt_handlers.h"
#include "fl_network/packet_manager.h"
#include "fl_network/stream.h"
#include "headless_client.h"
#include "world/bots.h"
#include "world/tournament.h"
#include "world/world_service.h"

namespace fs = std::filesystem;
namespace msg = fc::net::msg;
using fc::test::HeadlessClient;
using fc::test::real_data;
using fc::test::real_vfs;
using fc::world::WorldConfig;
using fc::world::WorldService;

namespace {

constexpr int kTournamentMap = 10;

fs::path temp_profile(const std::string& name) {
  const fs::path dir = fs::temp_directory_path() / "fc_world_tests" / name;
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  return dir;
}

WorldConfig real_config(const fs::path& dir, std::uint64_t seed) {
  WorldConfig cfg;
  cfg.save_file = dir / "profile.json";
  cfg.now = [] { return static_cast<std::time_t>(1180699200); };
  cfg.data = &real_data();
  cfg.seats = fc::world::flm_seat_source(real_vfs());
  cfg.bot_maps = fc::world::flm_bot_map_source(real_vfs());
  cfg.rules.fixed_time = true;
  cfg.rules.fixed_hour = 12;
  cfg.rules.fixed_minute = 0;
  // A 5-minute tournament lasts 2 minutes of world time here (A-L4-05: the length is a rule).
  cfg.rules.tournament.seconds_per_minute = 24.0;
  cfg.seed = seed;
  return cfg;
}

void enter_tournament_map(HeadlessClient& c, const std::string& name, bool create) {
  REQUIRE(c.connect_login());
  c.frame(3);
  REQUIRE(c.click_slot(kTournamentMap));
  c.frame(3);
  if (create) {
    msg::CharCreateReq req;
    req.avatar_slot_1to4 = 2;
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
  REQUIRE(c.g_.channels[0].map_index == kTournamentMap);
}

std::vector<std::string> since(const std::vector<std::string>& v, std::size_t from) {
  return std::vector<std::string>(v.begin() + static_cast<std::ptrdiff_t>(std::min(from, v.size())), v.end());
}

// Only the TMT* messages (the bots' presence notifies interleave with them).
std::vector<std::string> tmt_only(const std::vector<std::string>& v) {
  std::vector<std::string> out;
  for (const auto& n : v) {
    if (n.rfind("TMT", 0) == 0) out.push_back(n);
  }
  return out;
}

std::ptrdiff_t index_of(const std::vector<std::string>& v, const std::string& name, std::size_t from = 0) {
  for (std::size_t i = from; i < v.size(); ++i) {
    if (v[i] == name) return static_cast<std::ptrdiff_t>(i);
  }
  return -1;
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

// A free chair of the Tournament map (not held by a bot) for the player.
int free_seat(WorldService& w) {
  const auto& seats = w.fishing().seats_of(kTournamentMap);
  REQUIRE(seats.has_value());
  int seat = -1;
  for (const auto& s : *seats) {
    if (seat < 0 && w.fishing().seat_holder(kTournamentMap, s.seat) == 0) seat = s.seat;
  }
  REQUIRE(seat >= 0);
  return seat;
}

// The prize rule of docs/tournament_rules.md §5, recomputed independently from the final order.
std::vector<std::int32_t> expected_prizes(const fc::world::TournamentRules& t, std::int64_t pot, std::int32_t fee,
                                          const std::vector<int>& counts) {
  const int n = static_cast<int>(counts.size());
  int with = 0;
  for (int c : counts) with += c > 0 ? 1 : 0;
  std::vector<std::int32_t> p(static_cast<std::size_t>(n), 0);
  if (with == 0) {
    std::fill(p.begin(), p.end(), fee);
    return p;
  }
  const int paid = std::min({n, static_cast<int>(t.prize_shares.size()), with});
  double sum = 0;
  for (int i = 0; i < paid; ++i) sum += t.prize_shares[static_cast<std::size_t>(i)];
  std::int64_t given = 0;
  for (int i = 0; i < paid; ++i) {
    p[static_cast<std::size_t>(i)] = static_cast<std::int32_t>(std::floor(pot * t.prize_shares[static_cast<std::size_t>(i)] / sum));
    given += p[static_cast<std::size_t>(i)];
  }
  p[0] += static_cast<std::int32_t>(pot - given);
  return p;
}

}  // namespace

TEST_CASE("world.tournament_logic", "[world]") {
  fc::net::GameGlobals g;
  struct App final : fc::net::ClientApp {
    int state() const override { return 7; }
    void set_state(int) override {}
    void state_tick() override {}
    int return_state() const override { return 0; }
    void set_login_expected(bool) override {}
    void set_game_expected(bool) override {}
    void start_clock(int, int) override {}
    void ui_broadcast(std::uint32_t, int, int, int) override {}
    bool connect_login() override { return true; }
    bool connect_game(const std::string&, std::uint32_t) override { return true; }
  } app;
  // divides as integers before the float: every rank below the count is quarter 1.
  CHECK(fc::net::tmt_quartile(1, 4) == 1);
  CHECK(fc::net::tmt_quartile(3, 4) == 1);
  CHECK(fc::net::tmt_quartile(4, 4) == 4);
  // Users -> ranks at the start, then updates sorted by the room mode.
  g.tmt.room.mode = 2;  // most fish: sorted by the count
  fc::net::tmt_user_add(g.tmt, "A", 3, 2);
  fc::net::tmt_user_add(g.tmt, "B", 1, 0);
  fc::net::tmt_user_add(g.tmt, "C", 2, 0);
  fc::net::tmt_set_started(g, app, 1);
  REQUIRE(g.tmt.ranks.size() == 3);
  CHECK(g.tmt.ranks[0].grade_index == 2);
  fc::net::tmt_rank_update(g, app, nullptr, "C", 99.0f, 1);
  fc::net::tmt_rank_update(g, app, nullptr, "B", 10.0f, 2);
  CHECK(g.tmt.ranks[0].name == "B");
  CHECK(g.tmt.ranks[1].name == "C");
  CHECK(g.tmt.ranks[2].name == "A");
  CHECK(g.tmt.ranks[2].rank == 3);
  // A name that is not ranked yet is not added (only replaces rows).
  fc::net::tmt_rank_update(g, app, nullptr, "Z", 5.0f, 9);
  CHECK(g.tmt.ranks.size() == 3);
  g.tmt.room.mode = 1;  // biggest fish: by the f32
  fc::net::tmt_rank_update(g, app, nullptr, "A", 50.0f, 1);
  CHECK(g.tmt.ranks[0].name == "C");
  CHECK(g.tmt.ranks[1].name == "A");
}

TEST_CASE("world.tournament_real", "[world][assets]") {
  const fs::path dir = temp_profile("tournament_real");
  std::vector<std::vector<std::uint8_t>> frames;
  std::int32_t final_gold = 0;
  std::int32_t my_prize = -1;
  {
    WorldService w(real_config(dir, 7));
    std::string err;
    REQUIRE(w.load(err));
    w.set_frame_tap([&frames](const std::string&, std::span<const std::uint8_t> f) { frames.emplace_back(f.begin(), f.end()); });
    HeadlessClient c(w, &real_data());
    enter_tournament_map(c, "Champ", true);
    c.frame(2);

    // Announce: the hosted room on entry (room list + the creation line).
    const auto& t = w.rules().tournament;
    REQUIRE(index_of(c.received_, "TMTCreateNotify") >= 0);
    REQUIRE(c.g_.tmt.rooms.size() == 1);
    const std::int32_t room = c.g_.tmt.rooms[0].id;
    CHECK(c.g_.tmt.rooms[0].name == "Let's get fishin'!");  // TXTDATA ;TournamentName 0
    CHECK(c.g_.tmt.rooms[0].state == 0);
    REQUIRE_FALSE(c.chat_lines_.empty());
    CHECK(c.chat_lines_.back() == "Marlin created a new tournament room right now.");
    CHECK(w.bots().bots(kTournamentMap).size() == 3);  // the three bot members are on the map
    CHECK(c.g_.player.info.gold == 1000);

    // List, review, join (password-less), ready.
    std::size_t from = c.received_.size();
    REQUIRE(fc::net::tmt_list(c.net_) == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(since(c.received_, from) == std::vector<std::string>{"TMTListNotify"});
    REQUIRE(fc::net::tmt_review(c.net_, c.g_, room) == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(c.g_.tmt.review.owner == "Marlin");
    CHECK(c.g_.tmt.review.minutes == 5);
    CHECK(c.g_.tmt.review.fee == 100);
    CHECK(c.g_.tmt.review.level_index == 9);  // -1 (no limit) -> 9, as stores it
    CHECK(c.g_.tmt.review.mode == 1);
    from = c.received_.size();
    REQUIRE(fc::net::tmt_join_room(c.net_, c.g_, 0, "") == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(since(c.received_, from) == std::vector<std::string>{"TMTJoinReply", "TMTUsersNotify"});
    CHECK(c.g_.tmt.join_status == 1);
    CHECK(c.g_.tmt.room.id == room);
    CHECK(c.g_.tmt.room.owner == "Marlin");
    CHECK(c.g_.tmt.room.max_users == 5);
    CHECK(c.g_.tmt.game_mode == 1);
    REQUIRE(c.g_.tmt.users.size() == 4);
    CHECK(c.g_.tmt.users[0].ready == 2);
    CHECK(c.g_.tmt.users[3].name == "Champ");
    CHECK(c.g_.tmt.users[3].ready == 0);
    // Nothing starts while the player is not ready.
    c.frame(60 * 8);
    CHECK(c.g_.tmt.start_notifies == 0);
    from = c.received_.size();
    REQUIRE(fc::net::tmt_ready(c.net_, 1) == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(since(c.received_, from) == std::vector<std::string>{"TMTReadyNotify"});
    CHECK(c.g_.tmt.users[3].ready == 1);
    // The bot room master starts host_start_delay_s later: the fee is taken, then StartNotify.
    from = c.received_.size();
    for (int i = 0; i < 60 * 7 && c.g_.tmt.start_notifies == 0; ++i) c.frame(1);
    REQUIRE(c.g_.tmt.start_notifies == 1);
    {
      const auto got = since(c.received_, from);
      const auto gold_i = index_of(got, "UpdateGoldNotify"), start_i = index_of(got, "TMTStartNotify");
      REQUIRE(gold_i >= 0);
      REQUIRE(start_i > gold_i);
    }
    CHECK(c.g_.player.info.gold == 900);
    CHECK(c.g_.tmt.started == 1);
    CHECK(c.g_.tmt.ranks.size() == 4);
    CHECK(std::find(c.chat_.begin(), c.chat_.end(), 0x32) != c.chat_.end());  // "The tournament has started."
    CHECK(c.g_.tmt.clock_running);
    CHECK(c.g_.tmt.clock_left == 300.0f);

    // Fish until the time is up. Every catch of mine: FightingFinishReply, then its gold/exp
    // messages, then TMTRankNotify (flushed at the end of the world frame).
    const int seat = free_seat(w);
    REQUIRE(fc::net::send_take_chair(c.net_, seat) == fc::net::SendResult::kSent);
    c.frame(1);
    REQUIRE(c.g_.fishing.seated);
    REQUIRE(fc::net::send_fishing_ready(c.net_) == fc::net::SendResult::kSent);
    c.frame(1);
    const auto& seats = *w.fishing().seats_of(kTournamentMap);
    const auto st = std::find_if(seats.begin(), seats.end(), [seat](const auto& s) { return s.seat == seat; });
    REQUIRE(st != seats.end());
    int my_catches = 0, ordered = 0, bot_rank_updates_seen = 0;
    while (c.g_.tmt.finishes == 0) {
      const int bites = c.g_.fishing.bite_count;
      REQUIRE(fc::net::send_throw_cork(c.net_, st->x + 4.0f, st->z + 4.0f, 2.4f) == fc::net::SendResult::kSent);
      c.frame(1);
      for (int i = 0; i < 60 * 22 && c.g_.fishing.bite_count == bites && c.g_.tmt.finishes == 0; ++i) c.frame(1);
      if (c.g_.tmt.finishes != 0) break;
      REQUIRE(c.g_.fishing.bite_count == bites + 1);
      REQUIRE(fc::net::send_strike(c.net_, c.g_, true) == fc::net::SendResult::kSent);
      c.frame(1);
      if (c.g_.tmt.finishes != 0) break;
      const int my_row_before = fc::net::tmt_my_rank_index(c.g_);
      REQUIRE(my_row_before >= 0);
      const int count_before = c.g_.tmt.ranks[static_cast<std::size_t>(my_row_before)].count;
      from = c.received_.size();
      REQUIRE(fc::net::send_fighting_finish(c.net_, c.g_, true, static_cast<std::uint32_t>(c.g_.fishing.fish_id), 50) ==
              fc::net::SendResult::kSent);
      c.frame(1);
      const auto got = since(c.received_, from);
      const auto fin = index_of(got, "FightingFinishReply");
      REQUIRE(fin == 0);
      const auto exp = index_of(got, "UpdateExpNotify");
      const auto rank = index_of(got, "TMTRankNotify");
      if (c.g_.tmt.finishes != 0 && rank < 0) break;  // the catch landed after the end
      REQUIRE(rank > fin);
      REQUIRE(exp > fin);
      CHECK(rank > exp);  // the ranking update follows the catch's own messages
      ++ordered;
      ++my_catches;
      const int mine = fc::net::tmt_my_rank_index(c.g_);
      REQUIRE(mine >= 0);
      CHECK(c.g_.tmt.ranks[static_cast<std::size_t>(mine)].count == count_before + 1);
      CHECK(c.g_.tmt.ranks[static_cast<std::size_t>(mine)].score >= c.g_.fishing.last_catch.length_cm - 0.01f);
      c.frame(2);
    }
    REQUIRE(c.g_.tmt.finishes == 1);
    bot_rank_updates_seen = c.g_.tmt.rank_updates - ordered;
    std::printf("tournament_real: %d catches of mine, %d bot rank updates, %d rank updates in all\n", my_catches,
                bot_rank_updates_seen, c.g_.tmt.rank_updates);
    CHECK(my_catches >= 2);
    CHECK(bot_rank_updates_seen >= 1);  // the bots' catches are scored too

    // The result: TMTFinishNotify then my prize (UpdateGoldNotify); the client's rows carry it.
    REQUIRE(!w.tournament().results().empty());
    const auto& res = w.tournament().results().back();
    REQUIRE(res.lines.size() == 4);
    CHECK(res.pot == 400);
    std::vector<int> counts;
    for (const auto& l : res.lines) counts.push_back(l.count);
    for (std::size_t i = 1; i < res.lines.size(); ++i) CHECK(res.lines[i - 1].score >= res.lines[i].score);  // mode 1
    const auto want = expected_prizes(t, res.pot, 100, counts);
    std::int64_t paid = 0;
    for (std::size_t i = 0; i < res.lines.size(); ++i) {
      INFO("rank " << res.lines[i].rank << " " << res.lines[i].name);
      CHECK(res.lines[i].prize == want[i]);
      paid += res.lines[i].prize;
      if (res.lines[i].player) my_prize = res.lines[i].prize;
      // The client rows: same order, the prize of that rank.
      REQUIRE(i < c.g_.tmt.ranks.size());
      CHECK(c.g_.tmt.ranks[i].rank == res.lines[i].rank);
      CHECK(c.g_.tmt.ranks[i].name == res.lines[i].name);
      CHECK(c.g_.tmt.ranks[i].prize == res.lines[i].prize);
    }
    CHECK(paid == res.pot);
    REQUIRE(my_prize >= 0);
    for (const auto& l : res.lines) {
      std::printf("  %d. %-8s %7.2f cm  %d fish  prize %d%s\n", l.rank, l.name.c_str(), l.score, l.count, l.prize,
                  l.player ? "  (player)" : "");
    }
    const auto fin_i = index_of(c.received_, "TMTFinishNotify");
    REQUIRE(fin_i >= 0);
    CHECK(index_of(c.received_, "UpdateGoldNotify", static_cast<std::size_t>(fin_i)) > fin_i);
    CHECK(c.g_.tmt.started == 0);
    CHECK(std::find(c.chat_.begin(), c.chat_.end(), 0x33) != c.chat_.end());  // "The tournament has ended."
    // The ready marks are reset: the room master 2, everyone else 0.
    for (const auto& u : c.g_.tmt.users) CHECK(u.ready == (u.name == "Marlin" ? 2 : 0));
    final_gold = c.g_.player.info.gold;
    const auto ch = w.state_json()["char"];
    CHECK(ch["gold"].get<std::int32_t>() == final_gold);
    CHECK(ch["tournaments"]["played"] == 1);
    CHECK(ch["tournaments"]["last"]["prize"] == my_prize);
    CHECK(ch["tournaments"]["fees_paid"] == 100);
    // The gold is 900 + the prize + whatever the catches paid (catch_gold "none": nothing).
    CHECK(final_gold == 900 + my_prize);

    // Leave: the hosted room stays for the next visit; the bots stay members.
    REQUIRE(fc::net::tmt_exit(c.net_, c.g_, c) == fc::net::SendResult::kSent);
    c.frame(2);
    CHECK(c.g_.tmt.game_mode == 0);
    CHECK(w.state_json()["tournament"]["player_room"].is_null());
    CHECK(w.state_json()["tournament"]["rooms"][0]["members"].size() == 3);
  }
  // Every frame of the run decodes cleanly with the client codec.
  const auto seen = decode_all(frames);
  for (const char* n : {"TMTCreateNotify", "TMTListNotify", "TMTReviewReply", "TMTJoinReply", "TMTUsersNotify",
                        "TMTReadyNotify", "TMTStartNotify", "TMTRankNotify", "TMTFinishNotify", "AddPCNotify"}) {
    INFO(n);
    CHECK(seen.count(n) == 1);
  }
  // Persisted: a new world on the same profile.json sees the gold and the tournament log.
  {
    WorldService w(real_config(dir, 7));
    std::string err;
    REQUIRE(w.load(err));
    const auto chars = w.state_json()["chars"];
    REQUIRE(chars.size() == 1);
    CHECK(chars[0]["gold"].get<std::int32_t>() == final_gold);
    CHECK(chars[0]["tournaments"]["played"] == 1);
    CHECK(chars[0]["tournaments"]["last"]["prize"] == my_prize);
    CHECK(chars[0]["tournaments"]["last"]["participants"] == 4);
  }
}

TEST_CASE("world.tournament_player_room", "[world][assets]") {
  const fs::path dir = temp_profile("tournament_player_room");
  std::vector<std::vector<std::uint8_t>> frames;
  {
    WorldService w(real_config(dir, 3));
    std::string err;
    REQUIRE(w.load(err));
    w.set_frame_tap([&frames](const std::string&, std::span<const std::uint8_t> f) { frames.emplace_back(f.begin(), f.end()); });
    HeadlessClient c(w, &real_data());
    enter_tournament_map(c, "Host", true);
    c.frame(2);
    // Create: "most fish", 5 minutes, 3 users, 100 ping, no level limit, a password.
    std::size_t from = c.received_.size();
    REQUIRE(fc::net::tmt_create_room(c.net_, c.g_, c, "Bring it!", "pw", 9, 3, 5, 100, 2) == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(since(c.received_, from) == std::vector<std::string>{"TMTCreateReply", "TMTCreateNotify"});
    CHECK(c.g_.tmt.create_status == 1);
    CHECK(c.g_.tmt.game_mode == 1);
    REQUIRE(c.g_.tmt.users.size() == 1);
    CHECK(c.g_.tmt.users[0].ready == 2);
    CHECK(c.g_.tmt.room.owner == "Host");
    const std::int32_t mine = c.g_.tmt.created_room_id;
    REQUIRE(mine > 0);
    auto rooms = w.state_json()["tournament"]["rooms"];
    bool found = false;
    for (const auto& r : rooms) {
      if (r["id"] == mine) {
        found = true;
        CHECK(r["private"] == true);
        CHECK(r["mode"] == 2);
        CHECK(r["max_users"] == 3);
      }
    }
    REQUIRE(found);
    // Start alone: the client refuses by itself (GAMEIN 0x2D, nothing sent).
    CHECK(fc::net::tmt_start(c.net_, c.g_, c) == fc::net::SendResult::kNotConnected);
    CHECK(c.chat_.back() == 0x2D);
    // Two bots join (TMTJoinNotify) and get ready (TMTReadyNotify).
    for (int i = 0; i < 60 * 30 && c.g_.tmt.users.size() < 3; ++i) c.frame(1);
    REQUIRE(c.g_.tmt.users.size() == 3);
    CHECK(c.chat_lines_.back().find(" is participating in the tournament.") != std::string::npos);
    // Kick: the room master cannot be kicked (box 0x31); a bot can (ExitNotify reason 1).
    REQUIRE(fc::net::tmt_purge(c.net_, "Host") == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(c.g_.tmt.purge_status == 4);
    const std::string kicked = c.g_.tmt.users[2].name;
    from = c.received_.size();
    REQUIRE(fc::net::tmt_purge(c.net_, kicked) == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(tmt_only(since(c.received_, from)) == std::vector<std::string>{"TMTPurgeReply", "TMTExitNotify"});
    CHECK(c.g_.tmt.purge_status == 1);
    CHECK(c.g_.tmt.users.size() == 2);
    CHECK(c.chat_lines_.back() == kicked + " was kicked from the room by the room master.");
    // Before the remaining bot is ready: StartReply 5 (GAMEIN 0x35) - or it is ready already.
    if (c.g_.tmt.users[1].ready == 0) {
      REQUIRE(fc::net::tmt_start(c.net_, c.g_, c) == fc::net::SendResult::kSent);
      c.frame(1);
      CHECK(c.g_.tmt.start_status == 5);
      CHECK(c.chat_.back() == 0x35);
    }
    for (int i = 0; i < 60 * 10 && c.g_.tmt.users[1].ready == 0; ++i) c.frame(1);
    REQUIRE(c.g_.tmt.users[1].ready == 1);
    from = c.received_.size();
    REQUIRE(fc::net::tmt_start(c.net_, c.g_, c) == fc::net::SendResult::kSent);
    c.frame(1);
    {
      const auto got = since(c.received_, from);
      REQUIRE(got.size() >= 3);
      CHECK(got[0] == "TMTStartReply");
      CHECK(index_of(got, "UpdateGoldNotify") > 0);
      CHECK(index_of(got, "TMTStartNotify") > index_of(got, "UpdateGoldNotify"));
    }
    CHECK(c.g_.tmt.start_status == 1);
    CHECK(c.g_.tmt.ranks.size() == 2);
    // Leaving during the tournament: the fee is gone, the room (no humans left) is closed.
    from = c.received_.size();
    REQUIRE(fc::net::tmt_exit(c.net_, c.g_, c) == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(tmt_only(since(c.received_, from)) == std::vector<std::string>{"TMTDeleteNotify"});
    CHECK(c.g_.player.info.gold == 900);
    rooms = w.state_json()["tournament"]["rooms"];
    for (const auto& r : rooms) CHECK(r["id"] != mine);
    // Join refusal on the hosted room: it has no password, so "nope" is wrong (status 3: the
    // client opens its password box 0x2082411).
    REQUIRE(fc::net::tmt_list(c.net_) == fc::net::SendResult::kSent);
    c.frame(1);
    REQUIRE(!c.g_.tmt.rooms.empty());
    REQUIRE(fc::net::tmt_join_room(c.net_, c.g_, 0, "nope") == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(c.g_.tmt.join_status == 3);
  }
  decode_all(frames);
}

// L4c: every refusal code of the TMT replies the tournament windows can meet, through the real
// handlers on a session in the Tournament map: the chat line (GAMEINMESSAGE id) or the
// box / frame the client shows, with the real GAMEINMESSAGE texts. The codes the offline world can
// produce run for real in tests/scenarios/l4c_tournament_*.fcs; this covers all of them.
TEST_CASE("world.l4c_refusal_texts", "[world][assets]") {
  const fs::path dir = temp_profile("l4c_refusals");
  WorldService w(real_config(dir, 7));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  enter_tournament_map(c, "Champ", true);
  c.frame(2);
  REQUIRE(c.g_.tmt.rooms.size() == 1);
  const auto& gamein = real_data().gamein;
  auto inject = [&c](fc::net::Message& m) { c.net_.packets().execute(c.net_.game(), m); };
  struct Want {
    int chat = -1;               // GAMEINMESSAGE id of the chat line, -1 = none
    std::uint32_t ui = 0;        // a UI message shown instead (a = 2)
    int ui_b = 0;
  };
  auto check = [&](const char* what, int code, const Want& want, auto&& send) {
    INFO(what << " " << code);
    const std::size_t chats = c.chat_.size(), uis = c.ui_.size();
    send();
    if (want.chat >= 0) {
      REQUIRE(c.chat_.size() == chats + 1);
      CHECK(c.chat_.back() == want.chat);
      CHECK_FALSE(std::string(gamein.text(static_cast<std::size_t>(want.chat))).empty());
    } else {
      CHECK(c.chat_.size() == chats);
    }
    if (want.ui != 0) {
      bool seen = false;
      for (std::size_t i = uis; i < c.ui_.size(); ++i) seen |= c.ui_[i].msg == want.ui && c.ui_[i].a == 2 && c.ui_[i].b == want.ui_b;
      CHECK(seen);
      if (want.ui == 0x2089000) CHECK_FALSE(std::string(gamein.text(static_cast<std::size_t>(want.ui_b))).empty());
    }
  };
  // TMTJoinReply: 2 / 7 in progress, 3 the wrong-password frame 0x2082411, 4 full,
  // 5 ping, 6 in progress (+ the row turns "playing"), 8 level.
  const std::pair<int, Want> join[] = {{2, {0x2A}}, {3, {-1, 0x2082411, 0}}, {4, {0x29}}, {5, {0x22}},
                                       {6, {0x2A}}, {7, {0x2A}}, {8, {0x45}}};
  for (const auto& [code, want] : join) {
    check("TMTJoinReply", code, want, [&, code = code] {
      msg::TMTJoinReply m;
      m.f0 = static_cast<std::uint8_t>(code);
      m.f1 = c.g_.tmt.rooms[0].id;
      inject(m);
    });
  }
  CHECK(c.g_.tmt.rooms[0].state == 2);  // case 6
  // TMTCreateReply: 2 in a room already, 3 ping.
  for (const auto& [code, want] : {std::pair<int, Want>{2, {0x2A}}, std::pair<int, Want>{3, {0x22}}}) {
    check("TMTCreateReply", code, want, [&, code = code] {
      msg::TMTCreateReply m;
      m.f0 = static_cast<std::uint8_t>(code);
      inject(m);
    });
  }
  // TMTStartReply: 0 a participant lacks ping, 2 in progress, 3 fewer than 2, 5 not ready.
  for (const auto& [code, want] : {std::pair<int, Want>{0, {0x36}}, std::pair<int, Want>{2, {0x2A}},
                                   std::pair<int, Want>{3, {0x2D}}, std::pair<int, Want>{5, {0x35}}}) {
    check("TMTStartReply", code, want, [&, code = code] {
      msg::TMTStartReply m;
      m.f0 = static_cast<std::uint8_t>(code);
      inject(m);
    });
  }
  // TMTPurgeReply: 4 the room master -> box 0x2089000 text 0x31.
  check("TMTPurgeReply", 4, Want{-1, 0x2089000, 0x31}, [&] {
    msg::TMTPurgeReply m;
    m.f0 = 4;
    inject(m);
  });
  // TMTInviteReply: 4 refused.
  check("TMTInviteReply", 4, Want{0x27}, [&] {
    msg::TMTInviteReply m;
    m.f0 = 4;
    inject(m);
  });
  // The create panel's own checks (case 8 -> net::tmt_create_room): no name -> box 0x2E,
  // fee above the gold -> box 0x30, a level limit below the player's level -> chat 0x3C.
  check("create panel", 0x2E, Want{-1, 0x2089000, 0x2E}, [&] {
    fc::net::tmt_create_room(c.net_, c.g_, c, "", "", 9, 5, 5, 10, 1);
  });
  check("create panel", 0x30, Want{-1, 0x2089000, 0x30}, [&] {
    fc::net::tmt_create_room(c.net_, c.g_, c, "Cup", "", 9, 5, 5, 100000, 1);
  });
  c.g_.player.info.level = 25;
  check("create panel", 0x3C, Want{0x3C}, [&] { fc::net::tmt_create_room(c.net_, c.g_, c, "Cup", "", 0, 5, 5, 10, 1); });
}
