// The client's tournament state (phase L4): the FLTournament data object the TMT handlers write
// (constructor, methods; the handlers reach it through a global) and
// the few FLApp / MainGame / UI globals the handlers touch. Every member names the original
// offset (object offsets are relative to the FLTournament object) or address.
//
// Three vectors: the room list (0x48-byte rows), the users of my room (0x42-byte
// rows) and the ranking (0x58-byte rows). The room I am in is the block
// the room info of a room I look at (TMTReviewReply) is.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fc::net {

// One room list row (0x48 bytes; add, remove, state).
struct TmtRoomEntry {
  std::int32_t id = -1;
  std::string name;           // char[64]
  std::uint8_t state = 0;     // 0 public, 1 private (password), 2 in progress
};

// One user of my room (0x42 bytes; add, remove, ready).
struct TmtUser {
  std::string name;           // char[64]
  std::uint8_t grade = 0;     // (TMTJoinNotify / TMTUsersNotify i16; rank - 1)
  std::uint8_t ready = 0;     // 0 not ready, 1 ready, 2 room master
};

// One ranking row (0x58 bytes; put, remove, update + sort).
struct TmtRank {
  std::int32_t rank = 0;      // 1..n after a sort (0 while being built)
  std::string name;           // char[64]
  float score = 0.0f;         // TMTRankNotify f32 ("%.2fCm")
  std::int32_t prize = 0;     // TMTFinishNotify i32 ("%d" + STRINGDATA 0x17 " Ping")
  std::int32_t count = 0;     // TMTRankNotify i16 (mode 2 sorts and shows it)
  std::uint8_t grade_index = 0;  // user grade - 1 (TXTDATA ;PlayClass name)
  std::int32_t object_id = 0; // the avatar of that name (list), 0 = none
};

// The room I am in (set, reset, copy).
struct TmtRoomInfo {
  std::int32_t id = 0;            // (also from TMTCreateReply 1)
  std::int32_t f10 = 0;
  std::string name;               // char[64]
  std::uint8_t a54 = 0;           // (the create path stores 1; JoinReply) [I]
  std::uint8_t max_users = 0;     // shown as two digits; ModifyRelay stores an index
  std::uint16_t minutes = 0;      // the timer (minutes * 60 s)
  std::int32_t fee = 0;           // entry fee (ping)
  std::uint8_t f5c = 0;
  std::uint8_t mode = 0;          // 1 biggest fish, 2 most fish, 3 total length (TournamentRule)
  std::uint8_t is_private = 0;    // password set (create / ModifyRelay) or the list row byte (join)
  std::int32_t f60 = -1;
  std::string owner;              // char[64]
  std::uint8_t level_index = 0;   // 0..9, 9 = no limit (-1 from the server -> 9)
  std::uint8_t fa5 = 0;
};

// The room I am looking at (set, clear).
struct TmtReview {
  std::string owner;
  std::uint8_t a = 0;
  std::uint8_t max_users = 0;
  std::uint16_t minutes = 0;
  std::int32_t fee = 0;
  std::uint8_t level_index = 0;   // (-1 -> 9)
  std::uint8_t mode = 0;
};

// One avatar effect of a ranking update (my own avatar
// also plays sound effect `kind` through). Kinds: 0 first, 1..4 by quarter (4 also 5),
// 6 and 7 last.
struct TmtRankEffect {
  int kind = 0;
  std::int32_t object_id = 0;
};

struct TmtClient {
  std::vector<TmtRoomEntry> rooms;
  TmtRoomInfo room;
  std::vector<TmtUser> users;
  TmtReview review;
  std::int32_t started = 0;
  std::vector<TmtRank> ranks;
  std::int32_t selected_room = 0;    // room list row picked in the UI
  std::int32_t review_room_id = 0;   // (TMTDeleteNotify clears the review)
  std::int32_t list_frame = 0;       // (the room list is up)
  std::int32_t room_frame = 0;       // (my room's frame is up)
  std::int32_t f170 = 0;             // (set, get): the ranking frame is up

  // Globals of FL_2DUI / FLApp the handlers use.
  std::int32_t created_room_id = 0;  // of its object (TMTCreateReply 1 room id)
  std::uint32_t results_shown = 0;   // after TMTFinishNotify (shows it again)
  std::uint32_t timer_started = 0;   // (starts the clock once, clears it)
  int game_mode = 0;                 // MainGame (0 normal, 1 tournament)
  std::string password;              // (create panel / ModifyRelay)
  std::int32_t purge_target_index = -1;  // (sets -1; x8 cleared)
  std::int32_t invite_object_id = 0; // MainGame
  std::string invite_name;           // MainGame
  // MainGame: the NPC shop's buy / sell tab is open
  // The start/finish chat lines and result panel wait while it is.
  bool shop_open = false;
  // The clock of the running tournament: seconds left.
  float clock_left = 0.0f;
  bool clock_running = false;

  // Counters and logs for tests (not in the original).
  std::vector<TmtRankEffect> effects;
  std::uint64_t effects_total = 0;  // X1: effects ever queued (the MainGame plays the new ones)
  int create_status = -1, join_status = -1, start_status = -1, purge_status = -1;
  int rank_updates = 0, finishes = 0, start_notifies = 0;
};

}  // namespace fc::net
