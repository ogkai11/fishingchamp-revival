// The server half of the quests (phase L2): accept, progress from catches, hand-in, rewards
// from REWARDATA, give up, and the QuestListNotify world-entry push.
//
//   StartQuestReq {quest} -> StartQuestReply {status, start time}
//   FinishQuestReq {quest, [container, slot]...}
//                                        -> FinishQuestReply {status, reward items}
//                                           + UpdateGoldNotify (ping rewards)
//                                           + UpdateExpNotify kind 1 (grade exp rewards)
//                                           + LevelUpNotify kind 1 per grade crossed
//   FailQuestReq {quest} -> FailQuestReply {status}
//   (world entry) -> QuestListNotify {id, start, state} per quest
//
// A quest's progress is what the client counts too: keep-net fish of the requested
// species (999 = any), at least RequestSize cm long, caught at or after the start time, up to
// Quantity. Rules and evidence: docs/quest_rules.md; numbers: data/world_rules.json "quests".
#pragma once

#include <array>
#include <cstdint>
#include <ctime>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "fl_network/generated/messages.h"
#include "world/inventory.h"
#include "world/profile.h"
#include "world/quest_log.h"
#include "world/quest_rules.h"

namespace fc::data {
struct GameData;
struct QuestRow;
}  // namespace fc::data

namespace fc::world {

struct WorldRules;

// Reply statuses (texts in the client log).
enum StartQuestStatus : int { kStartFail = 0, kStartOk = 1, kStartInvalidQuest = 2, kStartInvalidAdd = 3 };
enum FinishQuestStatus : int {
  kFinishFailed = 0,
  kFinishOk = 1,
  kFinishTimeOut = 2,
  kFinishInvalidQuest = 3,
  kFinishInvalidQuestItem = 4,
  kFinishInvalidUpdate = 5,
  kFinishInvalidInven = 6,
  kFinishInvalidInvenSlot = 7,
  kFinishInvalidQuestItemDelete = 8,
  kFinishInvalidFishId = 9,
  kFinishInvalidItemId = 10,
  kFinishInvalidFishCount = 11,
  kFinishInvalidItemCount = 12,
};
enum FailQuestStatus : int { kFailFailed = 0, kFailOk = 1, kFailInvalidQuest = 2, kFailInvalidDelete = 3 };

inline constexpr std::int32_t kAnyFish = 999;  // RequestFishID 999

// the bag the client searches for (and the quest reward handler
// accepts) an item category in: 1..7 -> 1, 8..13 -> 2, 17 -> 4, else 0.
int quest_item_container(int category);

// One REWARDATA entry resolved to what the world gives.
struct QuestReward {
  enum class Kind { kPing, kGradeExp, kItem, kUnknown };
  std::int32_t number = 0;   // REWARDATA RewardNum
  Kind kind = Kind::kUnknown;
  std::int64_t amount = 0;   // ping, grade exp, or item units
  std::uint32_t item_key = 0;
  std::string text;          // REWARDATA Text without the line end
};
// A-L2-01: "Quest Money.tga" + "<n> Ping" = ping, "GradeExp.tga" + "<n> exp" = grade exp, any
// other image = the ITEM.FOB item of that name (else of that texture), A-L2-05 units.
std::vector<QuestReward> resolve_rewards(const data::GameData& data, const QuestRules& rules, const data::QuestRow& q);

// The hand-in counts of a quest for a character (rules).
struct QuestProgress {
  std::array<int, 4> have{};  // fish 1, fish 2, item 1 units, item 2 units
  std::array<int, 4> need{};
  bool complete() const {
    for (int i = 0; i < 4; ++i) {
      if (have[static_cast<std::size_t>(i)] < need[static_cast<std::size_t>(i)]) return false;
    }
    return true;
  }
};
QuestProgress quest_progress(const CharacterRecord& c, const data::QuestRow& q, std::uint32_t start,
                             int keep_net_capacity, const WorldRules& rules);

// How the quest service reaches the rest of the world service.
struct QuestHost {
  std::function<CharacterRecord*()> character;
  std::function<void(const net::Message&)> send;     // game connection
  std::function<void()> save;
  std::function<std::time_t()> now;
  std::function<int()> map_index;                    // -1 outside a zone
  std::function<std::int32_t()> object_id;           // LevelUpNotify target
  std::function<std::uint32_t()> next_uid;           // item serials
};

class QuestService {
 public:
  QuestService(const WorldRules& rules, const data::GameData* data, QuestHost host);

  bool available() const { return data_ != nullptr; }

  net::msg::QuestListNotify quest_list(const CharacterRecord& c) const;
  void on_start(const net::msg::StartQuestReq& m);
  void on_finish(const net::msg::FinishQuestReq& m);
  void on_fail(const net::msg::FailQuestReq& m);
  // After a fish went into the keep-net (W4 catch): logs the active quest's progress.
  void on_keep_net_changed();

  // /quests for `expect world` and tests: {active, list: [{quest, name, state, start, have, need}]}
  nlohmann::json state_json() const;

 private:
  void send(const net::Message& m) const;
  std::uint32_t now() const;
  int keep_net_capacity() const;

  const WorldRules& rules_;
  const data::GameData* data_;
  QuestHost host_;
};

}  // namespace fc::world
