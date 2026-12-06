#include "fl_main/tmt_glue.h"

#include "engine/core/log.h"
#include "fl_main/client_session.h"
#include "fl_network/handlers/tmt_handlers.h"

namespace fc {

namespace t = ui::tmt;

TmtGlue::TmtGlue(ClientSession& session) : session_(session) { t::set_bridge(this); }

TmtGlue::~TmtGlue() {
  if (t::bridge() == this) t::set_bridge(nullptr);
}

t::View TmtGlue::view() const {
  const net::GameGlobals& g = session_.globals();
  const net::TmtClient& c = g.tmt;
  t::View v;
  for (const auto& r : c.rooms) v.rooms.push_back({r.id, r.name, r.state});
  v.room.id = c.room.id;
  v.room.name = c.room.name;
  v.room.owner = c.room.owner;
  v.room.max_users = c.room.max_users;
  v.room.minutes = c.room.minutes;
  v.room.fee = c.room.fee;
  v.room.mode = c.room.mode;
  v.room.level_index = c.room.level_index;
  v.room.is_private = c.room.is_private;
  for (const auto& u : c.users) v.users.push_back({u.name, u.grade, u.ready});
  for (const auto& r : c.ranks) v.ranks.push_back({r.rank, r.name, r.score, r.count, r.prize, r.grade_index});
  v.review = {c.review.owner, c.review.a, c.review.max_users, c.review.minutes, c.review.fee, c.review.level_index,
              c.review.mode};
  v.my_name = g.player.info.name;
  v.my_grade = g.player.info.grade;
  v.my_level = g.player.info.level;
  v.gold = static_cast<std::uint32_t>(g.player.info.gold);  // is unsigned
  v.clock_left = c.clock_left;
  v.selected_room = c.selected_room;
  return v;
}

int TmtGlue::flag(t::Flag f) const {
  const net::TmtClient& c = session_.globals().tmt;
  switch (f) {
    case t::Flag::kListUp: return c.list_frame;
    case t::Flag::kRoomUp: return c.room_frame;
    case t::Flag::kRankingUp: return c.f170;
  }
  return 0;
}

void TmtGlue::set_flag(t::Flag f, int v) {
  net::TmtClient& c = session_.globals().tmt;
  switch (f) {
    case t::Flag::kListUp: c.list_frame = v; break;
    case t::Flag::kRoomUp: c.room_frame = v; break;
    case t::Flag::kRankingUp: c.f170 = v; break;
  }
}

void TmtGlue::set_selected_room(int row) { session_.globals().tmt.selected_room = row; }
void TmtGlue::set_review_row(int row) { session_.globals().tmt.review_room_id = row; }
int TmtGlue::review_row() const { return session_.globals().tmt.review_room_id; }
void TmtGlue::clear_review() { session_.globals().tmt.review = net::TmtReview{}; }
void TmtGlue::clear_users() { session_.globals().tmt.users.clear(); }
void TmtGlue::set_password(const std::string& cp949) { session_.globals().tmt.password = cp949.substr(0, 63); }
std::string TmtGlue::password() const { return session_.globals().tmt.password; }

bool TmtGlue::timer_started() const { return session_.globals().tmt.timer_started != 0; }

// total = minutes * 60 s.
void TmtGlue::start_timer() {
  net::TmtClient& c = session_.globals().tmt;
  c.clock_left = static_cast<float>(c.room.minutes) * 60.0f;
  c.clock_running = true;
  c.timer_started = 1;
}

// stops measuring, the shown time stays.
void TmtGlue::stop_timer() {
  net::TmtClient& c = session_.globals().tmt;
  c.timer_started = 0;
  c.clock_running = false;
}

namespace {
bool sent(net::SendResult r) { return r == net::SendResult::kSent; }
}  // namespace

bool TmtGlue::list() { return sent(net::tmt_list(session_.net())); }

// The panels keep the reviewed ROW; the request carries the id.
bool TmtGlue::review(std::int32_t room_id) {
  net::GameGlobals& g = session_.globals();
  const int row = g.tmt.review_room_id;
  const bool ok = sent(net::tmt_review(session_.net(), g, room_id));
  g.tmt.review_room_id = row;
  return ok;
}

bool TmtGlue::join(int row, const std::string& password) {
  return sent(net::tmt_join_room(session_.net(), session_.globals(), row, password));
}

bool TmtGlue::create(const std::string& name, const std::string& password, int level_index, int max_users,
                     int minutes, int fee, int mode) {
  return sent(net::tmt_create_room(session_.net(), session_.globals(), session_, name, password, level_index, max_users,
                                   minutes, fee, mode));
}

bool TmtGlue::ready(bool on) { return sent(net::tmt_ready(session_.net(), on ? 1 : 0)); }
bool TmtGlue::start() { return sent(net::tmt_start(session_.net(), session_.globals(), session_)); }
void TmtGlue::exit() { net::tmt_exit(session_.net(), session_.globals(), session_); }
bool TmtGlue::purge(const std::string& name) { return sent(net::tmt_purge(session_.net(), name)); }
void TmtGlue::chat(int gamein_id) { session_.system_chat(gamein_id); }
bool TmtGlue::shop_open() const { return session_.globals().tmt.shop_open; }
void TmtGlue::set_shop_open(bool on) { session_.globals().tmt.shop_open = on; }
bool TmtGlue::results_pending() const { return session_.globals().tmt.results_shown != 0; }
void TmtGlue::clear_results_pending() { session_.globals().tmt.results_shown = 0; }
void TmtGlue::log(const std::string& line) { fc::log::line("[tmt] " + line); }

}  // namespace fc
