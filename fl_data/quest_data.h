// FLQuestData (FL_DATA\FLQuestData.cpp): QUESTDATA.TXT, REWARDATA.TXT, SPEECHDATA.TXT.
//
// All three: tab-separated lines read with GetString (CRLF folded to "\n"), the first line is a
// header, reading stops at a line starting with "END" or at the end of the entry. Fields come
// from strtok(line, "\t") (empty fields collapse); the last field keeps the line's "\n".
// Sub-lists inside a quest field are split with strtok(field, ",") and converted with
// ftol(atof(token)).
//   REWARDATA: 0x84-byte rows {int number; char image[0x40]; char text[0x40]}
//   SPEECHDATA: 0x8C-byte rows {int quest, line, type; char speech[0x80]}
//   QUESTDATA: 0xA8-byte rows (layout below), then a per-quest state array of
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "engine/assets/igd_stream.h"
#include "fl_data/load_log.h"

namespace fc::assets {
class Vfs;
}

namespace fc::data {

struct RewardRow {
  std::int32_t number = 0;  // RewardNum
  std::string image;        // Image ("Quest Money.tga")
  std::string text;         // Text ("10000 Ping\n": keeps the line end)
};

struct SpeechRow {
  std::int32_t quest = 0;   // QuestNumber
  std::int32_t number = 0;  // Number (line within the speech)
  std::int32_t type = 0;    // Type (1 offer, 2 goal, 3 not done, 4 done [I: from text])
  std::string speech;       // (keeps the line end; "\n" alone for a blank line)
};

struct QuestRow {
  std::int32_t number = 0;                          // QuestNumber
  std::string name;                                 // QuestName char[0x40]
  std::int32_t req_level = 0;                       // ReqLevel
  std::int32_t req_grade = 0;                       // ReqGrade
  std::int32_t map = 0;                             // Map (compared with the map index)
  std::int32_t time_limit = 0;                      // TimeLimit (seconds [I])
  std::array<std::int32_t, 5> reward{};             // Reward: REWARDATA numbers
  std::array<std::int32_t, 2> request_fish{-1, -1}; // RequestFishID (default -1)
  std::array<std::int32_t, 2> request_size{};       // RequestSize
  std::array<std::int32_t, 4> quantity{};           // Quantity
  std::array<std::int32_t, 3> request_item1{};      // RequestItem1
  std::array<std::int32_t, 3> request_item2{};      // RequestItem2
  std::int32_t a0 = 0;                              // set to 0 by the loader
  std::int32_t a4 = 1;                              // set to 1 by the loader
};

struct QuestData {
  std::vector<QuestRow> quests;
  std::vector<RewardRow> rewards;
  std::vector<SpeechRow> speech;
  const QuestRow* find_quest(std::int32_t number) const;
  const RewardRow* find_reward(std::int32_t number) const;
};

bool read_reward_data(assets::IgdStream s, std::vector<RewardRow>& out);
bool read_speech_data(assets::IgdStream s, std::vector<SpeechRow>& out);
bool read_quest_data(assets::IgdStream s, std::vector<QuestRow>& out);

// QUESTDATA, then REWARDATA, then SPEECHDATA.
bool load_quest_data(const assets::Vfs& vfs, QuestData& out, LoadLog& log);

}  // namespace fc::data
