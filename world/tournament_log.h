// What tournaments leave on a character (phase L4), saved in profile.json under "tournaments":
// how many were played and won, the ping won in total and the last result.
#pragma once

#include <cstdint>
#include <string>

#include <nlohmann/json.hpp>

namespace fc::world {

struct TournamentLog {
  std::uint32_t played = 0;       // tournaments finished as a participant
  std::uint32_t wins = 0;         // finished first
  std::int64_t prize_total = 0;   // ping won (prizes, refunds included)
  std::int64_t fees_paid = 0;     // ping paid at TMTStartNotify
  int best_rank = 0;              // 0 = none yet
  struct Last {
    std::int32_t room = 0;
    int mode = 0, rank = 0, participants = 0;
    std::int32_t prize = 0;
    float score = 0;
    int count = 0;
    std::uint32_t time = 0;
  } last;

  nlohmann::json to_json() const {
    return {{"played", played},     {"wins", wins},
            {"prize_total", prize_total}, {"fees_paid", fees_paid},
            {"best_rank", best_rank},
            {"last",
             {{"room", last.room},
              {"mode", last.mode},
              {"rank", last.rank},
              {"participants", last.participants},
              {"prize", last.prize},
              {"score", last.score},
              {"count", last.count},
              {"time", last.time}}}};
  }
  static bool from_json(const nlohmann::json& j, TournamentLog& out, std::string& error) {
    try {
      out = TournamentLog{};
      out.played = j.value("played", 0u);
      out.wins = j.value("wins", 0u);
      out.prize_total = j.value("prize_total", std::int64_t{0});
      out.fees_paid = j.value("fees_paid", std::int64_t{0});
      out.best_rank = j.value("best_rank", 0);
      if (j.contains("last")) {
        const auto& l = j.at("last");
        out.last.room = l.value("room", 0);
        out.last.mode = l.value("mode", 0);
        out.last.rank = l.value("rank", 0);
        out.last.participants = l.value("participants", 0);
        out.last.prize = l.value("prize", 0);
        out.last.score = l.value("score", 0.0f);
        out.last.count = l.value("count", 0);
        out.last.time = l.value("time", 0u);
      }
      return true;
    } catch (const std::exception& e) {
      error = std::string("tournaments: ") + e.what();
      return false;
    }
  }
};

}  // namespace fc::world
