#include "fl_data/quest_data.h"

#include "engine/assets/vfs.h"
#include "fl_data/crt.h"
#include "fl_data/item_manager.h"

namespace fc::data {

namespace {

constexpr std::string_view kTab = "\t";
constexpr std::string_view kComma = ",";

// The shared loop: skip the header line, then hand each line to `row` until "END" or the end.
template <class F>
void for_each_row(assets::IgdStream& s, F&& row) {
  std::string line;
  s.get_string(line, 0x400);  // header
  bool more = s.get_string(line, 0x400);
  while (more && line.compare(0, 3, "END") != 0) {
    row(line);
    more = s.get_string(line, 0x400);
  }
}

std::string tok_str(StrTok& t) { return t.next(kTab).value_or(std::string()); }

// strtok(field, ",") n times, each through ftol(atof()). The original calls atof on NULL when a
// field has fewer values (a crash); the port stores 0.
template <std::size_t N>
void sub_list(const std::string& field, std::array<std::int32_t, N>& out) {
  StrTok t(field);
  for (std::size_t i = 0; i < N; ++i) out[i] = c_ftol(atof_tok(t.next(kComma)));
}

}  // namespace

const QuestRow* QuestData::find_quest(std::int32_t number) const {
  for (const auto& q : quests) {
    if (q.number == number) return &q;
  }
  return nullptr;
}

const RewardRow* QuestData::find_reward(std::int32_t number) const {
  for (const auto& r : rewards) {
    if (r.number == number) return &r;
  }
  return nullptr;
}

bool read_reward_data(assets::IgdStream s, std::vector<RewardRow>& out) {
  out.clear();
  for_each_row(s, [&](const std::string& line) {
    StrTok t(line);
    RewardRow r;
    r.number = atoi_tok(t.next(kTab));
    r.image = tok_str(t);
    r.text = tok_str(t);
    out.push_back(std::move(r));
  });
  return true;
}

bool read_speech_data(assets::IgdStream s, std::vector<SpeechRow>& out) {
  out.clear();
  for_each_row(s, [&](const std::string& line) {
    StrTok t(line);
    SpeechRow r;
    r.quest = atoi_tok(t.next(kTab));
    r.number = atoi_tok(t.next(kTab));
    r.type = atoi_tok(t.next(kTab));
    r.speech = tok_str(t);
    out.push_back(std::move(r));
  });
  return true;
}

bool read_quest_data(assets::IgdStream s, std::vector<QuestRow>& out) {
  out.clear();
  for_each_row(s, [&](const std::string& line) {
    StrTok t(line);
    QuestRow q;
    q.number = atoi_tok(t.next(kTab));
    q.name = tok_str(t);
    q.req_level = atoi_tok(t.next(kTab));
    q.req_grade = atoi_tok(t.next(kTab));
    q.map = atoi_tok(t.next(kTab));
    q.time_limit = atoi_tok(t.next(kTab));
    const std::string reward = tok_str(t), fish = tok_str(t), size = tok_str(t),
                      quantity = tok_str(t), item1 = tok_str(t), item2 = tok_str(t);
    sub_list(reward, q.reward);
    sub_list(fish, q.request_fish);
    sub_list(size, q.request_size);
    sub_list(quantity, q.quantity);
    sub_list(item1, q.request_item1);
    sub_list(item2, q.request_item2);
    out.push_back(std::move(q));
  });
  return true;
}

bool load_quest_data(const assets::Vfs& vfs, QuestData& out, LoadLog& log) {
  bool ok = true;
  assets::IgdStream s;
  if (open_ngr(vfs, "QUESTDATA.TXT", s, log, "FLQuestData.cpp:0x159")) {
    log.line("QUESTDATA.TXT Load OK!.");
    read_quest_data(std::move(s), out.quests);
  } else {
    ok = false;
  }
  if (open_ngr(vfs, "REWARDATA.TXT", s, log, "FLQuestData.cpp:0x101")) {
    log.line("REWARDATA.TXT Load OK!.");
    read_reward_data(std::move(s), out.rewards);
  } else {
    ok = false;
  }
  if (open_ngr(vfs, "SPEECHDATA.TXT", s, log, "FLQuestData.cpp:0x12C")) {
    log.line("SPEECHDATA.TXT Load OK!.");
    read_speech_data(std::move(s), out.speech);
  } else {
    ok = false;
  }
  return ok;
}

}  // namespace fc::data
