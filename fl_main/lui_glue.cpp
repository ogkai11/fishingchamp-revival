#include "fl_main/lui_glue.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <sstream>
#include <vector>

#include "engine/core/log.h"
#include "engine/core/text.h"
#include "fl_2dui/managers/game_in_control.h"
#include "fl_2dui/ui_root.h"
#include "fl_main/client_session.h"
#include "fl_main/hud_context.h"
#include "fl_main/procs/main_game_proc.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/cash_handlers.h"
#include "fl_network/handlers/fishing_handlers.h"
#include "fl_network/handlers/quest_handlers.h"

namespace fc {

namespace lui = fc::ui::lui;

namespace {
constexpr std::uint32_t kUiCookFrame = 0x2082143;   // FLCCookingFrame
constexpr std::uint32_t kUiInfoBox = 0x2089000;
constexpr std::uint32_t kUiTempInven = 0x2082104;
constexpr std::uint32_t kUiStartCookingBox = 0x2089100;
constexpr int kTextAcquired = 0x1A;  // GAMEIN "%s has been acquired."
constexpr int kTextPending = 0x1C;   // GAMEIN "Item has not been processed."
constexpr int kUseRenamer = 8, kUseLuckyPing = 0x11, kUseLuckyCash = 0x12;

lui::QuestRowView row_view(const net::QuestClient& q, int index) {
  lui::QuestRowView v;
  const net::QuestDef* r = q.row(index);
  if (!r) return v;
  v.index = index;
  v.number = r->number;
  v.name_cp949 = r->name;
  v.req_level = r->req_level;
  v.req_grade = r->req_grade;
  v.reward = r->reward;
  return v;
}

bool num(const std::string& s, int& v, int base = 10) {
  const auto r = std::from_chars(s.data(), s.data() + s.size(), v, base);
  return r.ec == std::errc() && r.ptr == s.data() + s.size();
}
}  // namespace

LuiGlue::LuiGlue(ClientSession& session, std::uint32_t seed) : session_(session), rng_(seed) {
  lui::set_bridge(this);
  ui::fishview::FishViewerHost::set(this);  // FIX3
  session_.on_sub_ui = [this](std::uint32_t msg, int a, int b, int c) {
    if (ui_ && ui_->sub_ui()) ui_->sub_ui()->message(msg, a, b, c);
  };
  session_.on_system_line = [this](const std::string& t) { system_line(t); };
  session_.on_cook_event = [this](net::CookEvent ev, std::int32_t obj, std::int32_t value) {
    if (ev == net::CookEvent::kCookFrame && obj == session_.globals().my_object_id) {
      cook_frame_start(value);
      return true;
    }
    MainGameProc* p = proc_ ? proc_() : nullptr;
    return p && p->cook_event(ev, obj, value);
  };
}

LuiGlue::~LuiGlue() {
  if (lui::bridge() == this) lui::set_bridge(nullptr);
  if (ui::fishview::FishViewerHost::get() == this) ui::fishview::FishViewerHost::set(nullptr);
  session_.on_sub_ui = nullptr;
  session_.on_system_line = nullptr;
  session_.on_cook_event = nullptr;
}

void LuiGlue::attach(ui::UiRoot* ui, HudContext* hud, std::function<MainGameProc*()> proc, scenario::FrontProbe* front,
                     scenario::WorldProbe* world) {
  ui_ = ui;
  hud_ = hud;
  proc_ = std::move(proc);
  front_next_ = front;
  world_next_ = world;
}

void LuiGlue::log(const std::string& line) { log::line("[lui] " + line); }

// ---------------------------------------------------------------- FIX3: FishViewerHost

bool LuiGlue::avatar_seated() const {
  MainGameProc* p = proc_ ? proc_() : nullptr;
  return p && p->seated();
}
bool LuiGlue::avatar_cook_area() const {
  MainGameProc* p = proc_ ? proc_() : nullptr;
  return p && p->cooking_area();
}
bool LuiGlue::avatar_flag_144() const {
  MainGameProc* p = proc_ ? proc_() : nullptr;
  return p && p->busy();  // avatar (as the keep-net cooking gate, net::cooking_start_gate)
}
bool LuiGlue::cook_pending() const { return session_.globals().cook.item_unprocessed != 0; }
bool LuiGlue::catalog_registered(int no) const {
  if (no < 1 || no > net::kCatalogSlots) return false;
  return session_.globals().catalog[static_cast<std::size_t>(no - 1)].registered != 0;
}
float LuiGlue::catalog_length(int no) const {
  if (no < 1 || no > net::kCatalogSlots) return 0.0f;
  return session_.globals().catalog[static_cast<std::size_t>(no - 1)].length_cm;
}
void LuiGlue::register_catalog(int slot) {
  log(std::format("fish card: register keep-net slot {} in the album (0x470EC0)", slot));
  net::send_catalog_update(session_.net(), session_.globals(), slot);
}
void LuiGlue::system_text(int id) { session_.system_chat(id); }

// the system line in the current chat tab.
void LuiGlue::system_line(const std::string& cp949) {
  last_system_line_ = cp949;
  ++system_lines_;
  if (ui::GameInControl* g = hud_ ? hud_->game_in() : nullptr) g->system_line(cp949);
  else if (session_.state() == 7) ui::GameInControl::early_lines().push_back(cp949);  // L4c: state 7 before the HUD
}

// ---------------------------------------------------------------- quests

int LuiGlue::quest_available_count() const { return session_.globals().quest.available_count; }

std::optional<lui::QuestRowView> LuiGlue::quest_available(int row) const {
  const net::QuestClient& q = session_.globals().quest;
  if (row < 0 || row >= q.available_count || row >= static_cast<int>(q.available.size())) return std::nullopt;
  const int index = q.available[static_cast<std::size_t>(row)];
  if (!q.row(index)) return std::nullopt;
  return row_view(q, index);
}

std::optional<lui::QuestRowView> LuiGlue::quest_row(int index) const {
  const net::QuestClient& q = session_.globals().quest;
  if (!q.row(index)) return std::nullopt;
  return row_view(q, index);
}

lui::QuestPanelView LuiGlue::quest_panel() const {
  const net::QuestClient& q = session_.globals().quest;
  lui::QuestPanelView v;
  v.open = q.panel_open;
  v.quest = q.panel_quest;
  v.index = q.panel_index;
  v.mode = q.panel_mode;
  v.current = q.current_quest;
  v.progress_cp949 = q.progress_text;
  v.speech_quest = q.speech_quest;
  v.speech_type = q.speech_type;
  v.hud = q.hud_view;
  v.timer = q.timer_running;
  v.timer_left = q.timer_left;
  return v;
}

std::vector<std::string> LuiGlue::quest_speech(int quest, int type) const {
  std::vector<const net::SpeechDef*> rows;
  for (const net::SpeechDef& s : session_.globals().quest.speech) {
    if (s.quest == quest && s.type == type) rows.push_back(&s);
  }
  std::stable_sort(rows.begin(), rows.end(), [](auto* a, auto* b) { return a->line < b->line; });
  std::vector<std::string> out;
  for (auto* r : rows) out.push_back(r->speech);
  return out;
}

std::optional<lui::RewardView> LuiGlue::quest_reward(int number) const {
  const net::RewardDef* r = session_.globals().quest.reward(number);
  if (!r) return std::nullopt;
  return lui::RewardView{r->image, r->text};
}

void LuiGlue::quest_pick(int list_row) {
  net::quest_pick(session_.globals(), session_, list_row);
}

void LuiGlue::quest_button(int control_id) {
  ++quest_buttons_;
  net::GameGlobals& g = session_.globals();
  const net::SendResult r = net::quest_panel_button(session_.net(), g, session_, control_id);
  log(std::format("quest button 0x{:X} -> {}", control_id, static_cast<int>(r)));
  if (control_id == 0x10 || control_id == 0x12) g.quest.ui_busy = 0;  // the panel's hide
}

// case 7 (and the panel hide).
void LuiGlue::quest_close_all() {
  net::GameGlobals& g = session_.globals();
  session_.ui_broadcast(0x2082136, 1, 0, 0);
  session_.sub_ui_broadcast(0x2083501, 1, 0, 0);
  session_.sub_ui_broadcast(0x2083500, 1, 0, 0);
  session_.sub_ui_broadcast(0x2013503, 1, 0, 0);
  g.quest.panel_open = false;
  g.quest.ui_busy = 0;
  g.quest.list_shown = 0;
}

bool LuiGlue::quest_time_left() const { return net::quest_time_left(session_.globals().quest); }

// case 0x18: no current quest -> GAMEIN line; the panel up -> hidden;
// else shown (OnShow), then Give up shown, Complete hidden and the quest
// box set to type 2: the hand-in is the quest NPC's.
bool LuiGlue::quest_button_hud() {
  net::GameGlobals& g = session_.globals();
  if (g.quest.current_quest != 0 && g.quest.panel_open) {
    session_.sub_ui_broadcast(0x2083501, 1, 0, 0);
    g.quest.panel_open = false;
    return true;
  }
  if (!net::quest_open_current(g, session_)) return false;
  g.quest.hud_view = true;
  g.quest.speech_quest = g.quest.current_quest;
  g.quest.speech_type = 2;
  return true;
}

// ---------------------------------------------------------------- bait / cooking

void LuiGlue::bait_progress(int& done, int& total) const {
  done = total = 0;
  if (MainGameProc* p = proc_ ? proc_() : nullptr) p->bait_progress(done, total);
}

// the gauge's target by kind (rand() % 5 for kind 1), the frame shown.
void LuiGlue::cook_frame_start(int kind) {
  gauge_.start(kind, rng_.rand());
  ++cook_frames_;
  log(std::format("cooking frame: kind {}, target {}", kind, gauge_.target()));
  session_.ui_broadcast(kUiCookFrame, 2, 0, 0);
}

// the step that reaches the target sends FinishCookingReq; one interval later the
// frame closes (the finish sound is S1's, A-LUI-10).
int LuiGlue::cook_gauge_tick(float dt) {
  if (!gauge_.active()) return gauge_.value();
  const net::CookingGauge::Step s = gauge_.update(dt);
  if (s == net::CookingGauge::Step::kFinish) {
    net::send_finish_cooking(session_.net(), session_.globals());
    ++gauge_finish_sent_;
    log(std::format("cooking gauge reached {} after {:.2f} s: FinishCookingReq", gauge_.value(), gauge_.elapsed()));
  } else if (s == net::CookingGauge::Step::kClose) {
    session_.ui_broadcast(kUiCookFrame, 1, 0, 0);
  }
  return gauge_.value();
}

lui::TempItemView LuiGlue::temp_item() const {
  const net::TempItem& t = session_.globals().cook.temp;
  lui::TempItemView v;
  v.valid = t.valid && session_.globals().cook.item_unprocessed != 0;
  v.key = t.item.item_key;
  v.count = t.item.count;
  return v;
}

// command 2.
bool LuiGlue::temp_take() {
  net::GameGlobals& g = session_.globals();
  const std::int32_t key = g.cook.temp.item.item_key;
  int box = 0;
  const net::SendResult r = net::send_take_temp_item(session_.net(), g, &box);
  if (r != net::SendResult::kSent) {
    if (box != 0) session_.ui_broadcast(kUiInfoBox, 2, box, 0);
    return false;
  }
  ++takes_;
  // "<name> has been acquired."
  const std::string name = session_.item_name(key).value_or(std::string());
  std::string t = session_.gamein_text(kTextAcquired);
  if (const auto p = t.find("%s"); p != std::string::npos) t.replace(p, 2, name);
  else t = name + t;
  while (!t.empty() && (t.back() == '\r' || t.back() == '\n')) t.pop_back();
  system_line(t);
  log::line("[chat] " + t);
  return true;
}

// command 3: ItemDropReq(key, 8, record slot), FLApp. The
// world has no ItemDropReq rule yet: the record comes back at the next world entry (A-LUI-11).
bool LuiGlue::temp_discard() {
  net::GameGlobals& g = session_.globals();
  if (!g.cook.temp.valid) return false;
  net::msg::ItemDropReq m;
  m.item_uid = g.cook.temp.item.item_key;
  m.container = 8;
  m.slot = static_cast<std::uint8_t>(g.cook.temp.slot);
  net::send_item_drop_req(session_.net(), m);
  g.cook.item_unprocessed = 0;
  g.cook.temp = net::TempItem{};
  ++discards_;
  return true;
}

void LuiGlue::start_cooking_confirmed() {
  net::GameGlobals& g = session_.globals();
  log(std::format("Start cooking: keep-net slot {}", g.cook.cook_slot));
  net::send_start_cooking(session_.net(), g, g.cook.cook_slot);
}

// param 1 on a fish: the cooking gate.
bool LuiGlue::fish_net_press(int slot) {
  net::GameGlobals& g = session_.globals();
  if (slot < 0 || slot >= net::PlayerInfo::kBagItems || g.player.keep_net[static_cast<std::size_t>(slot)].fish_id < 0) {
    return false;
  }
  MainGameProc* p = proc_ ? proc_() : nullptr;
  const bool area = p && p->cooking_area();
  const bool busy = p && p->busy();
  switch (net::cooking_start_gate(g, area, busy)) {
    case net::CookGate::kNotHere: return false;
    case net::CookGate::kBusy: return true;
    case net::CookGate::kPending:
      session_.system_chat(kTextPending);
      return true;
    case net::CookGate::kAsk:
      g.cook.cook_slot = slot;
      g.cook.cook_fish_id = g.player.keep_net[static_cast<std::size_t>(slot)].fish_id;
      session_.ui_broadcast(kUiStartCookingBox, 2, 0xC7, 0);
      return true;
  }
  return false;
}

// ---------------------------------------------------------------- cash

std::int64_t LuiGlue::cash() const { return session_.globals().player.info.second_currency; }
std::int64_t LuiGlue::gold() const { return session_.globals().player.info.gold; }
int LuiGlue::cash_zone() const { return static_cast<int>(session_.globals().selected_char); }
bool LuiGlue::cash_waiting() const { return session_.globals().cash.waiting != 0; }
void LuiGlue::cash_refresh() { net::send_cash_refresh(session_.net(), session_.globals()); }
void LuiGlue::cash_buy(std::int32_t key, int column) {
  log(std::format("cash buy 0x{:06X} column {}", key, column));
  net::send_cash_item_buy(session_.net(), session_.globals(), key, column);
}
void LuiGlue::cash_charge() { net::send_cash_charge_info(session_.net()); }

// (the consumables page's right press): the use lock, then the renamer
// (use kind 8), the lucky boxes (0x11 / 0x12, token = rand() % 10000) and
// every other item through ItemUseReq(key, 4, slot).
void LuiGlue::use_consumable(int slot) {
  net::GameGlobals& g = session_.globals();
  if (slot < 0 || slot >= net::PlayerInfo::kBagItems) return;
  const net::ItemData& it = g.player.bags[4][static_cast<std::size_t>(slot)];
  if (it.empty()) return;
  if (g.cash.bag_use_pending != 0) {
    log(std::format("item use refused: the bag-4 use lock is set (slot {})", slot));
    return;
  }
  ++uses_;
  last_use_slot_ = slot;
  const int kind = session_.item_use_kind(it.item_key);
  log(std::format("use bag-4 slot {}: item 0x{:06X}, use kind {}", slot, it.item_key, kind));
  if (kind == kUseRenamer) {
    net::open_rename_window(g, session_, slot);
    return;
  }
  if (kind == kUseLuckyPing || kind == kUseLuckyCash) {
    net::send_lucky_box_start(session_.net(), g, session_, rng_.rand() % 10000, it.item_key, slot);
    return;
  }
  net::send_item_use(session_.net(), g, session_, it.item_key, 4, slot);
}

void LuiGlue::lucky_box_finish() { net::send_lucky_box_finish(session_.net(), session_.globals(), session_); }
void LuiGlue::name_check(const std::string& n) { net::send_char_name_check(session_.net(), n); }
void LuiGlue::change_name(const std::string& n) { net::send_char_change_name(session_.net(), session_.globals(), n); }
int LuiGlue::name_check_status() const { return session_.globals().cash.name_check_status; }
void LuiGlue::name_check_reset() { session_.globals().cash.name_check_status = -1; }
std::string LuiGlue::my_name_cp949() const { return session_.globals().player.info.name; }

lui::StatBarView LuiGlue::stat_bar(int i) const {
  if (i < 0 || i > 3) return {};
  const net::StatBar& b = session_.globals().cash.stat_bars[static_cast<std::size_t>(i)];
  return {b.steps, b.step_s, b.elapsed};
}

// every bar loses one of its 100 steps per `step_s` seconds.
void LuiGlue::stat_bars_tick(float dt) {
  for (net::StatBar& b : session_.globals().cash.stat_bars) {
    if (b.steps <= 0 || b.step_s <= 0) continue;
    b.elapsed += dt;
    while (b.elapsed >= b.step_s && b.steps > 0) {
      b.elapsed -= b.step_s;
      --b.steps;
    }
  }
}

bool LuiGlue::special_active(int i) const {
  return i >= 0 && i < 3 && session_.globals().cash.special.active[static_cast<std::size_t>(i)] != 0;
}
std::uint32_t LuiGlue::special_expiry(int i) const {
  return i >= 0 && i < 3 ? session_.globals().cash.special.expiry[static_cast<std::size_t>(i)] : 0;
}

// ---------------------------------------------------------------- probes

nlohmann::json LuiGlue::state_json() const {
  const net::GameGlobals& g = session_.globals();
  nlohmann::json j;
  const lui::QuestPanelView p = quest_panel();
  j["quest"] = {{"panel_open", p.open}, {"mode", p.mode}, {"quest", p.quest}, {"current", p.current},
                {"available", quest_available_count()}, {"progress", text::cp949_to_utf8(p.progress_cp949)},
                {"speech_lines", quest_speech(p.speech_quest, p.speech_type).size()}, {"buttons", quest_buttons_},
                {"speech_type", p.speech_type}, {"hud", p.hud}, {"pelikan", session_.globals().quest.pelikan_shown}};
  j["cook"] = {{"gauge", gauge_.value()},      {"target", gauge_.target()},     {"gauge_active", gauge_.active()},
               {"frames", cook_frames_},        {"finish_sent", gauge_finish_sent_}, {"temp", temp_item().valid},
               {"temp_key", temp_item().key},   {"takes", takes_},              {"discards", discards_},
               {"cook_slot", g.cook.cook_slot}};
  int done = 0, total = 0;
  bait_progress(done, total);
  j["bait"] = {{"done", done}, {"total", total}, {"result", g.cook.bait_result}};
  j["cash"] = {{"cash", cash()},
               {"waiting", cash_waiting()},
               {"uses", uses_},
               {"last_use_slot", last_use_slot_},
               {"name_check", g.cash.name_check_status},
               {"rename_status", g.cash.rename_status},
               {"lucky_panel", g.cash.lucky_panel_shown},
               {"buy_status", g.cash.last_cash_buy_status},
               {"use_kind", g.cash.last_item_use_kind},
               {"kinyo_status", g.cash.kinyo_status},
               {"special", {special_active(0), special_active(1), special_active(2)}},
               {"stat_steps", {stat_bar(0).steps, stat_bar(1).steps, stat_bar(2).steps, stat_bar(3).steps}}};
  j["chat"] = {{"system_lines", system_lines_}, {"last", text::cp949_to_utf8(last_system_line_)}};
  // The client's bags 1 / 2 / 4: the keys (hex) and counts of the filled slots in slot order.
  for (int c : {1, 2, 4}) {
    nlohmann::json keys = nlohmann::json::array(), counts = nlohmann::json::array();
    for (const net::ItemData& it : g.player.bags[static_cast<std::size_t>(c)]) {
      if (it.empty()) continue;
      keys.push_back(std::format("{:06x}", it.item_key));
      counts.push_back(it.count);
    }
    j["bags"][std::to_string(c)] = {{"keys", keys}, {"counts", counts}, {"n", keys.size()}};
  }
  return j;
}

std::optional<nlohmann::json> LuiGlue::query(std::string_view json_pointer) {
  if (json_pointer.rfind("/lui", 0) == 0) {
    try {
      nlohmann::json j;
      j["lui"] = state_json();
      const nlohmann::json::json_pointer ptr{std::string(json_pointer)};
      if (!j.contains(ptr)) return std::nullopt;
      return j.at(ptr);
    } catch (const std::exception&) {
      return std::nullopt;
    }
  }
  return world_next_ ? world_next_->query(json_pointer) : std::nullopt;
}

bool LuiGlue::act(std::string_view args, std::string& error) {
  std::vector<std::string> w;
  std::istringstream in{std::string(args)};
  for (std::string s; in >> s;) w.push_back(s);
  if (w.empty() || w[0] != "lui") {
    if (front_next_) return front_next_->act(args, error);
    error = "no front end";
    return false;
  }
  int n = 0;
  if (w.size() == 3 && w[1] == "quest" && w[2] == "talk") {
    net::quest_talk(session_.globals(), session_);
    return true;
  }
  if (w.size() == 3 && w[1] == "use" && num(w[2], n)) {
    use_consumable(n);
    return true;
  }
  error = "usage: front lui quest talk | front lui use <bag-4 slot>";
  return false;
}

}  // namespace fc
