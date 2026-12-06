// Tournaments against bots (phase L4): the server side of the original TMT* messages.
//
// The client side (handlers over the FLTournament data object, UI
// FlCTournament*) is ported in fl_network/handlers/tmt_handlers.*. The original server is gone;
// what it did is read from what the client sends and what its handlers do with the answers
// (docs/tournament_rules.md). A room on a tournament map (TXTDATA ;MapName 10 "TournamentMap"):
//
//   TMTListReq            -> TMTListNotify {id, name, 0 public | 1 private | 2 playing}
//   TMTReviewReq {id}     -> TMTReviewReply {owner, 1, max users, minutes, fee, level index, mode}
//   TMTCreateReq          -> TMTCreateReply {1, id} + TMTCreateNotify {id, name, private, owner}
//                            | {0 refused, 2 already in a room, 3 not enough ping}
//   TMTJoinReq {id, pw}   -> TMTJoinReply {1, id, owner, 1, max, minutes, fee, level idx, mode}
//                            + TMTUsersNotify {id, (name, grade, ready)...}
//                            | {3 password, 4 full, 5 ping, 6/2 playing, 7 refused, 8 level}
//   TMTReadyReq {v}       -> TMTReadyNotify {name, v}
//   TMTStartReq (owner)   -> TMTStartReply {1} + TMTStartNotify (fee paid: UpdateGoldNotify)
//                            | {0 a member lacks ping, 2 playing, 3 fewer than 2, 5 not ready}
//   TMTExitReq            -> TMTExitNotify {name, 0} to the others (+ TMTOwnerNotify / TMTDeleteNotify)
//   TMTPurgeReq {name}    -> TMTPurgeReply {1} + TMTExitNotify {name, 1} | {4 the owner, 0 none}
//   (a counted catch)     -> TMTRankNotify {name, score, count}   after the catch's own messages
//   (time is up)          -> TMTFinishNotify {(rank, name, prize)...} + UpdateGoldNotify (prize)
//
// Bots (world/bots.*, enlist) are the other participants: they sit on the map's chairs and land
// fish by the W4 rules; their catches count like the player's. Rules: data/world_rules.json
// "tournament" (world/tournament_rules.h), assumptions A-L4-xx.
#pragma once

#include <cstdint>
#include <ctime>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "fl_network/connection.h"
#include "fl_network/generated/messages.h"
#include "fl_network/message.h"
#include "fl_network/packet_manager.h"
#include "world/bot_rules.h"
#include "world/fishing_rules.h"
#include "world/profile.h"

namespace fc::data {
struct GameData;
}

namespace fc::world {

struct WorldRules;
class BotDirector;

struct TournamentHost {
  std::function<CharacterRecord*()> character;       // the selected character (null = none)
  std::function<void(const net::Message&)> send;     // to the player (game connection)
  std::function<void()> save;
  std::function<std::time_t()> now;
  std::function<int()> map;                          // map index of the zone, -1 outside
  std::function<void(const CharacterRecord&)> send_gold;  // UpdateGoldNotify
};

// TMTCreateReq / TMTJoinReply / TMTModifyRelay statuses and values the client handlers know.
enum class TmtJoin : std::uint8_t { kOk = 1, kPlaying = 2, kPassword = 3, kFull = 4, kPing = 5, kPlayingMark = 6, kRefused = 7, kLevel = 8 };

class TournamentService {
 public:
  enum class Phase { kWaiting, kPlaying };

  struct Member {
    std::string name;               // cp949
    bool player = false;
    std::int32_t bot_id = 0;        // BotDirector object id (0 = the player / no map data)
    int level = 1, grade = 1;
    std::uint8_t ready = 0;         // 0 not ready, 1 ready, 2 the room master
    double ready_in = -1;           // bot: seconds until it says ready (-1 = nothing pending)
    float best = 0, total = 0;      // cm (this tournament)
    int count = 0;
  };
  struct Room {
    std::int32_t id = 0;
    int map = -1;
    std::string name, password, owner;
    std::int32_t fee = 0;
    int level_limit = 255;          // 10..90, 255 = none
    int minutes = 5;
    std::uint8_t mode = 1;          // 1 biggest fish, 2 most fish, 3 total length
    int max_users = 5;
    bool hosted = false;            // the world's bot room (A-L4-02)
    Phase phase = Phase::kWaiting;
    double left_s = 0;              // playing: seconds left
    double start_in = -1;           // hosted: auto start countdown
    std::int64_t pot = 0;
    std::vector<Member> members;
    int bots_to_join = 0;           // player rooms: bots still to come
    double join_in = 0;
    int rounds = 0;                 // tournaments finished in this room
    Member* find(const std::string& n);
    const Member* find(const std::string& n) const;
    Member* player();
    bool is_private() const { return !password.empty(); }
  };

  // One finished tournament (the last ones are kept for state_json and tests).
  struct Result {
    std::int32_t room = 0;
    int mode = 0;
    struct Line {
      int rank = 0;
      std::string name;
      float score = 0;
      int count = 0;
      std::int32_t prize = 0;
      bool player = false;
    };
    std::vector<Line> lines;
    std::int64_t pot = 0;
  };

  TournamentService(const WorldRules& rules, const data::GameData* data, BotDirector& bots, std::uint64_t seed,
                    TournamentHost host);

  // Every TMT* request (C->S) on the game connection.
  void register_handlers(net::PacketManager& packets, std::function<bool(net::Connection&)> on_game);

  // ZoneJoin finished (after the world-entry pushes): on a tournament map the hosted room is
  // created (once) and announced with TMTCreateNotify.
  void enter_zone(int map);
  // ZoneExit / another map server / disconnect: the player leaves his room.
  void leave_zone();
  void tick(float dt);
  // Every message W4 sent the player: FightingFinishReply 1 is a catch (scored while playing).
  void on_fishing_sent(const net::Message& m);
  // Sends the rank notifies queued during this frame (after the catch's own messages).
  void flush();

  bool tournament_map(int map) const;
  const std::vector<Room>& rooms() const { return rooms_; }
  const std::vector<Result>& results() const { return results_; }
  nlohmann::json state_json() const;

  // Requests (public for tests that drive the service without a codec).
  void on_list();
  void on_review(std::int32_t id);
  void on_create(const std::string& name, const std::string& password, std::int32_t fee, int level_limit, int minutes,
                 std::uint8_t mode, int max_users);
  void on_join(std::int32_t id, const std::string& password);
  void on_ready(std::uint8_t v);
  void on_start();
  void on_exit();
  void on_purge(const std::string& name);

  static int level_index(int level_limit);  // TMTJoinReply / ReviewReply i16 (A-L4-07)

 private:
  Room* room_of_player();
  Room* room(std::int32_t id);
  Room& create_room(int map, const std::string& name, const std::string& password, const std::string& owner,
                    std::int32_t fee, int level_limit, int minutes, std::uint8_t mode, int max_users, bool hosted);
  Member make_bot_member(int map);
  void add_bot(Room& r, bool ready_later);
  void remove_member(Room& r, const std::string& name, std::uint8_t reason, bool tell_player);
  void delete_room(std::int32_t id);
  void start(Room& r);
  void finish(Room& r);
  void score(Room& r, Member& m, float length_cm);
  void send_rank(const Room& r, const Member& m);
  void send_to_player(const Room& r, const net::Message& m);  // only when the player is a member
  bool all_ready(const Room& r) const;
  bool can_afford(std::int32_t fee) const;
  double draw(const BotRange& r) { return rng_.uniform(r.lo, r.hi); }

  const WorldRules& rules_;
  const data::GameData* data_;
  BotDirector& bots_;
  WorldRng rng_;
  TournamentHost host_;
  std::vector<Room> rooms_;
  std::int32_t next_room_id_;
  int next_bot_name_ = 0;
  std::vector<net::msg::TMTRankNotify> pending_;  // rank notifies of this frame
  std::vector<Result> results_;
  int player_map_ = -1;
};

}  // namespace fc::world
