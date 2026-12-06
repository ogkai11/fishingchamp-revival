#include "world/quest_log.h"

#include <string>

namespace fc::world {

using nlohmann::json;

const char* quest_state_name(QuestState s) {
  switch (s) {
    case QuestState::kDone: return "done";
    case QuestState::kAvailable: return "available";
    case QuestState::kActive: return "active";
  }
  return "?";
}

QuestState QuestLog::state_of(std::int32_t number) const {
  const QuestRecord* r = find(number);
  return r ? r->state : QuestState::kAvailable;
}

const QuestRecord* QuestLog::find(std::int32_t number) const {
  auto it = quests.find(number);
  return it == quests.end() ? nullptr : &it->second;
}

std::int32_t QuestLog::active() const {
  for (const auto& [n, r] : quests) {
    if (r.state == QuestState::kActive) return n;
  }
  return 0;
}

json QuestLog::to_json() const {
  json a = json::array();
  for (const auto& [n, r] : quests) {
    a.push_back({{"quest", n},
                 {"state", quest_state_name(r.state)},
                 {"start", r.start},
                 {"finished", r.finished},
                 {"completions", r.completions},
                 {"abandoned", r.abandoned}});
  }
  return a;
}

bool QuestLog::from_json(const json& j, QuestLog& out, std::string& error) {
  try {
    QuestLog log;
    if (!j.is_array()) {
      error = "quests must be an array";
      return false;
    }
    for (const json& e : j) {
      QuestRecord r;
      const std::string s = e.at("state").get<std::string>();
      if (s == "done") {
        r.state = QuestState::kDone;
      } else if (s == "available") {
        r.state = QuestState::kAvailable;
      } else if (s == "active") {
        r.state = QuestState::kActive;
      } else {
        error = "quest state '" + s + "' unknown";
        return false;
      }
      r.start = e.value("start", 0u);
      r.finished = e.value("finished", 0u);
      r.completions = e.value("completions", 0u);
      r.abandoned = e.value("abandoned", 0u);
      log.quests[e.at("quest").get<std::int32_t>()] = r;
    }
    out = std::move(log);
    return true;
  } catch (const std::exception& e) {
    error = std::string("quests: ") + e.what();
    return false;
  }
}

}  // namespace fc::world
