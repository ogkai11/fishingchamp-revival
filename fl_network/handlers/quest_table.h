// Fills the client's FLQuestData tables (QuestClient) from the loaded QUESTDATA / REWARDATA /
// SPEECHDATA (fl_data, A2). Header-only on purpose: fl_network does not link fl_data; the app
// (fl_main/client_session) and the tests, which do, include this.
//
// selected character index, the three loaders,
// then. The loader sets every row's (available).
#pragma once

#include "fl_data/quest_data.h"
#include "fl_network/handlers/game_globals.h"
#include "fl_network/handlers/quest_handlers.h"

namespace fc::net {

inline void load_quest_table(GameGlobals& g, const data::QuestData& d) {
  QuestClient& q = g.quest;
  q.quests.clear();
  q.rewards.clear();
  q.speech.clear();
  for (const data::QuestRow& r : d.quests) {
    QuestDef x;
    x.number = r.number;
    x.name = r.name;
    x.req_level = r.req_level;
    x.req_grade = r.req_grade;
    x.map = r.map;
    x.time_limit = r.time_limit;
    x.reward = r.reward;
    x.request_fish = r.request_fish;
    x.request_size = r.request_size;
    x.quantity = r.quantity;
    x.request_item1 = r.request_item1;
    x.request_item2 = r.request_item2;
    x.start = static_cast<std::uint32_t>(r.a0);  // 0 from the loader
    x.state = r.a4;                              // 1 from the loader
    q.quests.push_back(std::move(x));
  }
  for (const data::RewardRow& r : d.rewards) q.rewards.push_back(RewardDef{r.number, r.image, r.text});
  for (const data::SpeechRow& r : d.speech) q.speech.push_back(SpeechDef{r.quest, r.number, r.type, r.speech});
  q.char_index = static_cast<std::int32_t>(g.selected_char);
  q.loaded = true;
  quest_reset(q);
  quest_build_available(g);
}

}  // namespace fc::net
