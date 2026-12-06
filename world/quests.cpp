#include "world/quests.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <limits>
#include <set>

#include "engine/core/log.h"
#include "engine/core/text.h"
#include "fl_data/game_data.h"
#include "world/progression.h"
#include "world/rules.h"
#include "world/shop.h"

namespace fc::world {

namespace msg = fc::net::msg;
using nlohmann::json;

namespace {

void qlog(std::string_view text) { fc::log::line(std::string("[world] ") + std::string(text)); }

template <class... Args>
void qlogf(std::format_string<Args...> fmt, Args&&... args) {
  qlog(std::format(fmt, std::forward<Args>(args)...));
}

std::string lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

std::string trim(std::string_view s) {
  std::size_t a = 0, b = s.size();
  while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
  while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
  return std::string(s.substr(a, b - a));
}

// The number a REWARDATA text starts with ("10000 Ping\n" -> 10000), or -1.
std::int64_t leading_number(std::string_view text) {
  const std::string t = trim(text);
  std::int64_t v = 0;
  std::size_t i = 0;
  for (; i < t.size() && std::isdigit(static_cast<unsigned char>(t[i])); ++i) v = v * 10 + (t[i] - '0');
  return i == 0 ? -1 : v;
}

std::uint32_t key_of(const std::array<std::int32_t, 3>& k) {
  return ((static_cast<std::uint32_t>(k[0]) & 0xFF) << 16) | ((static_cast<std::uint32_t>(k[1]) & 0xFF) << 8) |
         (static_cast<std::uint32_t>(k[2]) & 0xFF);
}

// RequestItem matching: number 0 = any item of that category and key byte 1, else
// the exact key.
bool item_matches(const std::array<std::int32_t, 3>& req, std::uint32_t key) {
  if (key_of(req) == 0) return false;
  if (req[2] == 0) return key_category(key) == req[0] && key_avatar(key) == req[1];
  return key == key_of(req);
}

// Fish request matching (index 0 or 1).
bool fish_matches(const data::QuestRow& q, int k, const FishInstance& f, std::uint32_t start) {
  const std::int32_t want = q.request_fish[static_cast<std::size_t>(k)];
  if (want == -1) return false;
  if (want != kAnyFish && static_cast<std::int32_t>(f.fish_id) != want) return false;
  if (static_cast<std::int32_t>(f.caught_time - start) < 0) return false;
  return static_cast<float>(q.request_size[static_cast<std::size_t>(k)]) <= f.length_cm;
}

// Units needed per request (fish 2 only when asked; 999 makes fish 2 unused).
std::array<int, 4> needs_of(const data::QuestRow& q) {
  std::array<int, 4> n{};
  n[0] = q.request_fish[0] != -1 ? std::max(0, q.quantity[0]) : 0;
  n[1] = q.request_fish[1] != -1 && q.request_fish[0] != kAnyFish ? std::max(0, q.quantity[1]) : 0;
  n[2] = key_of(q.request_item1) != 0 ? std::max(0, q.quantity[2]) : 0;
  n[3] = key_of(q.request_item2) != 0 ? std::max(0, q.quantity[3]) : 0;
  return n;
}

const char* kind_name(QuestReward::Kind k) {
  switch (k) {
    case QuestReward::Kind::kPing: return "ping";
    case QuestReward::Kind::kGradeExp: return "grade_exp";
    case QuestReward::Kind::kItem: return "item";
    default: return "unknown";
  }
}

}  // namespace

// ---------------------------------------------------------------- rules

bool parse_quest_rules(const json& j, QuestRules& out, std::string& error) {
  QuestRules r;
  try {
    if (j.contains("enabled")) r.enabled = j.at("enabled").get<bool>();
    if (j.contains("check_map")) r.check_map = j.at("check_map").get<bool>();
    if (j.contains("check_level")) r.check_level = j.at("check_level").get<bool>();
    if (j.contains("max_active")) r.max_active = j.at("max_active").get<int>();
    if (j.contains("reward_item_count")) {
      r.item_count_by_category.clear();
      for (const auto& [k, v] : j.at("reward_item_count").items()) {
        if (k == "default") {
          r.item_count = v.get<int>();
        } else if (!k.empty() && k[0] != '_') {
          r.item_count_by_category[std::stoi(k)] = v.get<int>();
        }
      }
    }
    if (j.contains("grade") && !parse_progression_rules(j.at("grade"), r.grade, error)) {
      error = "quests.grade: " + error;
      return false;
    }
  } catch (const std::exception& e) {
    error = std::string("quests: ") + e.what();
    return false;
  }
  if (r.max_active != 1) {
    error = "quests: max_active must be 1 (the client keeps one current quest, FLQuestData +0x2C)";
    return false;
  }
  if (r.item_count < 1 || r.item_count > 255) {
    error = "quests: reward_item_count must be 1..255 (the record count is a byte)";
    return false;
  }
  for (const auto& [c, n] : r.item_count_by_category) {
    if (n < 1 || n > 255) {
      error = "quests: reward_item_count must be 1..255 (the record count is a byte)";
      return false;
    }
  }
  out = r;
  return true;
}

int quest_item_container(int category) {
  if (category > 0 && category < 8) return kBag1;
  if (category > 7 && category < 0xE) return kBag2;
  if (category == 0x11) return kBag4;
  return 0;
}

std::vector<QuestReward> resolve_rewards(const data::GameData& data, const QuestRules& rules, const data::QuestRow& q) {
  std::vector<QuestReward> out;
  for (const std::int32_t n : q.reward) {
    if (n == 0) continue;
    QuestReward r;
    r.number = n;
    const data::RewardRow* row = data.quests.find_reward(n);
    if (row == nullptr) {
      qlogf("quest {}: REWARDATA {} missing, skipped", q.number, n);
      continue;
    }
    r.text = trim(row->text);
    const std::string image = lower(trim(row->image));
    if (image == "quest money.tga") {
      r.kind = QuestReward::Kind::kPing;
      r.amount = leading_number(row->text);
    } else if (image == "gradeexp.tga") {
      r.kind = QuestReward::Kind::kGradeExp;
      r.amount = leading_number(row->text);
    } else {
      // A-L2-01: by name first, then by texture (the reward icon the panel draws).
      const auto& recs = data.items.items.records;
      const data::ItemRecord* hit = nullptr;
      for (const auto& rec : recs) {
        if (trim(rec.name) == r.text) {
          hit = &rec;
          break;
        }
      }
      if (hit == nullptr) {
        for (const auto& rec : recs) {
          if (lower(trim(rec.texture)) == image) {
            hit = &rec;
            break;
          }
        }
      }
      if (hit != nullptr) {
        r.kind = QuestReward::Kind::kItem;
        r.item_key = hit->code;
        const int cat = hit->key[0];
        auto it = rules.item_count_by_category.find(cat);
        r.amount = it != rules.item_count_by_category.end() ? it->second : rules.item_count;
      }
    }
    if (r.kind == QuestReward::Kind::kUnknown || r.amount < 0) {
      qlogf("quest {}: REWARDATA {} ('{}', '{}') gives nothing (A-L2-01)", q.number, n, row->image, r.text);
      r.kind = QuestReward::Kind::kUnknown;
    }
    out.push_back(r);
  }
  return out;
}

QuestProgress quest_progress(const CharacterRecord& c, const data::QuestRow& q, std::uint32_t start,
                             int keep_net_capacity, const WorldRules& rules) {
  QuestProgress p;
  p.need = needs_of(q);
  const auto& net = c.inventory.keep_net();
  for (int slot = 0; slot < keep_net_capacity && slot < static_cast<int>(net.size()); ++slot) {
    const auto& f = net[static_cast<std::size_t>(slot)];
    if (!f) continue;
    if (p.have[0] < p.need[0] && fish_matches(q, 0, *f, start)) {
      ++p.have[0];
    } else if (p.have[1] < p.need[1] && fish_matches(q, 1, *f, start)) {
      ++p.have[1];
    }
  }
  for (int k = 0; k < 2; ++k) {
    const auto& req = k == 0 ? q.request_item1 : q.request_item2;
    if (key_of(req) == 0) continue;
    const int container = quest_item_container(req[0]);
    const int cap = container_capacity(rules, container);
    for (int slot = 0; slot < cap; ++slot) {
      const auto* it = c.inventory.at(container, slot);
      if (it && *it && item_matches(req, (*it)->key)) p.have[static_cast<std::size_t>(2 + k)] += (*it)->count;
    }
  }
  return p;
}

// ---------------------------------------------------------------- service

QuestService::QuestService(const WorldRules& rules, const data::GameData* data, QuestHost host)
    : rules_(rules), data_(data), host_(std::move(host)) {}

void QuestService::send(const net::Message& m) const {
  if (host_.send) host_.send(m);
}

std::uint32_t QuestService::now() const {
  return static_cast<std::uint32_t>(host_.now ? host_.now() : std::time(nullptr));
}

int QuestService::keep_net_capacity() const { return container_capacity(rules_, kKeepNet); }

msg::QuestListNotify QuestService::quest_list(const CharacterRecord& c) const {
  msg::QuestListNotify m;
  if (data_ == nullptr) return m;
  for (const data::QuestRow& q : data_->quests.quests) {
    msg::QuestListNotify::QuestsEntry e;
    e.id = static_cast<std::uint32_t>(q.number);
    const QuestRecord* r = c.quests.find(q.number);
    e.f1 = r ? r->start : 0u;                                                       // -> row
    e.f2 = static_cast<std::uint32_t>(r ? static_cast<int>(r->state) : static_cast<int>(QuestState::kAvailable));
    m.quests.push_back(e);
  }
  return m;
}

void QuestService::on_start(const msg::StartQuestReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  const auto number = static_cast<std::int32_t>(m.quest_id);
  msg::StartQuestReply r;
  r.f0 = kStartFail;
  const data::QuestRow* q = data_ ? data_->quests.find_quest(number) : nullptr;
  std::string why;
  if (c == nullptr || !rules_.quests.enabled) {
    why = "no character / quests disabled";
  } else if (q == nullptr) {
    r.f0 = kStartInvalidQuest;
    why = "not in QUESTDATA";
  } else if (c->quests.active() != 0) {
    r.f0 = kStartInvalidAdd;
    why = std::format("quest {} is already in progress", c->quests.active());
  } else if (c->quests.state_of(number) != QuestState::kAvailable) {
    why = "already done";
  } else if (rules_.quests.check_map && (host_.map_index ? host_.map_index() : -1) != q->map) {
    why = std::format("quest map {} is not this map", q->map);
  } else if (rules_.quests.check_level && (c->level < q->req_level || c->grade < q->req_grade)) {
    why = std::format("level {}/grade {} below {}/{}", c->level, c->grade, q->req_level, q->req_grade);
  } else {
    QuestRecord& rec = c->quests.at(number);
    rec.state = QuestState::kActive;
    rec.start = now();
    r.f0 = kStartOk;
    r.f1 = rec.start;
    if (host_.save) host_.save();
  }
  send(r);
  if (r.f0 == kStartOk) {
    qlogf("quest {} '{}' accepted (start {}, time limit {} s)", number, q->name, r.f1, q->time_limit);
  } else {
    qlogf("StartQuest {} refused: status {} ({})", number, static_cast<int>(r.f0), why);
  }
}

void QuestService::on_fail(const msg::FailQuestReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  const auto number = static_cast<std::int32_t>(m.f0);
  msg::FailQuestReply r;
  r.f0 = kFailFailed;
  const data::QuestRow* q = data_ ? data_->quests.find_quest(number) : nullptr;
  if (c != nullptr && q == nullptr) {
    r.f0 = kFailInvalidQuest;
  } else if (c != nullptr && c->quests.state_of(number) != QuestState::kActive) {
    r.f0 = kFailInvalidDelete;
  } else if (c != nullptr) {
    QuestRecord& rec = c->quests.at(number);
    rec.state = QuestState::kAvailable;
    rec.start = 0;
    ++rec.abandoned;
    r.f0 = kFailOk;
    if (host_.save) host_.save();
  }
  send(r);
  qlogf("FailQuest {}: status {}", number, static_cast<int>(r.f0));
}

void QuestService::on_finish(const msg::FinishQuestReq& m) {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  const auto number = static_cast<std::int32_t>(m.quest_id);
  msg::FinishQuestReply reply;
  auto refuse = [&](int status, const std::string& why) {
    reply.status = static_cast<std::uint8_t>(status);
    reply.entries.clear();
    send(reply);
    qlogf("FinishQuest {} refused: status {} ({})", number, status, why);
  };
  if (c == nullptr || data_ == nullptr) return refuse(kFinishFailed, "no character / no tables");
  const data::QuestRow* q = data_->quests.find_quest(number);
  if (q == nullptr) return refuse(kFinishInvalidQuest, "not in QUESTDATA");
  const QuestRecord* rec = c->quests.find(number);
  if (rec == nullptr || rec->state != QuestState::kActive) return refuse(kFinishInvalidQuest, "not in progress");
  const std::uint32_t t = now();
  if (q->time_limit > 0 && static_cast<std::int64_t>(t) - static_cast<std::int64_t>(rec->start) > q->time_limit)
    return refuse(kFinishTimeOut, std::format("{} s over the limit of {} s", t - rec->start - q->time_limit, q->time_limit));

  // The hand-in list: every (container, slot) once; fish from the keep-net, items
  // from the bag of their category.
  const std::array<int, 4> need = needs_of(*q);
  std::array<int, 4> have{};
  std::set<std::pair<int, int>> seen;
  std::vector<int> fish_slots;
  std::vector<std::pair<int, int>> item_slots;
  for (const auto& e : m.entries) {
    const int container = e.f0, slot = e.f1;
    if (!seen.insert({container, slot}).second)
      return refuse(kFinishInvalidInvenSlot, std::format("slot {}/{} twice", container, slot));
    if (container == kKeepNet) {
      const auto& net = c->inventory.keep_net();
      if (slot >= static_cast<int>(net.size()) || !net[static_cast<std::size_t>(slot)])
        return refuse(kFinishInvalidInvenSlot, std::format("keep-net slot {} is empty", slot));
      const FishInstance& f = *net[static_cast<std::size_t>(slot)];
      if (have[0] < need[0] && fish_matches(*q, 0, f, rec->start)) {
        ++have[0];
      } else if (have[1] < need[1] && fish_matches(*q, 1, f, rec->start)) {
        ++have[1];
      } else {
        return refuse(kFinishInvalidFishId, std::format("keep-net slot {} (fish {}, {:.2f} cm) is not asked for", slot,
                                                        f.fish_id, f.length_cm));
      }
      fish_slots.push_back(slot);
    } else if (container == kBag1 || container == kBag2 || container == kBag4) {
      const auto* it = c->inventory.at(container, slot);
      if (it == nullptr || !*it) return refuse(kFinishInvalidInvenSlot, std::format("bag slot {}/{} is empty", container, slot));
      const std::uint32_t key = (*it)->key;
      if (item_matches(q->request_item1, key) && container == quest_item_container(q->request_item1[0])) {
        have[2] += (*it)->count;
      } else if (item_matches(q->request_item2, key) && container == quest_item_container(q->request_item2[0])) {
        have[3] += (*it)->count;
      } else {
        return refuse(kFinishInvalidItemId, std::format("item {:06x} is not asked for", key));
      }
      item_slots.push_back({container, slot});
    } else {
      return refuse(kFinishInvalidInven, std::format("container {}", container));
    }
  }
  if (have[0] < need[0] || have[1] < need[1])
    return refuse(kFinishInvalidFishCount, std::format("fish {}/{} + {}/{}", have[0], need[0], have[1], need[1]));
  if (have[2] < need[2] || have[3] < need[3])
    return refuse(kFinishInvalidItemCount, std::format("items {}/{} + {}/{}", have[2], need[2], have[3], need[3]));

  // Rewards. Items first on a copy of the bags, so a full bag refuses before anything changes.
  const std::vector<QuestReward> rewards = resolve_rewards(*data_, rules_.quests, *q);
  Inventory after = c->inventory;
  for (const int slot : fish_slots) after.keep_net()[static_cast<std::size_t>(slot)].reset();
  for (const auto& [cont, slot] : item_slots) after.at(cont, slot)->reset();
  std::vector<std::pair<ItemLocation, ItemInstance>> placed;
  std::int64_t ping = 0, grade_exp = 0;
  for (const QuestReward& rw : rewards) {
    if (rw.kind == QuestReward::Kind::kPing) ping += rw.amount;
    if (rw.kind == QuestReward::Kind::kGradeExp) grade_exp += rw.amount;
    if (rw.kind != QuestReward::Kind::kItem) continue;
    const auto info = item_info(data_->items.items, rw.item_key);
    if (!info) return refuse(kFinishInvalidUpdate, std::format("reward item {:06x} not in ITEM.FOB", rw.item_key));
    int container = quest_item_container(info->category);  // the bag the reward handler accepts
    if (container == 0) {
      const int home = home_container(info->category);
      container = (home == kBag1 || home == kBag2 || home == kBag4) ? home : kBag4;
    }
    const int cap = container_capacity(rules_, container);
    const int units = static_cast<int>(std::clamp<std::int64_t>(rw.amount, 1, 255));
    const int max_stack = std::min(info->stack > 1 ? rules_.stack_max : 1, 255);  // as W3's buy_item
    int slot = info->stack > 1 ? after.stack_slot(container, cap, info->key, units, max_stack) : -1;
    if (slot < 0) slot = after.free_slot(container, cap);
    if (slot < 0) return refuse(kFinishInvalidUpdate, std::format("no room for reward {} in bag {}", rw.text, container));
    auto& dst = *after.at(container, slot);
    if (dst) {
      dst->count = static_cast<std::uint8_t>(dst->count + units);
    } else {
      dst = make_item(*info, host_.next_uid ? host_.next_uid() : 0u, units);
    }
    placed.push_back({ItemLocation{container, slot}, *dst});
  }

  // Apply.
  c->inventory = std::move(after);
  QuestRecord& done = c->quests.at(number);
  done.state = QuestState::kDone;
  done.start = 0;
  done.finished = t;
  ++done.completions;
  const std::int64_t gold = std::clamp<std::int64_t>(static_cast<std::int64_t>(c->gold) + ping, 0,
                                                     std::numeric_limits<std::int32_t>::max());
  c->gold = static_cast<std::int32_t>(gold);
  ExpGain g;
  if (grade_exp > 0) {
    g = add_exp(rules_.quests.grade, c->grade_exp, c->grade,
                static_cast<std::uint32_t>(std::min<std::int64_t>(grade_exp, std::numeric_limits<std::uint32_t>::max())));
    c->grade_exp = g.new_exp;
    c->grade = g.new_level;
  }
  if (host_.save) host_.save();

  reply.status = kFinishOk;
  for (const auto& [loc, it] : placed) {
    msg::FinishQuestReply::EntriesEntry e;  // deserializer / handler layout
    e.f0 = static_cast<std::int32_t>(it.uid);
    e.f1 = static_cast<std::int32_t>(it.key);  // item key
    e.f2 = it.count;                           // count (the whole stack)
    e.f3 = it.param_c;
    e.f4 = it.stats[0];                        // the four u16 (A-W3-09 order)
    e.f5 = it.stats[1];
    e.f6 = it.stats[2];
    e.f7 = it.stats[3];
    e.f8 = static_cast<std::uint8_t>(loc.container);  // (1, 2 or 4)
    e.f9 = static_cast<std::uint8_t>(loc.slot);
    reply.entries.push_back(e);
  }
  send(reply);
  if (ping != 0) {
    msg::UpdateGoldNotify gn;
    gn.gold = c->gold;
    gn.second_currency = c->second_currency;
    send(gn);
  }
  if (grade_exp > 0) {
    msg::UpdateExpNotify e;  // kind 1: grade exp, chat "%s %s %d"
    e.kind_0_exp_1_grade_exp = 1;
    e.value = c->grade_exp;
    e.progress_f32 = level_progress(rules_.quests.grade, c->grade_exp);
    send(e);
    for (const int lv : g.levels_reached) {  // kind 1: sound 0xB, grade
      msg::LevelUpNotify l;
      l.kind_0_level_1_grade = 1;
      l.object_id = host_.object_id ? host_.object_id() : 0;
      l.new_level = static_cast<std::int16_t>(lv);
      send(l);
    }
  }
  std::string what;
  for (const QuestReward& rw : rewards) {
    if (!what.empty()) what += ", ";
    what += std::format("{} {}", kind_name(rw.kind), rw.kind == QuestReward::Kind::kItem
                                                        ? std::format("{:06x} x{}", rw.item_key, rw.amount)
                                                        : std::to_string(rw.amount));
  }
  qlogf("quest {} '{}' completed: {} fish, {} item slot(s) handed in; rewards: {}; gold {}, grade {} ({} grade exp)",
        number, q->name, fish_slots.size(), item_slots.size(), what.empty() ? "none" : what, c->gold, c->grade,
        c->grade_exp);
}

void QuestService::on_keep_net_changed() {
  const CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (c == nullptr || data_ == nullptr) return;
  const std::int32_t n = c->quests.active();
  const data::QuestRow* q = n ? data_->quests.find_quest(n) : nullptr;
  if (q == nullptr) return;
  const QuestProgress p = quest_progress(*c, *q, c->quests.find(n)->start, keep_net_capacity(), rules_);
  qlogf("quest {} progress: fish {}/{} + {}/{}, items {}/{} + {}/{}{}", n, p.have[0], p.need[0], p.have[1], p.need[1],
        p.have[2], p.need[2], p.have[3], p.need[3], p.complete() ? " - ready to hand in" : "");
}

json QuestService::state_json() const {
  json j;
  const CharacterRecord* c = host_.character ? host_.character() : nullptr;
  j["available"] = data_ != nullptr;
  j["active"] = c ? c->quests.active() : 0;
  json list = json::array();
  if (c != nullptr && data_ != nullptr) {
    for (const data::QuestRow& q : data_->quests.quests) {
      const QuestRecord* r = c->quests.find(q.number);
      const QuestState s = r ? r->state : QuestState::kAvailable;
      json e{{"quest", q.number},
             {"name", text::cp949_to_utf8(q.name)},
             {"state", quest_state_name(s)},
             {"start", r ? r->start : 0u},
             {"completions", r ? r->completions : 0u}};
      if (s == QuestState::kActive) {
        const QuestProgress p = quest_progress(*c, q, r->start, keep_net_capacity(), rules_);
        e["have"] = p.have;
        e["need"] = p.need;
        e["complete"] = p.complete();
      }
      list.push_back(e);
    }
  }
  j["list"] = list;
  return j;
}

}  // namespace fc::world
