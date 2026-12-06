// L4: the headless tournament actions of the scenario runner (`front tmt ...`) and the
// /client/tmt view of the FLTournament state the TMT handlers write. The FlCTournament* panels
// (Tournament.mpd) are the UI lane's; these actions do what their buttons do.
//
//   front tmt list show the room list (UI 0x2082401 -> TMTListReq)
//   front tmt review <room id> room info (TMTReviewReq)
//   front tmt create <name> <mode 1..3> <minutes> <max users> <fee> [level index 0..9] [password]
//                                          create panel OK; '_' in the
//                                          name stands for a space
//   front tmt join <room id> [password] room list row of that id + join
//   front tmt ready [0|1] ready button (TMTReadyReq)
//   front tmt start start button of the room master
//   front tmt exit leave (TMTExitReq + local reset)
//   front tmt kick <name> kick (TMTPurgeReq)
#include <algorithm>
#include <charconv>
#include <format>

#include "engine/core/log.h"
#include "engine/core/text.h"
#include "fl_main/client_session.h"
#include "fl_main/fl_app.h"
#include "fl_network/handlers/tmt_handlers.h"

namespace fc {

bool ClientSession::tmt_action(const std::vector<std::string>& w, std::string& error) {
  auto to_int = [](const std::string& s, int& v) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
  };
  if (app_.state() != FLApp::kMainGame) {
    error = "tournaments need state 7";
    return false;
  }
  auto sent = [&error](net::SendResult r, const char* what) {
    if (r == net::SendResult::kSent) return true;
    error = r == net::SendResult::kDropped ? std::string("dropped by the send limiter")
                                           : std::format("{}: refused by the client's own checks / not connected", what);
    return false;
  };
  int a = 0, b = 0, c = 0, d = 0, e = 0;
  if (w.size() == 2 && w[1] == "list") return sent(net::tmt_list(net_), "list");
  if (w.size() == 3 && w[1] == "review" && to_int(w[2], a)) return sent(net::tmt_review(net_, g_, a), "review");
  if ((w.size() >= 7 && w.size() <= 9) && w[1] == "create" && to_int(w[3], a) && to_int(w[4], b) && to_int(w[5], c) &&
      to_int(w[6], d)) {
    std::string name = w[2];
    std::replace(name.begin(), name.end(), '_', ' ');
    if (w.size() >= 8 && !to_int(w[7], e)) {
      error = "level index must be 0..9";
      return false;
    }
    if (w.size() < 8) e = 9;
    const std::string pw = w.size() == 9 ? w[8] : std::string();
    return sent(net::tmt_create_room(net_, g_, *this, name, pw, e, c, b, d, a), "create");
  }
  if ((w.size() == 3 || w.size() == 4) && w[1] == "join" && to_int(w[2], a)) {
    int row = -1;
    for (std::size_t i = 0; i < g_.tmt.rooms.size(); ++i) {
      if (g_.tmt.rooms[i].id == a) row = static_cast<int>(i);
    }
    if (row < 0) {
      error = std::format("room {} is not in the room list (front tmt list first)", a);
      return false;
    }
    return sent(net::tmt_join_room(net_, g_, row, w.size() == 4 ? w[3] : std::string()), "join");
  }
  if ((w.size() == 2 || w.size() == 3) && w[1] == "ready" && (w.size() == 2 || to_int(w[2], a))) {
    return sent(net::tmt_ready(net_, static_cast<std::uint8_t>(w.size() == 2 ? 1 : a)), "ready");
  }
  if (w.size() == 2 && w[1] == "start") return sent(net::tmt_start(net_, g_, *this), "start");
  if (w.size() == 2 && w[1] == "exit") return sent(net::tmt_exit(net_, g_, *this), "exit");
  if (w.size() == 3 && w[1] == "kick") return sent(net::tmt_purge(net_, w[2]), "kick");
  error = "usage: front tmt list | review <id> | create <name> <mode> <minutes> <users> <fee> [level 0..9] [password] | "
          "join <id> [password] | ready [0|1] | start | exit | kick <name>";
  return false;
}

nlohmann::json ClientSession::tmt_state_json() const {
  using nlohmann::json;
  const net::TmtClient& t = g_.tmt;
  json rooms = json::array();
  for (const auto& r : t.rooms) rooms.push_back({{"id", r.id}, {"name", text::cp949_to_utf8(r.name)}, {"state", r.state}});
  json users = json::array();
  for (const auto& u : t.users) users.push_back({{"name", text::cp949_to_utf8(u.name)}, {"grade", u.grade}, {"ready", u.ready}});
  json ranks = json::array();
  for (const auto& r : t.ranks) {
    ranks.push_back({{"rank", r.rank}, {"name", text::cp949_to_utf8(r.name)}, {"score", r.score}, {"count", r.count},
                     {"prize", r.prize}, {"grade_index", r.grade_index}, {"object_id", r.object_id}});
  }
  return {{"rooms", rooms},
          {"room",
           {{"id", t.room.id},
            {"name", text::cp949_to_utf8(t.room.name)},
            {"owner", text::cp949_to_utf8(t.room.owner)},
            {"mode", t.room.mode},
            {"minutes", t.room.minutes},
            {"fee", t.room.fee},
            {"max_users", t.room.max_users},
            {"level_index", t.room.level_index}}},
          {"users", users},
          {"review",  // L4c: the review block and the frame flags the panels set
           {{"owner", text::cp949_to_utf8(t.review.owner)},
            {"max_users", t.review.max_users},
            {"minutes", t.review.minutes},
            {"fee", t.review.fee},
            {"mode", t.review.mode}}},
          {"frames", {{"list", t.list_frame}, {"room", t.room_frame}, {"ranking", t.f170}}},
          {"password", text::cp949_to_utf8(t.password)},
          {"ranks", ranks},
          {"started", t.started},
          {"game_mode", t.game_mode},
          {"clock_left", t.clock_left},
          {"create_status", t.create_status},
          {"join_status", t.join_status},
          {"start_status", t.start_status},
          {"purge_status", t.purge_status},
          {"rank_updates", t.rank_updates},
          {"finishes", t.finishes},
          {"effects", t.effects.size()}};
}

}  // namespace fc
