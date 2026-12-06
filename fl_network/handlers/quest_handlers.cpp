#include "fl_network/handlers/quest_handlers.h"
#include "fl_network/handlers/catch_list.h"

#include <cstdio>
#include <format>
#include <memory>

#include "engine/core/log.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/player_items.h"

namespace fc::net {
namespace {

constexpr const char* kHandlersCpp = "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_NETWORK\\TCPacketHandlers.cpp";

// UI class tags / messages (FL2DUI::Broadcast, sub-UI show/hide; 1 hide, 2 show).
constexpr std::uint32_t kUiQuestPanel = 0x2083501;  // FLQuestPannel (Quest.mpd)
constexpr std::uint32_t kUiQuestList = 0x2083500;   // the list of offered quests
constexpr std::uint32_t kUiPelikan = 0x2013503;     // FLCPelikan (the NPC portrait)
constexpr std::uint32_t kUiQuestTime = 0x2082152;   // FLCQuestTime (time-limit window)

// GAMEINMESSAGE ids (pointer table).
constexpr int kTextNoQuestHere = 0xDA;   // "There are no possible quests"
constexpr int kTextNoCurrent = 0xDB;     // "There are no current quests."
constexpr int kTextTimeUp = 0xDC;        // "Time's up!"
constexpr int kTextAcquired = 0x1A;      // " has been acquired." ("%s%s")
// STRINGDATA ids.
constexpr int kStrAnyFish = 0x54;        // RequestFishID 999
constexpr int kStrAnyItem = 0x31;        // RequestItem with number 0
constexpr int kStrTimeUp = 0x55;         // the panel text of mode 4

void log_error(int line, std::string_view message) {
  fc::log::linef("{}({}): ERROR: {}", kHandlersCpp, line, message);
}

void say(ClientApp& app, const std::string& text) {
  fc::log::line("[chat] " + text);
  app.chat_line(text);
}

void say_gamein(ClientApp& app, int id) {
  const std::string t = app.gamein_text(id);
  say(app, t.empty() ? std::format("GAMEIN 0x{:X}", id) : t);
}

std::string fish_name(ClientApp& app, std::int32_t id) {
  const auto f = app.fish_info(static_cast<std::uint32_t>(id));
  return f ? f->name : std::format("fish {}", id);
}

// common tail: panel texts cleared, quest box
// time window hidden, panel/list/portrait hidden
void close_panel_after_reply(QuestClient& q, ClientApp& app) {
  q.progress_text.clear();
  q.panel_mode = 0;
  q.panel_quest = 0;
  q.speech_quest = 0;
  q.panel_index = -1;
  q.timer_running = false;
  app.ui_broadcast(kUiQuestTime, 1, 0, 0);
  app.sub_ui_broadcast(kUiQuestPanel, 1, 0, 0);
  app.sub_ui_broadcast(kUiQuestList, 1, 0, 0);
  app.sub_ui_broadcast(kUiPelikan, 1, 0, 0);
  q.panel_open = false;
  q.ui_busy = 0;
}

class QuestHandlers {
 public:
  QuestHandlers(NetClient& net, GameGlobals& g, ClientApp& app) : net_(net), g_(g), app_(app) {}

  static void register_all(const std::shared_ptr<QuestHandlers>& h) {
    PacketManager& p = h->net_.packets();
    p.replace_handler<msg::QuestListNotify>([h](Connection&, msg::QuestListNotify& m) { h->quest_list(m); });
    p.replace_handler<msg::StartQuestReply>([h](Connection&, msg::StartQuestReply& m) { h->start_reply(m); });
    p.replace_handler<msg::FinishQuestReply>([h](Connection&, msg::FinishQuestReply& m) { h->finish_reply(m); });
    p.replace_handler<msg::FailQuestReply>([h](Connection&, msg::FailQuestReply& m) { h->fail_reply(m); });
  }

 private:
  // QuestListNotify: every record {id, start, state} -> (id, state,
  // start) (pushes [+4], [+8], [+0]: wire field 2 is the start, field 3 the state),
  // then; with a current timed quest the time window's is cleared.
  void quest_list(const msg::QuestListNotify& m) {
    QuestClient& q = g_.quest;
    for (const auto& r : m.quests) {
      quest_set_state(g_, app_, static_cast<std::int32_t>(r.id), static_cast<std::int32_t>(r.f2), r.f1);
      ++q.quest_list_records;
    }
    quest_build_available(g_);
    if (q.current_quest != 0 && q.time_limit != 0) q.timer_flag_dc = 0;
  }

  // StartQuestReply {status, start}.
  void start_reply(const msg::StartQuestReply& m) {
    net_.limiter().reset(4);
    QuestClient& q = g_.quest;
    ++q.start_replies;
    q.last_start_status = m.f0;
    switch (m.f0) {
      case 0: fc::log::line("QUEST_START_REPLY - Fail"); return;
      case 1:
        // only with the panel up.
        if (!q.panel_open) {
          fc::log::line("[net] StartQuestReply 1 without the quest panel: ignored (as the original)");
          return;
        }
        {
          const QuestDef* row = q.row(q.panel_index);
          quest_reset(q);
          if (row) quest_set_state(g_, app_, row->number, kQuestActive, m.f1);
          app_.sub_ui_broadcast(kUiQuestPanel, 1, 0, 0);
          app_.sub_ui_broadcast(kUiQuestList, 1, 0, 0);
          app_.sub_ui_broadcast(kUiPelikan, 1, 0, 0);
          q.panel_open = false;
        }
        return;
      case 2: fc::log::line("QUEST_START_REPLY - INVALID_QUEST"); return;
      case 3: fc::log::line("QUEST_START_REPLY - INVALID_ADD"); return;
      default: return;
    }
  }

  // FinishQuestReply {status, reward item records}.
  void finish_reply(const msg::FinishQuestReply& m) {
    net_.limiter().reset(5);
    QuestClient& q = g_.quest;
    ++q.finish_replies;
    q.last_finish_status = m.status;
    static constexpr const char* kTexts[] = {"FinishQuestReply::FAILED",
                                             nullptr,
                                             "FinishQuestReply::QUEST_TIME_OUT",
                                             "FinishQuestReply::INVALID_QUEST",
                                             "FinishQuestReply::INVALID_QUEST_ITEM",
                                             "FinishQuestReply::INVALID_UPDATE",
                                             "FinishQuestReply::INVALID_INVEN",
                                             "FinishQuestReply::INVALID_INVEN_SLOT",
                                             "FinishQuestReply::INVALID_QUEST_ITEM_DELETE",
                                             "FinishQuestReply::INVALID_FISHID",
                                             "FinishQuestReply::INVALID_ITEMID",
                                             "FinishQuestReply::INVALID_FISH_COUNT",
                                             "FinishQuestReply::INVALID_ITEM_COUNT"};
    if (m.status != 1) {
      if (m.status < std::size(kTexts)) fc::log::line(kTexts[m.status]);
      return;
    }
    // The hand-in: keep-net slots of both fish selections
    // the bag slots of both item selections (with an empty record).
    for (int i = 0; i < kQuestSelSlots; ++i) {
      const auto k = static_cast<std::size_t>(i);
      if (q.fish_sel1[k] != -1) {
        set_fish(g_.player.keep_net, q.fish_sel1[k], "", 0, 0.0f, -1, 0);
        catch_list_remove_slot(g_, q.fish_sel1[k]);  // (FIX3 catch list)
      }
      if (q.fish_sel2[k] != -1) {
        set_fish(g_.player.keep_net, q.fish_sel2[k] & 0xFF, "", 0, 0.0f, -1, 0);
        catch_list_remove_slot(g_, q.fish_sel2[k]);  // the full dword, unmasked
      }
      if (q.item_sel1[k] != -1) set_bag_item(g_, app_, q.item_container1, q.item_sel1[k] & 0xFF, ItemData{});
      if (q.item_sel2[k] != -1) set_bag_item(g_, app_, q.item_container2, q.item_sel2[k], ItemData{});
    }
    if (q.panel_open) {
      quest_mark_done(g_, q.panel_quest);
      close_panel_after_reply(q, app_);
    } else {
      fc::log::line("[net] FinishQuestReply 1 without the quest panel: quest state unchanged (as the original)");
    }
    // Reward records: categories 1, 2, 4 go into the bag and "<name> has been
    // acquired." is said (name).
    for (const auto& r : m.entries) {
      const std::uint8_t container = r.f8;
      if (container == 0 || !(container < 3 || container == 4)) continue;
      // (durability) is not on the wire: the record comes from operator new (A-L2-07).
      const ItemData d = item_from_wire(r.f0, r.f1, r.f2, r.f3, r.f4, r.f5, r.f6, r.f7, 0);
      set_bag_item(g_, app_, container, r.f9, d);
      ++q.rewards_received;
      const auto name = app_.item_name(r.f1);
      if (!name) {
        log_error(0xCAA, "QUEST_FINISH_REPLY ItemID No Search");
        continue;
      }
      say(app_, *name + app_.gamein_text(kTextAcquired));
    }
  }

  // FailQuestReply {status}.
  void fail_reply(const msg::FailQuestReply& m) {
    net_.limiter().reset(6);
    QuestClient& q = g_.quest;
    ++q.fail_replies;
    q.last_fail_status = m.f0;
    switch (m.f0) {
      case 0: fc::log::line("QUEST_FAIL_REPLY - FAILED"); return;
      case 1:
        if (!q.panel_open) {
          fc::log::line("[net] FailQuestReply 1 without the quest panel: ignored (as the original)");
          return;
        }
        // reward images released, panel closed.
        quest_mark_available(g_, q.panel_quest);
        close_panel_after_reply(q, app_);
        return;
      case 2: fc::log::line("QUEST_FAIL_REPLY - INVALID_QUEST"); return;
      case 3: fc::log::line("QUEST_FAIL_REPLY - INVALID_DELETE"); return;
      default: return;
    }
  }

  NetClient& net_;
  GameGlobals& g_;
  ClientApp& app_;
};

int keep_net_capacity(const GameGlobals& g) { return g.player.keep_net_capacity; }

}  // namespace

void register_quest_handlers(NetClient& net, GameGlobals& g, ClientApp& app) {
  QuestHandlers::register_all(std::make_shared<QuestHandlers>(net, g, app));
}

// ---------------------------------------------------------------- FLQuestData

void quest_reset(QuestClient& q) {
  q.f24 = 0;
  q.available_count = 0;
  q.needs_fish = 0;
  q.needs_items = 0;
  q.selected_quest = 0;
  q.current_quest = 0;
  q.time_limit = 0;
  q.fish_sel1.fill(-1);
  q.item_sel1.fill(-1);
  q.fish_sel2.fill(-1);
  q.item_sel2.fill(-1);
  q.item_container1 = 0;
  q.item_container2 = 0;
}

int quest_build_available(GameGlobals& g) {
  QuestClient& q = g.quest;
  q.available.assign(q.quests.size(), -1);
  const int map = g.channels[static_cast<std::size_t>(g.channel_row)].map_index;
  const int level = g.player.info.level;  // (& 0xFF)
  const int grade = g.player.info.grade;  // (& 0xFF)
  int n = 0;
  for (std::size_t i = 0; i < q.quests.size(); ++i) {
    const QuestDef& r = q.quests[i];
    if (r.map != map || r.state != kQuestAvailable) continue;
    if (r.req_level <= level && r.req_grade <= grade) q.available[static_cast<std::size_t>(n++)] = static_cast<int>(i);
  }
  q.available_count = n;
  return n;
}

void quest_set_state(GameGlobals& g, ClientApp& app, std::int32_t number, std::int32_t state, std::uint32_t start) {
  QuestClient& q = g.quest;
  for (QuestDef& r : q.quests) {
    if (r.number != number) continue;
    r.start = start;
    r.state = state;
    if (state != kQuestActive) continue;
    q.current_quest = number;
    q.selected_quest = number;
    if (r.time_limit != 0) {
      q.time_limit = r.time_limit;
      q.timer_left = static_cast<float>(q.time_limit);  // window = (float)
      q.timer_running = true;
      app.ui_broadcast(kUiQuestTime, 2, 0, 0);  // at (0x32B, 0x29) /A4
    }
  }
}

void quest_mark_available(GameGlobals& g, std::int32_t number) {
  QuestClient& q = g.quest;
  const int i = q.index_of(number);
  if (QuestDef* r = q.row(i)) {
    r->state = kQuestAvailable;
    r->start = 0;
  }
  quest_reset(q);
  quest_build_available(g);
}

void quest_mark_done(GameGlobals& g, std::int32_t number) {
  QuestClient& q = g.quest;
  const int i = q.index_of(number);
  if (QuestDef* r = q.row(i)) {
    r->state = kQuestDone;
    r->start = 0;
  }
  quest_reset(q);
  quest_build_available(g);
}

void quest_request_flags(QuestClient& q) {
  const QuestDef* r = q.row(q.index_of(q.current_quest));
  if (r == nullptr) return;  // the original indexes out of range (vector check)
  q.needs_fish = (r->quantity[0] != 0 || r->quantity[1] != 0) ? 1 : 0;
  q.needs_items = (r->quantity[2] != 0 || r->quantity[3] != 0) ? 1 : 0;
}

int quest_talk(GameGlobals& g, ClientApp& app) {
  QuestClient& q = g.quest;
  if (q.f24 != 0) return 0;
  if (q.current_quest != 0) {
    q.npc_talk = 1;
    q.ui_busy = 1;
    q.panel_open = true;
    q.hud_view = false;
    app.sub_ui_broadcast(kUiQuestPanel, 2, 0, 0);
    // The panel's OnShow runs on its show, before the portrait's: its speech tail
    // (types 3 / 4) only applies while is still set from an earlier portrait.
    quest_refresh_progress(g, app);
    app.sub_ui_broadcast(kUiPelikan, 2, 0, 0);
    return 2;
  }
  if (q.available_count != 0) {
    q.ui_busy = 1;
    q.npc_talk = 1;
    app.sub_ui_broadcast(kUiQuestList, 2, 0, 0);
    app.sub_ui_broadcast(kUiPelikan, 2, 0, 0);
    q.list_shown = 1;
    return 1;
  }
  say_gamein(app, kTextNoQuestHere);
  return 4;
}

bool quest_time_left(const QuestClient& q) {
  if (q.time_limit == 0) return true;
  return q.timer_running && q.timer_left > 0.0f;  // 0.0 < window
}

void quest_timer_tick(QuestClient& q, float dt) {
  if (!q.timer_running || q.time_limit == 0) return;
  q.timer_left -= dt;
  if (q.timer_left < 0.0f) q.timer_left = 0.0f;
}

// ---------------------------------------------------------------- FLQuestPannel

int quest_item_container(int category) {
  if (category > 0 && category < 8) return 1;
  if (category > 7 && category < 0xE) return 2;
  if (category == 0x11) return 4;
  // PrintErrTag(FLQuestPannel.cpp, 0x43E) + "Quest CheckItem No Where - %d".
  fc::log::linef(
      "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_2DUI\\GameInControl\\FLQuestPannel.cpp(1086): ERROR: "
      "Quest CheckItem No Where - {}",
      category);
  return 0;
}

bool quest_pick(GameGlobals& g, ClientApp& app, int list_row) {
  QuestClient& q = g.quest;
  if (list_row < 0 || list_row >= static_cast<int>(q.available.size())) return false;
  const int index = q.available[static_cast<std::size_t>(list_row)];
  const QuestDef* r = q.row(index);
  if (index == -1 || r == nullptr) return false;
  q.selected_quest = r->number;
  q.panel_index = index;
  // quest box (offer speech).
  q.panel_quest = q.selected_quest;
  q.speech_quest = q.selected_quest;
  q.speech_type = 1;
  q.panel_mode = 1;
  q.panel_open = true;
  q.hud_view = false;
  app.sub_ui_broadcast(kUiQuestPanel, 2, 0, 0);
  return true;
}

bool quest_open_current(GameGlobals& g, ClientApp& app) {
  QuestClient& q = g.quest;
  if (q.current_quest == 0) {
    say_gamein(app, kTextNoCurrent);
    return false;
  }
  q.panel_open = true;
  app.sub_ui_broadcast(kUiQuestPanel, 2, 0, 0);
  quest_refresh_progress(g, app);
  return true;
}

void quest_refresh_progress(GameGlobals& g, ClientApp& app) {
  QuestClient& q = g.quest;
  if (q.current_quest == 0) return;
  q.panel_quest = q.selected_quest;
  q.panel_index = q.index_of(q.panel_quest);
  q.speech_quest = q.panel_quest;
  q.speech_type = 1;
  q.panel_mode = 2;
  quest_request_flags(q);
  std::array<int, 4> pending{1, 1, 1, 1};
  std::string fish_text, item_text;
  if (q.needs_fish == 0) {
    pending[0] = pending[1] = 0;
  } else {
    fish_text = quest_select_fish(g, app, pending);
  }
  if (q.needs_items == 0) {
    pending[2] = pending[3] = 0;
  } else {
    item_text = quest_select_items(g, app, pending);
  }
  q.pending = pending;
  q.progress_text = fish_text + "\r\n" + item_text;  // "%s\r\n%s"
  if (pending[0] + pending[1] + pending[2] + pending[3] == 0) q.panel_mode = 3;  // complete button on
  // tail: while the portrait is up the quest box shows "done" (4) or "not
  // done" (3) lines (else it keeps type 1); no time left.
  if (q.pelikan_shown != 0) q.speech_type = q.panel_mode == 3 ? 4 : 3;
  if (!quest_time_left(q)) {
    q.panel_mode = 4;
    q.progress_text = app.string_data(kStrTimeUp);
  }
}

std::string quest_select_fish(GameGlobals& g, ClientApp& app, std::array<int, 4>& pending) {
  QuestClient& q = g.quest;
  const int index = q.index_of(q.panel_quest);
  const QuestDef* r = q.row(index);
  if (r == nullptr) return {};
  const std::int32_t fish1 = r->request_fish[0], fish2 = r->request_fish[1];
  const std::uint32_t start = r->start;
  int n1 = 0, n2 = 0;
  const int cap = keep_net_capacity(g);
  for (int slot = 0; slot < cap && slot < PlayerInfo::kBagItems; ++slot) {
    const FishEntry& e = g.player.keep_net[static_cast<std::size_t>(slot)];
    // caught at or after the quest started (signed difference, time_t seconds).
    const bool fresh = static_cast<std::int32_t>(e.caught_time - start) > -1;
    if (fish1 == kQuestAnyFish) {
      if (e.fish_id != -1 && fresh && n1 < r->quantity[0] && static_cast<float>(r->request_size[0]) <= e.length_cm)
        q.fish_sel1[static_cast<std::size_t>(n1++)] = slot;
      continue;
    }
    if (fish1 != -1 && e.fish_id == fish1 && fresh && n1 < r->quantity[0] &&
        static_cast<float>(r->request_size[0]) <= e.length_cm) {
      q.fish_sel1[static_cast<std::size_t>(n1++)] = slot;
    }
    if (fish2 != -1 && e.fish_id == fish2 && fresh && n2 < r->quantity[1] &&
        static_cast<float>(r->request_size[1]) <= e.length_cm) {
      q.fish_sel2[static_cast<std::size_t>(n2++)] = slot;
    }
  }
  if (r->quantity[0] <= n1) pending[0] = 0;
  if (r->quantity[1] <= n2) pending[1] = 0;
  char a[128] = {}, b[128] = {};
  if (fish1 == kQuestAnyFish) {
    std::snprintf(a, sizeof a, "%s %d/%d", app.string_data(kStrAnyFish).c_str(), n1, r->quantity[0]);
    return a;
  }
  if (fish1 != -1) std::snprintf(a, sizeof a, "%s %d/%d", fish_name(app, fish1).c_str(), n1, r->quantity[0]);
  if (fish2 != -1) {
    std::snprintf(b, sizeof b, "%s %d/%d", fish_name(app, fish2).c_str(), n2, r->quantity[1]);
    std::string both = std::string(a) + ", " + b;  // "%s, %s"
    return both;
  }
  return a;
}

std::string quest_select_items(GameGlobals& g, ClientApp& app, std::array<int, 4>& pending) {
  QuestClient& q = g.quest;
  const QuestDef* r = q.row(q.index_of(q.panel_quest));
  if (r == nullptr) return {};
  const auto& i1 = r->request_item1;
  const auto& i2 = r->request_item2;
  const auto key_of = [](const std::array<std::int32_t, 3>& k) {
    return ((static_cast<std::uint32_t>(k[0]) & 0xFF) << 16) | ((static_cast<std::uint32_t>(k[1]) & 0xFF) << 8) |
           (static_cast<std::uint32_t>(k[2]) & 0xFF);
  };
  const std::uint32_t key1 = key_of(i1), key2 = key_of(i2);
  int sum1 = 0, sum2 = 0, sel1 = 0, sel2 = 0;
  std::string text1, text2;
  char buf[128];
  if (key1 != 0) {
    const int c = quest_item_container(i1[0]);
    q.item_container1 = c;
    const int cap = c >= 0 && c < 5 ? g.player.bag_capacity[static_cast<std::size_t>(c)] : 0;
    for (int slot = 0; slot < cap; ++slot) {
      const ItemData& it = g.player.bags[static_cast<std::size_t>(c)][static_cast<std::size_t>(slot)];
      const auto k = static_cast<std::uint32_t>(it.item_key);
      const bool match = i1[2] == 0 ? (static_cast<int>((k >> 16) & 0xFF) == i1[0] && static_cast<int>((k >> 8) & 0xFF) == i1[1])
                                    : k == key1;
      if (it.item_key != 0 && match && sel1 < r->quantity[2]) {
        q.item_sel1[static_cast<std::size_t>(sel1++)] = slot;
        sum1 += it.count;
      }
    }
    const auto name = i1[2] == 0 ? app.string_data(kStrAnyItem) : app.item_name(static_cast<std::int32_t>(key1)).value_or("");
    std::snprintf(buf, sizeof buf, "%s %d/%d", name.c_str(), sum1, r->quantity[2]);
    text1 = buf;
  }
  if (key2 != 0) {
    const int c = quest_item_container(i2[0]);
    q.item_container2 = c;
    const int cap = c >= 0 && c < 5 ? g.player.bag_capacity[static_cast<std::size_t>(c)] : 0;
    for (int slot = 0; slot < cap; ++slot) {
      const ItemData& it = g.player.bags[static_cast<std::size_t>(c)][static_cast<std::size_t>(slot)];
      const auto k = static_cast<std::uint32_t>(it.item_key);
      if (it.item_key == 0) continue;
      if (i2[2] == 0) {
        if (static_cast<int>((k >> 16) & 0xFF) == i2[0] && static_cast<int>((k >> 8) & 0xFF) == i2[1] &&
            sel2 < r->quantity[3]) {
          // The original writes this match into the FIRST item selection
          // kept as found (A-L2-08). Shipped QUESTDATA has no item requests.
          q.item_sel1[static_cast<std::size_t>(sel2)] = slot;
          ++sel2;
          sum2 += it.count;
        }
      } else if (k == key2 && sel2 < r->quantity[3]) {
        q.item_sel2[static_cast<std::size_t>(sel2++)] = slot;
        sum2 += it.count;
      }
    }
    // The text uses RequestItem1's number to choose the label (reads).
    const auto name = i1[2] == 0 ? app.string_data(kStrAnyItem) : app.item_name(static_cast<std::int32_t>(key2)).value_or("");
    std::snprintf(buf, sizeof buf, "%s %d/%d", name.c_str(), sum2, r->quantity[3]);
    text2 = buf;
    text1 = text1 + ", " + text2;
  }
  if (r->quantity[2] <= sum1) pending[2] = 0;
  if (r->quantity[3] <= sum2) pending[3] = 0;
  return text1;
}

SendResult quest_panel_button(NetClient& net, GameGlobals& g, ClientApp& app, int control_id) {
  QuestClient& q = g.quest;
  const QuestDef* r = q.row(q.panel_index);
  switch (control_id) {
    case 0x10:
    case 0x12:
      app.ui_broadcast(0x2082136, 1, 0, 0);  // tooltip off
      app.sub_ui_broadcast(kUiQuestPanel, 1, 0, 0);
      app.sub_ui_broadcast(kUiQuestList, 1, 0, 0);
      app.sub_ui_broadcast(kUiPelikan, 1, 0, 0);
      q.panel_open = false;
      return SendResult::kSent;
    case 0x11:
      return r ? send_start_quest(net, r->number) : SendResult::kNotConnected;
    case 0x13:
      return r ? send_fail_quest(net, r->number) : SendResult::kNotConnected;
    case 0x14:
      if (!quest_time_left(q)) {
        say_gamein(app, kTextTimeUp);
        return SendResult::kSent;
      }
      return r ? send_finish_quest(net, g, r->number) : SendResult::kNotConnected;
    default:
      return SendResult::kSent;
  }
}

// ---------------------------------------------------------------- senders

SendResult send_start_quest(NetClient& net, std::int32_t number) {
  msg::StartQuestReq m;
  m.quest_id = static_cast<std::uint32_t>(number);
  return send_start_quest_req(net, m);  // limiter slot 4
}

SendResult send_finish_quest(NetClient& net, const GameGlobals& g, std::int32_t number) {
  // for i in 0..19: {3, fish_sel1[i]}, {3, fish_sel2[i]}, {, item_sel1[i]},
  // {, item_sel2[i]} for every entry != -1, in that interleaved order.
  const QuestClient& q = g.quest;
  msg::FinishQuestReq m;
  m.quest_id = static_cast<std::uint32_t>(number);
  auto add = [&m](int container, int slot) {
    msg::FinishQuestReq::EntriesEntry e;
    e.f0 = static_cast<std::uint8_t>(container);
    e.f1 = static_cast<std::uint8_t>(slot);
    m.entries.push_back(e);
  };
  for (std::size_t i = 0; i < static_cast<std::size_t>(kQuestSelSlots); ++i) {
    if (q.fish_sel1[i] != -1) add(3, q.fish_sel1[i]);
    if (q.fish_sel2[i] != -1) add(3, q.fish_sel2[i]);
    if (q.item_sel1[i] != -1) add(q.item_container1, q.item_sel1[i]);
    if (q.item_sel2[i] != -1) add(q.item_container2, q.item_sel2[i]);
  }
  return send_finish_quest_req(net, m);  // limiter slot 5
}

SendResult send_fail_quest(NetClient& net, std::int32_t number) {
  msg::FailQuestReq m;
  m.f0 = static_cast<std::uint32_t>(number);
  return send_fail_quest_req(net, m);  // limiter slot 6
}

}  // namespace fc::net
