// The client's quest state (phase L2): FLQuestData's runtime object (FL_DATA\FLQuestData.cpp,
// the global) plus the few FLQuestPannel ("Quest.mpd" panel class tag
// 0x2083501) fields the quest handlers read.
//
// The original keeps the QUESTDATA rows (0xA8 bytes each) inside FLQuestData with two runtime
// fields per row: the quest's start time and its state. QuestClient mirrors that:
// `quests` is the QUESTDATA table (filled from fl_data by the app, quest_table.h) and every
// row carries `start` and `state`. Every member names the original offset or address.
//
// Row states (writes the QuestListNotify value, reset):
//   0 done (finished, never offered again), 1 available (the loader's default), 2 in progress.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace fc::net {

inline constexpr int kQuestDone = 0;       // (FinishQuestReply 1)
inline constexpr int kQuestAvailable = 1;  // loader default (FailQuestReply 1)
inline constexpr int kQuestActive = 2;     // QuestList / StartQuestReply 1
inline constexpr int kQuestAnyFish = 999;  // RequestFishID 999 = any fish (STRINGDATA 0x54)
inline constexpr int kQuestSelSlots = 20;  // 0x14 entries per selection array

// One QUESTDATA row as FLQuestData holds it (0xA8 bytes, loader).
struct QuestDef {
  std::int32_t number = 0;
  std::string name;
  std::int32_t req_level = 0;
  std::int32_t req_grade = 0;
  std::int32_t map = 0;                             // compared with the map index
  std::int32_t time_limit = 0;                      // seconds (timer)
  std::array<std::int32_t, 5> reward{};             // REWARDATA numbers
  std::array<std::int32_t, 2> request_fish{-1, -1};
  std::array<std::int32_t, 2> request_size{};       // minimum length cm
  std::array<std::int32_t, 4> quantity{};           // fish1, fish2, item1, item2
  std::array<std::int32_t, 3> request_item1{};      // {category, key byte 1, number}
  std::array<std::int32_t, 3> request_item2{};
  std::uint32_t start = 0;                          // start time (time_t)
  std::int32_t state = kQuestAvailable;             // 0 done / 1 available / 2 in progress
};

// One REWARDATA row (0x84 bytes; image, text).
struct RewardDef {
  std::int32_t number = 0;
  std::string image;
  std::string text;
};

// One SPEECHDATA row (0x8C bytes; finds a line, counts them).
struct SpeechDef {
  std::int32_t quest = 0, line = 0, type = 0;  // type 1 offer, 2 goal, 3 not done, 4 done
  std::string speech;
};

struct QuestClient {
  std::vector<QuestDef> quests;     // vector<0xA8 rows> (QUESTDATA)
  std::vector<RewardDef> rewards;   // vector<0x84 rows> (REWARDATA)
  std::vector<SpeechDef> speech;    // vector<0x8C rows> (SPEECHDATA)
  bool loaded = false;              // the app filled the three tables (quest_table.h)

  std::int32_t f24 = 0;             // (returns 0 while set) [I: never written]
  std::int32_t selected_quest = 0;  // quest number picked in the list / current
  std::int32_t current_quest = 0;   // quest number in progress, 0 = none
  std::vector<int> available;       // row indexes offered on this map, -1 = end
  int available_count = 0;
  std::int32_t needs_fish = 0;
  std::int32_t needs_items = 0;
  std::int32_t time_limit = 0;      // the current quest's limit
  // Hand-in selection (sets -1): keep-net slots for RequestFish 1 / 2 and bag
  // slots for RequestItem 1 / 2; FinishQuestReq sends them.
  std::array<std::int32_t, kQuestSelSlots> fish_sel1{};
  std::array<std::int32_t, kQuestSelSlots> item_sel1{};
  std::array<std::int32_t, kQuestSelSlots> fish_sel2{};
  std::array<std::int32_t, kQuestSelSlots> item_sel2{};
  std::int32_t item_container1 = 0;  // container of item_sel1
  std::int32_t item_container2 = 0;
  std::int32_t char_index = 0;
  std::int32_t npc_talk = 0;         // when the quest NPC opened a panel
  std::uint32_t ui_busy = 0;         // while a quest panel is up
  std::uint32_t list_shown = 0;      // when opened the quest list (0x2083500)
  std::uint32_t pelikan_shown = 0;   // sets it on the portrait's show (2), clears it on hide (1)
  bool hud_view = false;             // the panel was opened by the HUD Quest button
                                     //   Give up shown, Complete hidden, speech type 2

  // FLQuestPannel (class tag 0x2083501) fields the handlers use. `panel_open` stands for
  // " finds the panel": the reply handlers act only then.
  bool panel_open = false;
  std::int32_t panel_quest = 0;      // quest number shown
  std::int32_t panel_index = -1;     // its row index (list click), -1 = none
  std::int32_t panel_mode = 0;       // 0..4 (1 offer, 2 progress, 3 complete, 4 timed out)
  std::int32_t speech_quest = 0;     // FLCQuestBox
  std::int32_t speech_type = 0;      // FLCQuestBox
  std::string progress_text;         // what puts into the panel (text)
  std::array<int, 4> pending{};      // fish1, fish2, item1, item2
                                     //   still missing (1) or satisfied (0)
  // The time-limit window (FLCQuestTime): seconds left, set.
  bool timer_running = false;
  float timer_left = 0.0f;
  std::int32_t timer_flag_dc = 0;    // of that window, cleared

  // Counters for tests and logs (not in the original).
  int quest_list_records = 0;
  int start_replies = 0, finish_replies = 0, fail_replies = 0;
  int last_start_status = -1, last_finish_status = -1, last_fail_status = -1;
  int rewards_received = 0;

  QuestDef* row(int index) {
    return index >= 0 && index < static_cast<int>(quests.size()) ? &quests[static_cast<std::size_t>(index)] : nullptr;
  }
  const QuestDef* row(int index) const {
    return index >= 0 && index < static_cast<int>(quests.size()) ? &quests[static_cast<std::size_t>(index)] : nullptr;
  }
  // row index of quest `number`, or -1.
  int index_of(std::int32_t number) const {
    for (std::size_t i = 0; i < quests.size(); ++i) {
      if (quests[i].number == number) return static_cast<int>(i);
    }
    return -1;
  }
  // REWARDATA row of `number`, or nullptr.
  const RewardDef* reward(std::int32_t number) const {
    for (const RewardDef& r : rewards) {
      if (r.number == number) return &r;
    }
    return nullptr;
  }
};

}  // namespace fc::net
