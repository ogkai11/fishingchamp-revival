#include "fl_network/handlers/tmt_handlers.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <memory>

#include "engine/core/log.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"

namespace fc::net {
namespace {

// FL2DUI class tags the TMT code broadcasts to (1 hide, 2 show).
constexpr std::uint32_t kUiRoomList = 0x2082401;    // FlCTournamentFrame (room list, TMTListReq on show)
constexpr std::uint32_t kUiCreate = 0x2082402;      // the create panel
constexpr std::uint32_t kUiRoomMaster = 0x2082405;  // my room, room-master buttons
constexpr std::uint32_t kUiRoomUser = 0x2082412;    // my room, member buttons
constexpr std::uint32_t kUiRoomUsers = 0x2082404;   // my room's user list
constexpr std::uint32_t kUiRanking = 0x2082407;     // the live ranking (starts the clock)
constexpr std::uint32_t kUiResult1 = 0x2082408;
constexpr std::uint32_t kUiResult2 = 0x2082409;     // the result panel
constexpr std::uint32_t kUiResult3 = 0x2082413;
constexpr std::uint32_t kUiReview = 0x2082410;
constexpr std::uint32_t kUiPassword = 0x2082411;    // password box (TMTJoinReply 3)
constexpr std::uint32_t kUiOwnerTools = 0x2072402;
constexpr std::uint32_t kUiMessageBox = 0x2089000;  // (2, GAMEIN id, 0)

// GAMEINMESSAGE ids (pointer table; addresses as the handlers use them).
constexpr int kTxtNoPing = 0x22;          // "Insufficient ping."
constexpr int kTxtJoined = 0x24;          // " is participating in the tournament."
constexpr int kTxtLeft = 0x25;            // " left the tournament."
constexpr int kTxtInvited = 0x26;         // " invited you to a tournament."
constexpr int kTxtRefused = 0x27;         // "You refuse to participate in the tournament."
constexpr int kTxtOwner = 0x28;           // " became the room master."
constexpr int kTxtFull = 0x29;            // "Capacity exceeded."
constexpr int kTxtInProgress = 0x2A;      // "A tournament is already in progress."
constexpr int kTxtNeedTwo = 0x2D;         // "At least 2 users are needed to start a tournament."
constexpr int kTxtNeedName = 0x2E;        // box: "A room name is required."
constexpr int kTxtKicked = 0x2F;          // " was kicked from the room by the room master."
constexpr int kTxtNoPingJoin = 0x30;      // "Insufficient ping to participate."
constexpr int kTxtCantKickMaster = 0x31;  // box: "You can't kick out the room master."
constexpr int kTxtStarted = 0x32;         // "The tournament has started."
constexpr int kTxtEnded = 0x33;           // "The tournament has ended."
constexpr int kTxtNotReady = 0x35;        // "All participants are not ready yet."
constexpr int kTxtPingExit = 0x36;        // " exited the room due to insufficient ping."
constexpr int kTxtLevelHigh = 0x3C;       // "You cannot create a tournament room higher than your level."
constexpr int kTxtLevelLow = 0x45;        // "Level too low to participate in tournament."
constexpr int kStrCreatedRoom = 0x5C;     // STRINGDATA " created a new tournament room right now."
constexpr int kStartLimiterSlot = 11;     // sends with slot 0xB; frees it

bool same_name(std::string_view a, std::string_view b) {  // _stricmp
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
  }
  return true;
}

// The original copies names into char[64] buffers (strcpy, no bound check); keep 63 bytes.
std::string name64(const std::string& s) { return s.size() > 63 ? s.substr(0, 63) : s; }

// "%s%s" name + GAMEIN text, shown with.
void say_name(ClientApp& app, const std::string& name, int id) {
  const std::string t = app.gamein_text(id);
  const std::string line = name + (t.empty() ? std::format(" GAMEIN 0x{:X}", id) : t);
  fc::log::line("[chat] " + line);
  app.chat_line(line);
}

void say(ClientApp& app, int id) {
  app.system_chat(id);
}

const std::string& my_name(const GameGlobals& g) { return g.player.info.name; }

class TmtHandlers {
 public:
  TmtHandlers(NetClient& net, GameGlobals& g, ClientApp& app, const OtherAvatars* others)
      : net_(net), g_(g), app_(app), others_(others) {}

  static void register_all(const std::shared_ptr<TmtHandlers>& h) {
    PacketManager& p = h->net_.packets();
    p.replace_handler<msg::TMTCreateReply>([h](Connection&, msg::TMTCreateReply& m) { h->create_reply(m); });
    p.replace_handler<msg::TMTCreateNotify>([h](Connection&, msg::TMTCreateNotify& m) { h->create_notify(m); });
    p.replace_handler<msg::TMTDeleteNotify>([h](Connection&, msg::TMTDeleteNotify& m) { h->delete_notify(m); });
    p.replace_handler<msg::TMTJoinReply>([h](Connection&, msg::TMTJoinReply& m) { h->join_reply(m); });
    p.replace_handler<msg::TMTJoinNotify>([h](Connection&, msg::TMTJoinNotify& m) { h->join_notify(m); });
    p.replace_handler<msg::TMTUsersNotify>([h](Connection&, msg::TMTUsersNotify& m) { h->users_notify(m); });
    p.replace_handler<msg::TMTExitNotify>([h](Connection&, msg::TMTExitNotify& m) { h->exit_notify(m); });
    p.replace_handler<msg::TMTOwnerNotify>([h](Connection&, msg::TMTOwnerNotify& m) { h->owner_notify(m); });
    p.replace_handler<msg::TMTListNotify>([h](Connection&, msg::TMTListNotify& m) { h->list_notify(m); });
    p.replace_handler<msg::TMTReviewReply>([h](Connection&, msg::TMTReviewReply& m) { h->review_reply(m); });
    p.replace_handler<msg::TMTStartReply>([h](Connection&, msg::TMTStartReply& m) { h->start_reply(m); });
    p.replace_handler<msg::TMTStartNotify>([h](Connection&, msg::TMTStartNotify&) { h->start_notify(); });
    p.replace_handler<msg::TMTReadyNotify>([h](Connection&, msg::TMTReadyNotify& m) { h->ready_notify(m); });
    p.replace_handler<msg::TMTRankNotify>([h](Connection&, msg::TMTRankNotify& m) { h->rank_notify(m); });
    p.replace_handler<msg::TMTFinishNotify>([h](Connection&, msg::TMTFinishNotify& m) { h->finish_notify(m); });
    p.replace_handler<msg::TMTInviteReply>([h](Connection&, msg::TMTInviteReply& m) { h->invite_reply(m); });
    p.replace_handler<msg::TMTInviteNotify>([h](Connection&, msg::TMTInviteNotify& m) { h->invite_notify(m); });
    p.replace_handler<msg::TMTModifyRelay>([h](Connection&, msg::TMTModifyRelay& m) { h->modify_relay(m); });
    p.replace_handler<msg::TMTPurgeReply>([h](Connection&, msg::TMTPurgeReply& m) { h->purge_reply(m); });
  }

  void create_reply(const msg::TMTCreateReply& m) {
    TmtClient& t = g_.tmt;
    t.create_status = m.f0;
    switch (m.f0) {
      case 0:
        tmt_room_reset(t);
        break;
      case 1:
        t.created_room_id = m.f1;
        tmt_set_game_mode(g_, app_, 1);
        break;
      case 2:
        say(app_, kTxtInProgress);
        tmt_room_reset(t);
        break;
      case 3:
        say(app_, kTxtNoPing);
        tmt_room_reset(t);
        break;
      default:
        break;
    }
  }

  // "%s%s" (owner, STRINGDATA 0x5C).
  void create_notify(const msg::TMTCreateNotify& m) {
    tmt_room_add(g_.tmt, m.f0, name64(m.f1), m.f2);
    const std::string line = m.f3 + app_.string_data(kStrCreatedRoom);
    fc::log::line("[chat] " + line);
    app_.chat_line(line);
  }

  void delete_notify(const msg::TMTDeleteNotify& m) {
    TmtClient& t = g_.tmt;
    if (t.review_room_id == m.f0) t.review = TmtReview{};
    tmt_room_remove(t, m.f0);
  }

  void join_reply(const msg::TMTJoinReply& m) {
    TmtClient& t = g_.tmt;
    t.join_status = m.f0;
    switch (m.f0) {
      case 1: {
        const int row = t.selected_room;
        std::string room_name;
        std::uint8_t state = 0;
        if (row >= 0 && row < static_cast<int>(t.rooms.size())) {
          room_name = t.rooms[static_cast<std::size_t>(row)].name;
          state = t.rooms[static_cast<std::size_t>(row)].state;
        }
        std::int8_t level = static_cast<std::int8_t>(m.f7 & 0xFF);
        if (level == -1) level = 9;
        tmt_set_room(t, m.f1, room_name, m.f3, m.f4, static_cast<std::uint16_t>(m.f5), m.f6, m.f8, state,
                     static_cast<std::uint8_t>(level));
        t.room.owner = name64(m.f2);
        app_.ui_broadcast(kUiRoomList, 1, 0, 0);
        app_.ui_broadcast(kUiCreate, 1, 0, 0);
        app_.ui_broadcast(kUiReview, 1, 0, 0);
        app_.ui_broadcast(kUiRoomUser, 2, 0, 0);
        app_.ui_broadcast(kUiRoomUsers, 2, 0, 0);
        tmt_set_game_mode(g_, app_, 1);
        break;
      }
      case 2:
      case 7:
        say(app_, kTxtInProgress);
        break;
      case 3:
        app_.ui_broadcast(kUiPassword, 2, 0, 0);
        break;
      case 4:
        say(app_, kTxtFull);
        break;
      case 5:
        say(app_, kTxtNoPing);
        break;
      case 6:
        say(app_, kTxtInProgress);
        tmt_room_set_state(t, m.f1, 2);
        break;
      case 8:
        say(app_, kTxtLevelLow);
        break;
      default:
        break;
    }
  }

  void join_notify(const msg::TMTJoinNotify& m) {
    const std::string name = name64(m.f0);
    say_name(app_, name, kTxtJoined);
    tmt_user_add(g_.tmt, name, static_cast<std::uint8_t>(m.f1 & 0xFF), m.f2);
  }

  void users_notify(const msg::TMTUsersNotify& m) {
    g_.tmt.users.clear();
    for (const auto& e : m.entries) tmt_user_add(g_.tmt, name64(e.f0), static_cast<std::uint8_t>(e.f1 & 0xFF), e.f2);
  }

  void exit_notify(const msg::TMTExitNotify& m) {
    const std::string name = name64(m.f0);
    if (app_.state() == 7) {
      const bool me = same_name(my_name(g_), name);
      if (m.f1 == 0) {
        say_name(app_, name, kTxtLeft);
      } else if (m.f1 == 1) {
        say_name(app_, name, kTxtKicked);
        if (me) {
          app_.ui_broadcast(kUiRoomUser, 1, 0, 0);
          app_.ui_broadcast(kUiRoomUsers, 1, 0, 0);
        }
      } else if (m.f1 == 2) {
        say(app_, kTxtNoPingJoin);
        if (me) {
          app_.ui_broadcast(kUiRoomUser, 1, 0, 0);
          app_.ui_broadcast(kUiRoomUsers, 1, 0, 0);
        }
        app_.ui_broadcast(kUiRoomList, 2, 0, 0);
      }
    }
    // (result unused).
    tmt_user_remove(g_.tmt, name);
    tmt_rank_remove(g_.tmt, name);
  }

  void owner_notify(const msg::TMTOwnerNotify& m) {
    const std::string name = name64(m.f0);
    say_name(app_, name, kTxtOwner);
    g_.tmt.room.owner = name;
    if (same_name(my_name(g_), name) && g_.tmt.f170 == 0) {  // the ranking is not up (L4c)
      app_.ui_broadcast(kUiRoomUser, 1, 0, 0);
      app_.ui_broadcast(kUiRoomMaster, 2, 0, 0);
      app_.ui_broadcast(kUiOwnerTools, 2, 0, 0);
    }
    tmt_user_set_ready(g_.tmt, name, 2);
  }

  void list_notify(const msg::TMTListNotify& m) {
    g_.tmt.rooms.clear();
    for (const auto& e : m.entries) tmt_room_add(g_.tmt, e.f0, name64(e.f1), e.f2);
  }

  void review_reply(const msg::TMTReviewReply& m) {
    TmtReview& r = g_.tmt.review;
    r.owner = name64(m.f0);
    r.a = m.f1;
    r.max_users = m.f2;
    r.minutes = static_cast<std::uint16_t>(m.f3);
    r.fee = m.f4;
    std::int8_t level = static_cast<std::int8_t>(m.f5 & 0xFF);
    if (level == -1) level = 9;
    r.level_index = static_cast<std::uint8_t>(level);
    r.mode = m.f6;
  }

  void start_reply(const msg::TMTStartReply& m) {
    net_.limiter().reset(kStartLimiterSlot);
    g_.tmt.start_status = m.f0;
    switch (m.f0) {
      case 0: say(app_, kTxtPingExit); break;
      case 2: say(app_, kTxtInProgress); break;
      case 3: say(app_, kTxtNeedTwo); break;
      case 5: say(app_, kTxtNotReady); break;
      default: break;
    }
  }

  void start_notify() {
    ++g_.tmt.start_notifies;
    tmt_set_started(g_, app_, 1);
    app_.ui_broadcast(kUiRoomMaster, 1, 0, 0);
    app_.ui_broadcast(kUiRoomUser, 1, 0, 0);
    app_.ui_broadcast(kUiRoomUsers, 1, 0, 0);
    app_.ui_broadcast(kUiRanking, 2, 0, 0);
    // The ranking frame's show starts the clock once with the room minutes.
    TmtClient& t = g_.tmt;
    if (t.timer_started == 0) {
      t.clock_left = static_cast<float>(t.room.minutes) * 60.0f;
      t.clock_running = true;
      t.timer_started = 1;
    }
  }

  void ready_notify(const msg::TMTReadyNotify& m) { tmt_user_set_ready(g_.tmt, name64(m.f0), m.f1); }

  void rank_notify(const msg::TMTRankNotify& m) {
    ++g_.tmt.rank_updates;
    tmt_rank_update(g_, app_, others_, name64(m.f0), m.f1, m.f2);
  }

  void finish_notify(const msg::TMTFinishNotify& m) {
    TmtClient& t = g_.tmt;
    ++t.finishes;
    // A copy of up to 20 ranking rows by position (the stack array of 0x14 rows).
    std::vector<TmtRank> prev(20);
    for (std::size_t i = 0; i < t.ranks.size() && i < prev.size(); ++i) prev[i] = t.ranks[i];
    t.ranks.clear();
    for (const auto& e : m.entries) {
      // The score, count and grade come from the PREVIOUS row at position rank - 1, not by name.
      const int r = e.f0;
      TmtRank row;
      if (r >= 1 && r <= 20) row = prev[static_cast<std::size_t>(r - 1)];
      TmtRank put;
      put.rank = r;
      put.name = name64(e.f1);
      put.score = row.score;
      put.prize = e.f2;
      put.count = row.count;
      put.grade_index = row.grade_index;
      put.object_id = 0;
      tmt_rank_put(t, put);
    }
    t.results_shown = 1;
    tmt_set_started(g_, app_, 0);
    t.clock_running = false;
    if (!t.shop_open) {
      app_.ui_broadcast(kUiRanking, 1, 0, 0);
      app_.ui_broadcast(kUiResult1, 1, 0, 0);
      app_.ui_broadcast(kUiResult2, 2, 0, 0);
      app_.ui_broadcast(kUiResult3, 2, 0, 0);
      t.results_shown = 0;
    }
  }

  void invite_reply(const msg::TMTInviteReply& m) {
    if (m.f0 == 4) say(app_, kTxtRefused);
  }

  void invite_notify(const msg::TMTInviteNotify& m) {
    const std::string name = name64(m.f0);
    say_name(app_, name, kTxtInvited);
    if (m.f1 != 0) {
      g_.tmt.invite_object_id = m.f1;
      g_.tmt.invite_name = name;
    }
  }

  void modify_relay(const msg::TMTModifyRelay& m) {
    if (m.f0 != 1) return;
    TmtClient& t = g_.tmt;
    const TmtRoomInfo old = t.room;
    t.password = name64(m.f8);
    std::uint8_t idx = old.max_users;  // the original leaves the local uninitialised for others
    switch (m.f2) {
      case 2: idx = 0; break;
      case 3: idx = 1; break;
      case 4: idx = 2; break;
      case 5: idx = 3; break;
      case 10: idx = 4; break;
      case 20: idx = 5; break;
      default: break;
    }
    tmt_set_room(t, old.id, old.name, old.a54, idx, static_cast<std::uint16_t>(m.f4), old.fee,
                 static_cast<std::uint8_t>(m.f6 & 0xFF), t.password.empty() ? 0 : 1, old.level_index);
  }

  void purge_reply(const msg::TMTPurgeReply& m) {
    g_.tmt.purge_status = m.f0;
    if (m.f0 == 1) {
      g_.tmt.purge_target_index = -1;
    } else if (m.f0 == 4) {
      app_.ui_broadcast(kUiMessageBox, 2, kTxtCantKickMaster, 0);
    }
  }

 private:
  NetClient& net_;
  GameGlobals& g_;
  ClientApp& app_;
  const OtherAvatars* others_;
};

}  // namespace

void register_tmt_handlers(NetClient& net, GameGlobals& g, ClientApp& app, const OtherAvatars* others) {
  TmtHandlers::register_all(std::make_shared<TmtHandlers>(net, g, app, others));
}

// ---------------------------------------------------------------- FLTournament

void tmt_room_add(TmtClient& t, std::int32_t id, const std::string& name, std::uint8_t state) {
  tmt_room_remove(t, id);
  t.rooms.push_back({id, name, state});
}

void tmt_room_remove(TmtClient& t, std::int32_t id) {
  for (std::size_t i = 0; i < t.rooms.size(); ++i) {
    if (t.rooms[i].id == id) {
      t.rooms.erase(t.rooms.begin() + static_cast<std::ptrdiff_t>(i));  // first match only
      return;
    }
  }
}

void tmt_room_set_state(TmtClient& t, std::int32_t id, std::uint8_t state) {
  for (TmtRoomEntry& r : t.rooms) {
    if (r.id == id) r.state = state;
  }
}

void tmt_set_room(TmtClient& t, std::int32_t id, const std::string& name, std::uint8_t a54, std::uint8_t max_users,
                  std::uint16_t minutes, std::int32_t fee, std::uint8_t mode, std::uint8_t is_private,
                  std::uint8_t level_index) {
  t.room.id = id;
  t.room.name = name64(name);
  t.room.a54 = a54;
  t.room.max_users = max_users;
  t.room.minutes = minutes;
  t.room.fee = fee;
  t.room.mode = mode;
  t.room.is_private = is_private;
  t.room.level_index = level_index;
}

void tmt_room_reset(TmtClient& t) {
  t.room = TmtRoomInfo{};
  t.users.clear();
}

void tmt_user_add(TmtClient& t, const std::string& name, std::uint8_t grade, std::uint8_t ready) {
  t.users.push_back({name64(name), grade, ready});  // (no duplicate check)
}

void tmt_user_remove(TmtClient& t, const std::string& name) {
  // erases every match while walking forward, skipping the row after one.
  for (std::size_t i = 0; i < t.users.size(); ++i) {
    if (same_name(t.users[i].name, name)) t.users.erase(t.users.begin() + static_cast<std::ptrdiff_t>(i));
  }
}

std::uint8_t tmt_user_grade(const TmtClient& t, const std::string& name) {
  for (const TmtUser& u : t.users) {
    if (same_name(u.name, name)) return u.grade;
  }
  return 1;
}

void tmt_users_reset_ready(TmtClient& t) {
  for (TmtUser& u : t.users) u.ready = same_name(u.name, t.room.owner) ? 2 : 0;
}

void tmt_user_set_ready(TmtClient& t, const std::string& name, std::uint8_t ready) {
  for (TmtUser& u : t.users) {
    if (same_name(u.name, name)) u.ready = ready;
  }
}

void tmt_rank_put(TmtClient& t, const TmtRank& r) {
  // rows with the same name are removed first, then the row is appended.
  for (std::size_t i = 0; i < t.ranks.size(); ++i) {
    if (same_name(r.name, t.ranks[i].name)) t.ranks.erase(t.ranks.begin() + static_cast<std::ptrdiff_t>(i));
  }
  t.ranks.push_back(r);
}

void tmt_rank_remove(TmtClient& t, const std::string& name) {
  for (std::size_t i = 0; i < t.ranks.size(); ++i) {
    if (same_name(name, t.ranks[i].name)) {
      t.ranks.erase(t.ranks.begin() + static_cast<std::ptrdiff_t>(i));  // first match only
      return;
    }
  }
}

int tmt_my_rank_index(const GameGlobals& g) {
  for (std::size_t i = 0; i < g.tmt.ranks.size(); ++i) {
    if (same_name(my_name(g), g.tmt.ranks[i].name)) return static_cast<int>(i);
  }
  return -1;
}

int tmt_quartile(int rank, int count) {
  if (count == 0) return 1;
  // (float) * 100.0 - an INTEGER division first, so
  // every rank below the count is 0% (quarter 1). Kept as the original computes it.
  const float pct = static_cast<float>(rank / count) * 100.0f;
  if (pct < 25.0f) return 1;
  if (pct < 50.0f) return 2;
  return pct >= 75.0f ? 4 : 3;
}

void tmt_set_started(GameGlobals& g, ClientApp& app, int flag) {
  TmtClient& t = g.tmt;
  if (flag == 0) {
    if (!t.shop_open) say(app, kTxtEnded);
    tmt_users_reset_ready(t);
  } else {
    const int users = static_cast<int>(t.users.size());
    t.ranks.clear();
    if (t.ranks.empty()) {
      say(app, kTxtStarted);
      for (int i = 0; i < users; ++i) {
        TmtRank r;
        r.rank = i + 1;
        r.name = t.users[static_cast<std::size_t>(i)].name;
        r.grade_index = static_cast<std::uint8_t>(t.users[static_cast<std::size_t>(i)].grade - 1);
        tmt_rank_put(t, r);
      }
    }
  }
  t.started = flag;
}

void tmt_rank_update(GameGlobals& g, ClientApp& app, const OtherAvatars* others, const std::string& name, float score,
                     std::int32_t count) {
  TmtClient& t = g.tmt;
  TmtRank fresh;
  fresh.rank = 0;
  fresh.name = name;
  fresh.score = score;
  fresh.prize = 0;
  fresh.count = count;
  fresh.grade_index = static_cast<std::uint8_t>(tmt_user_grade(t, name) - 1);
  // Copy of the rows (at most 20 on the original's stack); the row of `name` is replaced.
  std::vector<TmtRank> rows = t.ranks;
  for (TmtRank& r : rows) {
    if (same_name(r.name, name)) r = fresh;
  }
  // Object ids from the avatar list (other avatars; my own avatar is not in it).
  for (TmtRank& r : rows) {
    r.object_id = 0;
    if (!others) continue;
    for (const OtherAvatar& a : others->list) {
      if (same_name(a.name, r.name)) {
        r.object_id = a.object_id;
        break;
      }
    }
  }
  // qsort with (modes 1 and 3: the f32, larger first) or (mode 2).
  // The original's qsort is not stable; equal rows keep their order here (A-L4-08).
  if (t.room.mode == 1 || t.room.mode == 3) {
    std::stable_sort(rows.begin(), rows.end(), [](const TmtRank& a, const TmtRank& b) { return a.score > b.score; });
  } else if (t.room.mode == 2) {
    std::stable_sort(rows.begin(), rows.end(), [](const TmtRank& a, const TmtRank& b) { return a.count > b.count; });
  }
  t.ranks.clear();
  const int n = static_cast<int>(rows.size());
  for (int i = 0; i < n; ++i) {
    rows[static_cast<std::size_t>(i)].rank = i + 1;
    t.ranks.push_back(rows[static_cast<std::size_t>(i)]);
  }
  // The effects and my sound. The original skips them while an avatar of a
  // ranked row still plays one (the effect list); that list is the effects lane's.
  auto effect = [&](int kind, std::int32_t id) {
    t.effects.push_back({kind, id});
    ++t.effects_total;
    if (t.effects.size() > 64) t.effects.erase(t.effects.begin());
  };
  for (const TmtRank& r : t.ranks) {
    if (r.object_id == 0) continue;
    const bool mine = r.object_id == g.my_object_id;
    if (r.rank == 1) {
      effect(0, r.object_id);
      if (mine) app.play_sound(0);
    } else if (r.rank == n) {
      effect(6, r.object_id);
      effect(7, r.object_id);
      if (mine) app.play_sound(5);
    } else {
      const int q = tmt_quartile(r.rank, n);
      if (q == 4) {
        effect(4, r.object_id);
        effect(5, r.object_id);
        if (mine) app.play_sound(4);
      } else {
        effect(q, r.object_id);
        if (mine) app.play_sound(q);
      }
    }
  }
}

void tmt_set_game_mode(GameGlobals& g, ClientApp& app, int mode) {
  g.tmt.game_mode = mode;  // MainGame
  // tells the three chat tabs (0x2082103 / 0x2082123 / 0x2082124, message 5) which
  // channel text to use; the text pointers are the UI lane's.
  app.ui_broadcast(0x2082103, 5, mode, 0);
  app.ui_broadcast(0x2082123, 5, mode, 0);
  app.ui_broadcast(0x2082124, 5, mode, 0);
}

void tmt_clock_tick(TmtClient& t, float dt) {
  if (!t.clock_running) return;
  t.clock_left -= dt;
  if (t.clock_left <= 0) {  // everything cleared
    t.clock_left = 0;
    t.clock_running = false;
    t.timer_started = 0;
  }
}

// ---------------------------------------------------------------- senders

SendResult tmt_create_room(NetClient& net, GameGlobals& g, ClientApp& app, const std::string& name,
                           const std::string& password, int level_index, int max_users, int minutes, std::int32_t fee,
                           int mode) {
  TmtClient& t = g.tmt;
  t.password = name64(password);
  if (name.empty()) {
    app.ui_broadcast(kUiMessageBox, 2, kTxtNeedName, 0);
    return SendResult::kNotConnected;
  }
  if (g.player.info.gold < fee) {  // < fee
    app.ui_broadcast(kUiMessageBox, 2, kTxtNoPingJoin, 0);
    return SendResult::kNotConnected;
  }
  if (level_index != 9 && (level_index + 1) * 10 < static_cast<int>(g.player.info.level)) {
    say(app, kTxtLevelHigh);
    return SendResult::kNotConnected;
  }
  // the panel index becomes the level (0..8 -> 10..90, 9 -> 255).
  int level = 0;
  switch (level_index) {
    case 0: case 1: case 2: case 3: case 4: case 5: case 6: case 7: case 8: level = (level_index + 1) * 10; break;
    case 9: level = 0xFF; break;
    default: level = level_index & 0xFF; break;
  }
  msg::TMTCreateReq req;
  req.f0 = name64(name);
  req.f1 = t.password;
  req.f2 = fee;
  req.f3 = static_cast<std::int16_t>(level);
  req.f4 = static_cast<std::int16_t>(minutes);
  req.f5 = static_cast<std::uint8_t>(mode);
  req.f6 = static_cast<std::uint8_t>(max_users);
  const SendResult r = send_tmt_create_req(net, req);
  // The panel sets my room up at once.
  tmt_room_reset(t);
  tmt_set_room(t, 0, name, 1, static_cast<std::uint8_t>(max_users), static_cast<std::uint16_t>(minutes), fee,
               static_cast<std::uint8_t>(mode), t.password.empty() ? 0 : 1, static_cast<std::uint8_t>(level_index));
  t.room.owner = my_name(g);
  tmt_user_add(t, my_name(g), g.player.info.grade, 2);
  app.ui_broadcast(kUiRoomList, 1, 0, 0);
  app.ui_broadcast(kUiRoomMaster, 2, 0, 0);
  app.ui_broadcast(kUiRoomUsers, 2, 0, 0);
  return r;
}

SendResult tmt_join_room(NetClient& net, GameGlobals& g, int row, const std::string& password) {
  TmtClient& t = g.tmt;
  if (row < 0 || row >= static_cast<int>(t.rooms.size())) return SendResult::kNotConnected;
  t.selected_room = row;
  msg::TMTJoinReq req;
  req.f0 = t.rooms[static_cast<std::size_t>(row)].id;
  req.f1 = name64(password);
  return send_tmt_join_req(net, req);
}

SendResult tmt_list(NetClient& net) { return send_tmt_list_req(net, msg::TMTListReq{}); }

SendResult tmt_review(NetClient& net, GameGlobals& g, std::int32_t room_id) {
  g.tmt.review_room_id = room_id;
  msg::TMTReviewReq req;
  req.f0 = room_id;
  return send_tmt_review_req(net, req);
}

SendResult tmt_ready(NetClient& net, std::uint8_t ready) {
  msg::TMTReadyReq req;
  req.f0 = ready;
  return send_tmt_ready_req(net, req);
}

SendResult tmt_start(NetClient& net, GameGlobals& g, ClientApp& app, bool started_list) {
  const TmtClient& t = g.tmt;
  if (!same_name(my_name(g), t.room.owner)) return SendResult::kNotConnected;  // returns 0
  const int n = started_list ? static_cast<int>(t.ranks.size()) : static_cast<int>(t.users.size());
  if (n < 2) {
    say(app, kTxtNeedTwo);
    return SendResult::kNotConnected;
  }
  return send_tmt_start_req(net, msg::TMTStartReq{});  // limiter slot 11
}

SendResult tmt_exit(NetClient& net, GameGlobals& g, ClientApp& app) {
  const SendResult r = send_tmt_exit_req(net, msg::TMTExitReq{});
  TmtClient& t = g.tmt;
  t.rooms.clear();
  tmt_room_reset(t);
  t.ranks.clear();
  tmt_set_game_mode(g, app, 0);
  t.timer_started = 0;
  t.clock_running = false;
  return r;
}

SendResult tmt_purge(NetClient& net, const std::string& name) {
  msg::TMTPurgeReq req;
  req.f0 = name64(name);
  return send_tmt_purge_req(net, req);
}

}  // namespace fc::net
