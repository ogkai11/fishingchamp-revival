// What quests leave on a character (phase L2), saved in profile.json under "quests": per quest
// number its state (the client's row values), the start time (the time_t the
// client compares catch times with) and when it was finished. Quests a character never touched
// have no entry and count as available.
#pragma once

#include <cstdint>
#include <map>
#include <string>

#include <nlohmann/json.hpp>

namespace fc::world {

// Row states as the client keeps them (FLQuestData row; QuestListNotify field 3).
enum class QuestState : int { kDone = 0, kAvailable = 1, kActive = 2 };

struct QuestRecord {
  QuestState state = QuestState::kAvailable;
  std::uint32_t start = 0;        // time_t of StartQuestReq (0 unless active)
  std::uint32_t finished = 0;     // time_t of the successful FinishQuestReq (0 = never)
  std::uint32_t completions = 0;  // successful hand-ins
  std::uint32_t abandoned = 0;    // FailQuestReq 1 count
};

struct QuestLog {
  std::map<std::int32_t, QuestRecord> quests;  // by QUESTDATA QuestNumber

  QuestState state_of(std::int32_t number) const;
  const QuestRecord* find(std::int32_t number) const;
  QuestRecord& at(std::int32_t number) { return quests[number]; }
  // The quest in progress (state 2), or 0.
  std::int32_t active() const;

  nlohmann::json to_json() const;
  static bool from_json(const nlohmann::json& j, QuestLog& out, std::string& error);
};

const char* quest_state_name(QuestState s);

}  // namespace fc::world
