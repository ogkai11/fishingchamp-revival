#include "world/tournament.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>

#include "engine/core/log.h"
#include "engine/core/text.h"
#include "fl_data/game_data.h"
#include "world/bots.h"
#include "world/rules.h"

namespace fc::world {

namespace msg = fc::net::msg;

namespace {

template <class... Args>
void tlog(std::format_string<Args...> fmt, Args&&... args) {
  fc::log::line("[tmt] " + std::format(fmt, std::forward<Args>(args)...));
}

std::string u8name(const std::string& cp949) { return text::cp949_to_utf8(cp949); }

// The client compares names with _stricmp.
bool same_name(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
  }
  return true;
}

template <class T>
void get(const nlohmann::json& j, const char* key, T& v) {
  if (j.contains(key)) v = j.at(key).get<T>();
}

bool get_range(const nlohmann::json& j, const char* key, BotRange& r, std::string& error) {
  if (!j.contains(key)) return true;
  const auto& v = j.at(key);
  if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number()) {
    error = std::string("rules: tournament.") + key + " must be [lo, hi]";
    return false;
  }
  r.lo = v[0].get<double>();
  r.hi = v[1].get<double>();
  if (!(r.lo >= 0 && r.hi >= r.lo)) {
    error = std::string("rules: tournament.") + key + " needs 0 <= lo <= hi";
    return false;
  }
  return true;
}

// The values the client's create panel can send.
bool valid_minutes(int m) { return m == 5 || m == 10 || m == 15 || m == 20 || m == 30; }
bool valid_users(int n) { return n == 2 || n == 3 || n == 4 || n == 5 || n == 10 || n == 20; }

}  // namespace

bool parse_tournament_rules(const nlohmann::json& j, TournamentRules& r, std::string& error) {
  try {
    get(j, "enabled", r.enabled);
    get(j, "maps", r.maps);
    get(j, "room_id_base", r.room_id_base);
    if (j.contains("host_room")) {
      const auto& h = j.at("host_room");
      get(h, "enabled", r.host.enabled);
      get(h, "name_index", r.host.name_index);
      get(h, "name", r.host.name);
      get(h, "mode", r.host.mode);
      get(h, "minutes", r.host.minutes);
      get(h, "max_users", r.host.max_users);
      get(h, "fee", r.host.fee);
      get(h, "level_limit", r.host.level_limit);
      get(h, "bots", r.host.bots);
      get(h, "password", r.host.password);  // L4c
    }
    get(j, "bots_join_player_room", r.bots_join_player_room);
    get(j, "host_start_delay_s", r.host_start_delay_s);
    get(j, "seconds_per_minute", r.seconds_per_minute);
    get(j, "prize_shares", r.prize_shares);
    get(j, "bot_names", r.bot_names);
    get(j, "bot_level_min", r.bot_level_min);
    get(j, "bot_level_max", r.bot_level_max);
    get(j, "bot_grade_min", r.bot_grade_min);
    get(j, "bot_grade_max", r.bot_grade_max);
    if (!get_range(j, "bot_join_s", r.bot_join_s, error) || !get_range(j, "bot_ready_s", r.bot_ready_s, error)) return false;
    for (int m : r.maps) {
      if (m < 0 || m > 10) {
        error = "rules: tournament.maps entries must be map indexes 0..10";
        return false;
      }
    }
    const auto& h = r.host;
    if (h.mode < 1 || h.mode > 3 || !valid_minutes(h.minutes) || !valid_users(h.max_users) || h.fee < 0 ||
        h.bots < 1 || h.bots >= h.max_users || !(h.level_limit == 255 || (h.level_limit >= 10 && h.level_limit <= 90))) {
      error = "rules: tournament.host_room values out of range (mode 1..3, minutes 5/10/15/20/30, max_users "
              "2/3/4/5/10/20, 1 <= bots < max_users, level_limit 10..90 or 255)";
      return false;
    }
    if (r.bots_join_player_room < 0 || !(r.seconds_per_minute > 0) || r.host_start_delay_s < 0 || r.prize_shares.empty() ||
        r.bot_names.empty() || r.bot_level_min < 1 || r.bot_level_max < r.bot_level_min || r.bot_grade_min < 1 ||
        r.bot_grade_max < r.bot_grade_min || r.bot_grade_max > 13) {
      error = "rules: tournament values out of range";
      return false;
    }
    for (double s : r.prize_shares) {
      if (s < 0) {
        error = "rules: tournament.prize_shares must be >= 0";
        return false;
      }
    }
    for (const std::string& n : r.bot_names) {
      if (n.empty() || n.size() > 12) {
        error = "rules: tournament.bot_names must be 1..12 bytes (A-W2-08)";
        return false;
      }
    }
  } catch (const std::exception& e) {
    error = std::string("rules: tournament: ") + e.what();
    return false;
  }
  return true;
}

// --------------------------------------------------------------------------- room helpers

TournamentService::Member* TournamentService::Room::find(const std::string& n) {
  for (Member& m : members) {
    if (same_name(m.name, n)) return &m;
  }
  return nullptr;
}
const TournamentService::Member* TournamentService::Room::find(const std::string& n) const {
  for (const Member& m : members) {
    if (same_name(m.name, n)) return &m;
  }
  return nullptr;
}
TournamentService::Member* TournamentService::Room::player() {
  for (Member& m : members) {
    if (m.player) return &m;
  }
  return nullptr;
}

int TournamentService::level_index(int level_limit) {
  // ASSUMPTION A-L4-07: the client stores this i16 as a char in room and turns -1 into 9
  // its own create path stores the panel INDEX there 0..9, 9 = no limit,
  // So the server sends the index: level / 10 - 1, and -1 for "no limit".
  return level_limit == 255 ? -1 : level_limit / 10 - 1;
}

TournamentService::TournamentService(const WorldRules& rules, const data::GameData* data, BotDirector& bots,
                                     std::uint64_t seed, TournamentHost host)
    : rules_(rules),
      data_(data),
      bots_(bots),
      rng_(seed * 0xD1B54A32D192ED03ull ^ 0x7A3E7ull),
      host_(std::move(host)),
      next_room_id_(rules.tournament.room_id_base) {
  bots_.set_catch_listener([this](std::int32_t bot_id, const BiteDecision& bite) {
    for (Room& r : rooms_) {
      for (Member& m : r.members) {
        if (m.bot_id == bot_id) {
          if (r.phase == Phase::kPlaying) score(r, m, bite.length_cm);
          return;
        }
      }
    }
  });
}

bool TournamentService::tournament_map(int map) const {
  const auto& t = rules_.tournament;
  return t.enabled && std::find(t.maps.begin(), t.maps.end(), map) != t.maps.end();
}

TournamentService::Room* TournamentService::room(std::int32_t id) {
  for (Room& r : rooms_) {
    if (r.id == id) return &r;
  }
  return nullptr;
}

TournamentService::Room* TournamentService::room_of_player() {
  for (Room& r : rooms_) {
    if (r.player()) return &r;
  }
  return nullptr;
}

bool TournamentService::can_afford(std::int32_t fee) const {
  const CharacterRecord* c = host_.character ? host_.character() : nullptr;
  return c && c->gold >= fee;
}

void TournamentService::send_to_player(const Room& r, const net::Message& m) {
  for (const Member& x : r.members) {
    if (x.player) {
      host_.send(m);
      return;
    }
  }
}

TournamentService::Member TournamentService::make_bot_member(int map) {
  const TournamentRules& t = rules_.tournament;
  Member m;
  const std::size_t n = t.bot_names.size();
  const std::size_t k = static_cast<std::size_t>(next_bot_name_++);
  m.name = t.bot_names[k % n];
  if (k >= n) m.name = m.name.substr(0, 10) + std::to_string(k / n + 1);
  m.level = t.bot_level_min + static_cast<int>(rng_.next_u64() % static_cast<std::uint64_t>(t.bot_level_max - t.bot_level_min + 1));
  m.grade = t.bot_grade_min + static_cast<int>(rng_.next_u64() % static_cast<std::uint64_t>(t.bot_grade_max - t.bot_grade_min + 1));
  const auto avatar = static_cast<std::uint8_t>(1 + rng_.next_u64() % 4);
  // The participant fishes on the map like any NPC fisher (L6); without map data it stays a name.
  m.bot_id = bots_.enlist(map, m.name, m.level, m.grade, avatar);
  return m;
}

TournamentService::Room& TournamentService::create_room(int map, const std::string& name, const std::string& password,
                                                        const std::string& owner, std::int32_t fee, int level_limit,
                                                        int minutes, std::uint8_t mode, int max_users, bool hosted) {
  Room r;
  r.id = next_room_id_++;
  r.map = map;
  r.name = name;
  r.password = password;
  r.owner = owner;
  r.fee = fee;
  r.level_limit = level_limit;
  r.minutes = minutes;
  r.mode = mode;
  r.max_users = max_users;
  r.hosted = hosted;
  rooms_.push_back(std::move(r));
  Room& out = rooms_.back();
  tlog("room {} '{}' created on map {} by '{}': mode {}, {} min, fee {}, {} users, level limit {}", out.id,
       u8name(out.name), map, u8name(owner), mode, minutes, fee, max_users, level_limit);
  return out;
}

// --------------------------------------------------------------------------- zone

void TournamentService::enter_zone(int map) {
  player_map_ = map;
  if (!tournament_map(map) || !rules_.tournament.host.enabled) return;
  for (const Room& r : rooms_) {
    if (r.hosted && r.map == map) return;  // created on the first visit only
  }
  const auto& h = rules_.tournament.host;
  std::string name = h.name;
  if (data_) {
    const auto& names = data_->txt.list(data::TxtList::TournamentName);
    if (h.name_index >= 0 && h.name_index < static_cast<int>(names.size())) name = names[static_cast<std::size_t>(h.name_index)];
  }
  // The room master is the first bot (A-L4-02); the others are ready at once.
  Member owner = make_bot_member(map);
  owner.ready = 2;
  Room& r = create_room(map, name, h.password, owner.name, h.fee, h.level_limit, h.minutes, h.mode, h.max_users, true);
  r.members.push_back(owner);
  for (int i = 1; i < h.bots; ++i) {
    Member m = make_bot_member(map);
    m.ready = 1;
    r.members.push_back(m);
  }
  // Announce (room list + "%s created a new tournament room right now.").
  msg::TMTCreateNotify n;
  n.f0 = r.id;
  n.f1 = r.name;
  n.f2 = r.is_private() ? 1 : 0;
  n.f3 = r.owner;
  host_.send(n);
}

void TournamentService::leave_zone() {
  if (room_of_player()) on_exit();
  player_map_ = -1;
}

// --------------------------------------------------------------------------- requests

void TournamentService::register_handlers(net::PacketManager& p, std::function<bool(net::Connection&)> on_game) {
  using net::Connection;
  auto ok = [this, on_game](Connection& c) { return on_game(c); };
  p.replace_handler<msg::TMTListReq>([this, ok](Connection& c, msg::TMTListReq&) {
    if (ok(c)) on_list();
  });
  p.replace_handler<msg::TMTReviewReq>([this, ok](Connection& c, msg::TMTReviewReq& m) {
    if (ok(c)) on_review(m.f0);
  });
  p.replace_handler<msg::TMTCreateReq>([this, ok](Connection& c, msg::TMTCreateReq& m) {
    if (ok(c)) on_create(m.f0, m.f1, m.f2, m.f3, m.f4, m.f5, m.f6);
  });
  p.replace_handler<msg::TMTJoinReq>([this, ok](Connection& c, msg::TMTJoinReq& m) {
    if (ok(c)) on_join(m.f0, m.f1);
  });
  p.replace_handler<msg::TMTReadyReq>([this, ok](Connection& c, msg::TMTReadyReq& m) {
    if (ok(c)) on_ready(m.f0);
  });
  p.replace_handler<msg::TMTStartReq>([this, ok](Connection& c, msg::TMTStartReq&) {
    if (ok(c)) on_start();
  });
  p.replace_handler<msg::TMTExitReq>([this, ok](Connection& c, msg::TMTExitReq&) {
    if (ok(c)) on_exit();
  });
  p.replace_handler<msg::TMTPurgeReq>([this, ok](Connection& c, msg::TMTPurgeReq& m) {
    if (ok(c)) on_purge(m.f0);
  });
  // No client code builds TMTModifyRelay as a request (its only constructor is the
  // prototype); a stray one is logged and ignored (A-L4-09).
  p.replace_handler<msg::TMTModifyRelay>([ok](Connection& c, msg::TMTModifyRelay&) {
    if (ok(c)) tlog("TMTModifyRelay from the client ignored (rooms keep their settings)");
  });
}

void TournamentService::on_list() {
  msg::TMTListNotify l;
  const int map = host_.map ? host_.map() : -1;
  if (tournament_map(map)) {
    for (const Room& r : rooms_) {
      if (r.map != map) continue;
      msg::TMTListNotify::EntriesEntry e;
      e.f0 = r.id;
      e.f1 = r.name;
      // Room list byte: the create path stores "has a password", the join
      // handler marks 2 for a room in progress.
      e.f2 = r.phase == Phase::kPlaying ? 2 : (r.is_private() ? 1 : 0);
      l.entries.push_back(std::move(e));
    }
  } else {
    tlog("TMTListReq on map {}: not a tournament map, empty list", map);
  }
  host_.send(l);
}

void TournamentService::on_review(std::int32_t id) {
  msg::TMTReviewReply r;
  if (const Room* x = room(id)) {
    r.f0 = x->owner;
    r.f1 = 1;
    r.f2 = static_cast<std::uint8_t>(x->max_users);
    r.f3 = static_cast<std::int16_t>(x->minutes);
    r.f4 = x->fee;
    r.f5 = static_cast<std::int16_t>(level_index(x->level_limit));
    r.f6 = x->mode;
  }
  host_.send(r);
}

void TournamentService::on_create(const std::string& name, const std::string& password, std::int32_t fee,
                                  int level_limit, int minutes, std::uint8_t mode, int max_users) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  const int map = host_.map ? host_.map() : -1;
  msg::TMTCreateReply reply;
  auto refuse = [&](std::uint8_t status, const char* why) {
    reply.f0 = status;
    tlog("TMTCreate refused ({}): {}", status, why);
    host_.send(reply);
  };
  if (!c || !tournament_map(map)) return refuse(0, "not on a tournament map");
  if (room_of_player()) return refuse(2, "already in a room");
  if (name.empty()) return refuse(0, "no room name");  // the panel says GAMEIN 0x2E itself
  if (fee < 0 || !can_afford(fee)) return refuse(3, "not enough ping for the entry fee");
  if (mode < 1 || mode > 3 || !valid_minutes(minutes) || !valid_users(max_users) ||
      !(level_limit == 255 || (level_limit >= 10 && level_limit <= 90 && level_limit % 10 == 0)))
    return refuse(0, "values the create panel cannot send");
  // the panel refuses a limit below the creator's level (GAMEIN 0x3C).
  if (level_limit != 255 && level_limit < c->level) return refuse(0, "level limit below the creator's level");
  Room& r = create_room(map, name, password, c->name, fee, level_limit, minutes, mode, max_users, false);
  Member me;
  me.name = c->name;
  me.player = true;
  me.level = c->level;
  me.grade = c->grade;
  me.ready = 2;
  r.members.push_back(me);
  r.bots_to_join = std::min(rules_.tournament.bots_join_player_room, max_users - 1);
  r.join_in = draw(rules_.tournament.bot_join_s);
  reply.f0 = 1;
  reply.f1 = r.id;
  host_.send(reply);
  msg::TMTCreateNotify n;  // everyone on the map
  n.f0 = r.id;
  n.f1 = r.name;
  n.f2 = r.is_private() ? 1 : 0;
  n.f3 = r.owner;
  host_.send(n);
}

void TournamentService::on_join(std::int32_t id, const std::string& password) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  const int map = host_.map ? host_.map() : -1;
  msg::TMTJoinReply reply;
  Room* r = room(id);
  auto refuse = [&](TmtJoin status, const char* why) {
    reply.f0 = static_cast<std::uint8_t>(status);
    reply.f1 = id;
    tlog("TMTJoin {} refused ({}): {}", id, static_cast<int>(status), why);
    host_.send(reply);
  };
  if (!c || !tournament_map(map) || !r || r->map != map) return refuse(TmtJoin::kRefused, "no such room here");
  if (room_of_player()) return refuse(TmtJoin::kRefused, "already in a room");
  if (r->phase == Phase::kPlaying) return refuse(TmtJoin::kPlayingMark, "the tournament is in progress");
  if (r->password != password) return refuse(TmtJoin::kPassword, "wrong password");
  if (static_cast<int>(r->members.size()) >= r->max_users) return refuse(TmtJoin::kFull, "the room is full");
  if (!can_afford(r->fee)) return refuse(TmtJoin::kPing, "not enough ping for the entry fee");
  if (r->level_limit != 255 && c->level > r->level_limit) return refuse(TmtJoin::kLevel, "level above the room's limit");
  Member me;
  me.name = c->name;
  me.player = true;
  me.level = c->level;
  me.grade = c->grade;
  r->members.push_back(me);
  reply.f0 = 1;
  reply.f1 = r->id;
  reply.f2 = r->owner;
  reply.f3 = 1;  // room: the client's own create path stores 1 [I]
  reply.f4 = static_cast<std::uint8_t>(r->max_users);
  reply.f5 = static_cast<std::int16_t>(r->minutes);
  reply.f6 = r->fee;
  reply.f7 = static_cast<std::int16_t>(level_index(r->level_limit));
  reply.f8 = r->mode;
  host_.send(reply);
  msg::TMTUsersNotify u;  // the user list is rebuilt from this
  u.f0 = r->id;
  for (const Member& m : r->members) {
    msg::TMTUsersNotify::EntriesEntry e;
    e.f0 = m.name;
    e.f1 = static_cast<std::int16_t>(m.grade);
    e.f2 = m.ready;
    u.entries.push_back(std::move(e));
  }
  host_.send(u);
  tlog("'{}' joins room {} ({} members)", u8name(c->name), r->id, r->members.size());
  // (TMTJoinNotify {name, grade, 0} would go to the other members; they are bots.)
}

void TournamentService::on_ready(std::uint8_t v) {
  Room* r = room_of_player();
  if (!r || r->phase != Phase::kWaiting) {
    tlog("TMTReady ignored: not waiting in a room");
    return;
  }
  Member* me = r->player();
  if (me->ready == 2) {
    tlog("TMTReady ignored: the room master does not get ready");
    return;
  }
  me->ready = v ? 1 : 0;
  msg::TMTReadyNotify n;
  n.f0 = me->name;
  n.f1 = me->ready;
  host_.send(n);
  tlog("'{}' ready {} in room {}", u8name(me->name), me->ready, r->id);
}

bool TournamentService::all_ready(const Room& r) const {
  for (const Member& m : r.members) {
    if (m.ready == 0) return false;
  }
  return true;
}

void TournamentService::on_start() {
  Room* r = room_of_player();
  msg::TMTStartReply reply;  // (also frees limiter slot 11)
  auto refuse = [&](std::uint8_t status, const char* why) {
    reply.f0 = status;
    tlog("TMTStart refused ({}): {}", status, why);
    host_.send(reply);
  };
  if (!r || !same_name(r->owner, r->player()->name)) return refuse(0xFF, "not the room master");  // no text
  if (r->phase == Phase::kPlaying) return refuse(2, "already in progress");
  if (r->members.size() < 2) return refuse(3, "at least 2 users are needed");
  if (!all_ready(*r)) return refuse(5, "not everybody is ready");
  if (!can_afford(r->fee)) return refuse(0, "a participant lacks the entry fee");
  reply.f0 = 1;
  host_.send(reply);
  start(*r);
}

void TournamentService::on_exit() {
  Room* r = room_of_player();
  if (!r) return;
  const std::string name = r->player()->name;
  // The client already left on its own (resets the room and the mode); the others hear
  // TMTExitNotify {name, 0} (GAMEIN 0x25). A fee paid for a running tournament is lost.
  tlog("'{}' leaves room {}{}", u8name(name), r->id, r->phase == Phase::kPlaying ? " during the tournament" : "");
  remove_member(*r, name, 0, false);
}

void TournamentService::on_purge(const std::string& name) {
  Room* r = room_of_player();
  msg::TMTPurgeReply reply;  // 1 -> the kick target cleared, 4 -> box 0x31
  if (!r || !same_name(r->owner, r->player()->name) || r->phase == Phase::kPlaying) {
    reply.f0 = 0;
    host_.send(reply);
    return;
  }
  if (same_name(name, r->owner)) {
    reply.f0 = 4;  // "You can't kick out the room master."
    host_.send(reply);
    return;
  }
  if (!r->find(name)) {
    reply.f0 = 0;
    host_.send(reply);
    return;
  }
  reply.f0 = 1;
  host_.send(reply);
  remove_member(*r, name, 1, true);  // TMTExitNotify {name, 1}: "... was kicked from the room"
}

// --------------------------------------------------------------------------- room life

void TournamentService::remove_member(Room& r, const std::string& name, std::uint8_t reason, bool tell_player) {
  auto it = std::find_if(r.members.begin(), r.members.end(), [&](const Member& m) { return same_name(m.name, name); });
  if (it == r.members.end()) return;
  const Member gone = *it;
  if (tell_player) {
    msg::TMTExitNotify n;
    n.f0 = gone.name;
    n.f1 = reason;
    send_to_player(r, n);
  }
  r.members.erase(it);
  if (gone.bot_id != 0) bots_.dismiss(gone.bot_id);
  const std::int32_t id = r.id;
  bool humans = false;
  for (const Member& m : r.members) humans = humans || m.player;
  if (!r.hosted && !humans) {
    delete_room(id);
    return;
  }
  if (r.members.empty()) {
    delete_room(id);
    return;
  }
  if (same_name(gone.name, r.owner)) {
    // The next member becomes the room master (GAMEIN 0x28).
    Member& next = r.members.front();
    r.owner = next.name;
    next.ready = 2;
    msg::TMTOwnerNotify o;
    o.f0 = r.owner;
    send_to_player(r, o);
  }
}

void TournamentService::delete_room(std::int32_t id) {
  auto it = std::find_if(rooms_.begin(), rooms_.end(), [id](const Room& r) { return r.id == id; });
  if (it == rooms_.end()) return;
  for (const Member& m : it->members) {
    if (m.bot_id != 0) bots_.dismiss(m.bot_id);
  }
  const int map = it->map;
  rooms_.erase(it);
  tlog("room {} closed", id);
  if (player_map_ == map) {
    msg::TMTDeleteNotify d;
    d.f0 = id;
    host_.send(d);
  }
}

void TournamentService::add_bot(Room& r, bool ready_later) {
  Member m = make_bot_member(r.map);
  m.ready = 0;
  m.ready_in = ready_later ? draw(rules_.tournament.bot_ready_s) : -1;
  r.members.push_back(m);
  msg::TMTJoinNotify n;  // "%s is participating in the tournament." + user added
  n.f0 = m.name;
  n.f1 = static_cast<std::int16_t>(m.grade);
  n.f2 = 0;
  send_to_player(r, n);
  tlog("bot '{}' joins room {}", m.name, r.id);
}

void TournamentService::start(Room& r) {
  r.phase = Phase::kPlaying;
  r.start_in = -1;
  r.left_s = r.minutes * rules_.tournament.seconds_per_minute;
  r.pot = static_cast<std::int64_t>(r.fee) * static_cast<std::int64_t>(r.members.size());
  for (Member& m : r.members) {
    m.best = m.total = 0;
    m.count = 0;
  }
  // ASSUMPTION A-L4-06: the entry fee is taken when the tournament starts (GAMEIN 0x2C warns
  // that quitting now loses it); bots pay a virtual fee into the pot.
  if (Member* me = r.player()) {
    CharacterRecord* c = host_.character ? host_.character() : nullptr;
    if (c) {
      c->gold -= r.fee;
      c->tournaments.fees_paid += r.fee;
      host_.save();
      host_.send_gold(*c);
    }
    (void)me;
  }
  msg::TMTStartNotify s;  // ranks from the user list, timer UI
  send_to_player(r, s);
  tlog("room {} starts: mode {}, {:.0f} s, {} participants, pot {}", r.id, r.mode, r.left_s, r.members.size(), r.pot);
}

void TournamentService::score(Room& r, Member& m, float length_cm) {
  ++m.count;
  m.best = std::max(m.best, length_cm);
  m.total += length_cm;
  tlog("room {}: '{}' catches {:.2f}cm (best {:.2f}, count {}, total {:.2f})", r.id, u8name(m.name), length_cm, m.best,
       m.count, m.total);
  send_rank(r, m);
}

void TournamentService::send_rank(const Room& r, const Member& m) {
  bool player = false;
  for (const Member& x : r.members) player = player || x.player;
  if (!player) return;
  // The panel shows as
  // "%.2fCm" for modes 1/3 and with "%d" for mode 2, and sorts by them
  // so f32 = the mode's length (best or total) and i16 = the fish count.
  msg::TMTRankNotify n;
  n.f0 = m.name;
  n.f1 = r.mode == 3 ? m.total : m.best;
  n.f2 = static_cast<std::int16_t>(std::min(m.count, 0x7FFF));
  pending_.push_back(std::move(n));
}

void TournamentService::flush() {
  if (pending_.empty()) return;
  auto out = std::move(pending_);
  pending_.clear();
  for (const auto& n : out) host_.send(n);
}

void TournamentService::on_fishing_sent(const net::Message& base) {
  const auto* f = dynamic_cast<const msg::FightingFinishReply*>(&base);
  if (!f || f->status != 1) return;
  Room* r = room_of_player();
  if (!r || r->phase != Phase::kPlaying) return;
  score(*r, *r->player(), f->at_10);
}

void TournamentService::finish(Room& r) {
  const TournamentRules& t = rules_.tournament;
  // The final order: the client's own sort (mode 2 by the count, else by the f32,
  // larger first); equal scores keep the join order (A-L4-08).
  std::vector<const Member*> order;
  for (const Member& m : r.members) order.push_back(&m);
  auto key = [&r](const Member* m) { return r.mode == 2 ? static_cast<double>(m->count) : (r.mode == 3 ? m->total : m->best); };
  std::stable_sort(order.begin(), order.end(), [&](const Member* a, const Member* b) { return key(a) > key(b); });
  const int n = static_cast<int>(order.size());
  int with_catch = 0;
  for (const Member* m : order) with_catch += m->count > 0 ? 1 : 0;
  std::vector<std::int32_t> prize(static_cast<std::size_t>(n), 0);
  if (with_catch == 0) {
    for (auto& p : prize) p = r.fee;  // nobody caught anything: fees back (A-L4-06)
  } else {
    const int paid = std::min({n, static_cast<int>(t.prize_shares.size()), with_catch});
    double sum = 0;
    for (int i = 0; i < paid; ++i) sum += t.prize_shares[static_cast<std::size_t>(i)];
    std::int64_t given = 0;
    for (int i = 0; i < paid && sum > 0; ++i) {
      prize[static_cast<std::size_t>(i)] =
          static_cast<std::int32_t>(std::floor(static_cast<double>(r.pot) * t.prize_shares[static_cast<std::size_t>(i)] / sum));
      given += prize[static_cast<std::size_t>(i)];
    }
    if (sum > 0) prize[0] += static_cast<std::int32_t>(r.pot - given);
  }
  Result res;
  res.room = r.id;
  res.mode = r.mode;
  res.pot = r.pot;
  msg::TMTFinishNotify fin;
  for (int i = 0; i < n; ++i) {
    const Member* m = order[static_cast<std::size_t>(i)];
    msg::TMTFinishNotify::EntriesEntry e;
    e.f0 = static_cast<std::uint8_t>(i + 1);
    e.f1 = m->name;
    e.f2 = prize[static_cast<std::size_t>(i)];
    fin.entries.push_back(e);
    res.lines.push_back({i + 1, m->name, static_cast<float>(key(m)), m->count, prize[static_cast<std::size_t>(i)], m->player});
    tlog("room {} result: {}. '{}' {:.2f} ({} fish) prize {}", r.id, i + 1, u8name(m->name), key(m), m->count,
         prize[static_cast<std::size_t>(i)]);
  }
  send_to_player(r, fin);
  for (const auto& line : res.lines) {
    if (!line.player) continue;
    CharacterRecord* c = host_.character ? host_.character() : nullptr;
    if (!c) break;
    c->gold += line.prize;
    TournamentLog& log = c->tournaments;
    ++log.played;
    if (line.rank == 1) ++log.wins;
    log.prize_total += line.prize;
    if (log.best_rank == 0 || line.rank < log.best_rank) log.best_rank = line.rank;
    log.last.room = r.id;
    log.last.mode = r.mode;
    log.last.rank = line.rank;
    log.last.participants = n;
    log.last.prize = line.prize;
    log.last.score = line.score;
    log.last.count = line.count;
    log.last.time = static_cast<std::uint32_t>(host_.now ? host_.now() : 0);
    host_.save();
    host_.send_gold(*c);
    tlog("'{}' finishes {} of {} and wins {} ping (gold {})", u8name(c->name), line.rank, n, line.prize, c->gold);
  }
  results_.push_back(std::move(res));
  if (results_.size() > 8) results_.erase(results_.begin());
  // Back to waiting: the client resets the ready marks itself (the
  // room master 2, everybody else 0); bots get ready again after a while.
  r.phase = Phase::kWaiting;
  r.left_s = 0;
  ++r.rounds;
  for (Member& m : r.members) {
    if (same_name(m.name, r.owner)) {
      m.ready = 2;
    } else {
      m.ready = 0;
      if (!m.player) m.ready_in = draw(t.bot_ready_s);
    }
  }
}

void TournamentService::tick(float dt) {
  for (std::size_t i = 0; i < rooms_.size(); ++i) {
    Room& r = rooms_[i];
    if (r.phase == Phase::kPlaying) {
      r.left_s -= dt;
      if (r.left_s <= 0) finish(r);
      continue;
    }
    // Bots coming into a player's room, bots getting ready.
    if (r.bots_to_join > 0 && static_cast<int>(r.members.size()) < r.max_users) {
      r.join_in -= dt;
      if (r.join_in <= 0) {
        --r.bots_to_join;
        r.join_in = draw(rules_.tournament.bot_join_s);
        add_bot(r, true);
      }
    }
    for (Member& m : r.members) {
      if (m.player || m.ready_in < 0) continue;
      m.ready_in -= dt;
      if (m.ready_in <= 0) {
        m.ready_in = -1;
        m.ready = 1;
        msg::TMTReadyNotify n;
        n.f0 = m.name;
        n.f1 = 1;
        send_to_player(r, n);
      }
    }
    // A bot-owned room starts by itself once the player is in and everybody is ready.
    if (r.hosted && r.player() && r.members.size() >= 2 && all_ready(r) && can_afford(r.fee)) {
      if (r.start_in < 0) r.start_in = rules_.tournament.host_start_delay_s;
      r.start_in -= dt;
      if (r.start_in <= 0) start(r);
    } else {
      r.start_in = -1;
    }
  }
}

nlohmann::json TournamentService::state_json() const {
  using nlohmann::json;
  json rooms = json::array();
  for (const Room& r : rooms_) {
    json members = json::array();
    for (const Member& m : r.members) {
      members.push_back({{"name", u8name(m.name)}, {"player", m.player}, {"bot", m.bot_id}, {"grade", m.grade},
                         {"ready", m.ready}, {"best", m.best}, {"total", m.total}, {"count", m.count}});
    }
    rooms.push_back({{"id", r.id},
                     {"map", r.map},
                     {"name", u8name(r.name)},
                     {"owner", u8name(r.owner)},
                     {"private", r.is_private()},
                     {"hosted", r.hosted},
                     {"mode", r.mode},
                     {"minutes", r.minutes},
                     {"fee", r.fee},
                     {"max_users", r.max_users},
                     {"level_limit", r.level_limit},
                     {"phase", r.phase == Phase::kPlaying ? "playing" : "waiting"},
                     {"left_s", r.left_s},
                     {"pot", r.pot},
                     {"rounds", r.rounds},
                     {"members", members}});
  }
  json results = json::array();
  for (const Result& res : results_) {
    json lines = json::array();
    for (const auto& l : res.lines) {
      lines.push_back({{"rank", l.rank}, {"name", u8name(l.name)}, {"score", l.score}, {"count", l.count},
                       {"prize", l.prize}, {"player", l.player}});
    }
    results.push_back({{"room", res.room}, {"mode", res.mode}, {"pot", res.pot}, {"lines", lines}});
  }
  json mine = nullptr;
  for (const Room& r : rooms_) {
    for (const Member& m : r.members) {
      if (m.player) mine = r.id;
    }
  }
  return {{"enabled", rules_.tournament.enabled}, {"rooms", rooms}, {"results", results}, {"player_room", mine}};
}

}  // namespace fc::world
