#include "fl_main/client_session.h"

#include <charconv>
#include <chrono>
#include <thread>
#include <format>
#include <set>
#include <sstream>
#include <string_view>
#include <vector>

#include "engine/core/log.h"
#include "engine/core/text.h"
#include "fl_data/game_data.h"
#include "fl_main/fl_app.h"
#include "fl_main/procs/aquarium_proc.h"
#include "fl_main/procs/char_choice_proc.h"
#include "fl_main/procs/game_start_proc.h"
#include "fl_main/procs/main_game_proc.h"
#include "fl_main/procs/map_choice_proc.h"
#include "fl_main/procs/server_choice_proc.h"
#include "fl_main/procs/tutorial_proc.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/cash_handlers.h"
#include "fl_network/handlers/aqua_handlers.h"
#include "fl_network/handlers/front_handlers.h"
#include "fl_network/handlers/cook_handlers.h"
#include "fl_network/handlers/fishing_handlers.h"
#include "fl_network/handlers/register.h"
#include "fl_network/handlers/item_handlers.h"
#include "fl_network/handlers/quest_handlers.h"
#include "fl_network/handlers/quest_table.h"
#include "fl_network/handlers/session_handlers.h"
#include "fl_network/handlers/tmt_handlers.h"

namespace fc {

ClientSession::ClientSession(FLApp& app, world::WorldConfig world_config, const assets::Vfs* vfs,
                             const data::GameData* data)
    : app_(app), vfs_(vfs), data_(data) {
  world_config.data = data;
  if (!world_config.seats && vfs != nullptr) world_config.seats = world::flm_seat_source(*vfs);  // W4 chairs
  if (!world_config.cook_maps && vfs != nullptr) world_config.cook_maps = world::flm_cook_map_source(*vfs);  // L3
  if (!world_config.bot_maps && vfs != nullptr) world_config.bot_maps = world::flm_bot_map_source(*vfs);  // L6
  world_ = std::make_unique<world::WorldService>(std::move(world_config));
  // 12. packet prototypes + handlers, then the W2 ports over the stubs.
  net::register_client_packets(net_.packets());
  net::register_session_handlers(net_, g_, *this);
  net::register_aqua_handlers(net_, g_, aqua_, *this);  // L1a: Aqua*
  net::register_front_handlers(net_, g_, *this);  // G2: CharDeleteReply
  net::register_item_handlers(net_, g_, *this);  // W3
  net::register_fishing_handlers(net_, g_, *this);  // W4
  net::register_cash_handlers(net_, g_, *this);  // L5
  net::register_presence_handlers(net_, g_, *this, others_);  // L6: other players / bots
  net::register_quest_handlers(net_, g_, *this);    // L2
  if (data_) net::load_quest_table(g_, data_->quests);  // (FLQuestData tables)
  net::register_cook_handlers(net_, g_, *this);  // L3: bait collection, cooking
  net::register_tmt_handlers(net_, g_, *this, &others_);  // L4: tournaments
  net_.login().attach(&world_->login_link().client());
  net_.game().attach(&world_->game_link().client());
  auto observe = [this](const net::Message& m, bool outgoing) {
    auto it = seen_.find(m.get_name());
    if (it == seen_.end()) it = seen_.emplace(std::string(m.get_name()), 0).first;
    ++it->second;
    if (frame_log_) {  // G4a
      std::vector<std::uint8_t> body;
      net::StreamWriter w(&body);
      m.serialize(w);
      std::string hex;
      for (std::uint8_t b : body) hex += std::format(" {:02X}", b);
      *frame_log_ << std::format("#{:<5} {} 0x{:04X} {:<26} len={:<5} |{}\n", ++frame_seq_, outgoing ? "C->S" : "S->C",
                                 m.get_opcode(), m.get_name(), body.size(), hex);
      frame_log_->flush();
    }
    // G4b: the fishing messages in Log.txt, in order, for the comparison with O1 run 5's frames.
    static const std::set<std::string_view> kFishing = {
        "TakeChairReq", "TakeChairReply", "FishingReadyReq", "FishingReadyNotify", "ThrowCorkReq",
        "ThrowCorkReply", "BiteFishNotify", "StrikeFishTrade", "StrikeFishReply", "FightingStartTrade",
        "FightingMotionTrade", "FightingFinishReq", "FightingFinishReply", "UpdateGoldNotify",
        "UpdateExpNotify", "LevelUpNotify", "ChangeDurabilityNotify", "UsedItemNotify", "RiseChairReq",
        "RiseChairNotify"};
    if (kFishing.count(m.get_name())) log::linef("[net] {} {}", outgoing ? "C->S" : "S->C", m.get_name());
  };
  net_.login().set_observer(observe);
  net_.game().set_observer(observe);
  net_.on_system_message = [this](int id) { ui_broadcast(0x2089000, 2, id, 0); };
}

void ClientSession::set_frame_log(const std::filesystem::path& path) {
  frame_log_ = std::make_unique<std::ofstream>(path, std::ios::binary | std::ios::trunc);
  if (!*frame_log_) frame_log_.reset();
}

ClientSession::~ClientSession() {
  net_.login().set_observer(nullptr);
  net_.game().set_observer(nullptr);
}

bool ClientSession::start() {
  std::string err;
  const bool ok = world_->load(err);
  if (!ok) log::line("World: " + err);
  return ok;
}

std::unique_ptr<Proc> ClientSession::make_proc(int state) {
  switch (state) {
    case FLApp::kGameStart: return std::make_unique<GameStartProc>(this);
    case FLApp::kServerChoice: return std::make_unique<ServerChoiceProc>(this);
    case FLApp::kMainGame: return std::make_unique<MainGameProc>(main_game_hud_);  // HUD hooks
    default: return FLApp::default_proc(state);
  }
}

// ---------------------------------------------------------------- hooks

void ClientSession::tick(float dt) {
  world_->tick(dt);  // the server answers last frame's requests
  net_.pump();       // on both connections: the handlers run here
  net::tick_item_cooldown(g_, dt);  // L5: the HP-item cooldown
  net::quest_timer_tick(g_.quest, dt);  // L2: the quest time window's countdown [I]
  net::tmt_clock_tick(g_.tmt, dt);      // L4: the tournament clock (display only)
}

bool ClientSession::login_alive() const { return const_cast<net::NetClient&>(net_).login().connected(); }
bool ClientSession::game_alive() const { return const_cast<net::NetClient&>(net_).game().connected(); }

bool ClientSession::connect_login() {
  // mode 1: 127.0.0.1:4000 (string, port 0xFA0).
  return world_->connect_login();
}

// Sleep(ms) (CheckOutReply: 1.5 s before the login reconnect). The whole client
// stops like the original's; with --fixed-dt the frame time does not see it.
void ClientSession::block_ms(int ms) {
  if (ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

void ClientSession::request_state(int state) { app_.set_state(state); }
void ClientSession::ui_broadcast(std::uint32_t msg, int a, int b, int c) { app_.ui_broadcast(msg, a, b, c); }

int ClientSession::state() const { return app_.state(); }
void ClientSession::set_state(int state) { app_.set_state(state); }
void ClientSession::state_tick() { app_.state_tick(); }
int ClientSession::return_state() const { return app_.return_state(); }
void ClientSession::set_return_state(int state) { app_.set_return_state(state); }
void ClientSession::set_login_expected(bool on) { app_.set_login_expected(on); }
void ClientSession::set_game_expected(bool on) { app_.set_game_expected(on); }
void ClientSession::start_clock(int hour, int minute) { app_.clock().start(hour, minute); }

void ClientSession::server_choice_set_char_list_flag() {
  if (auto* p = dynamic_cast<ServerChoiceProc*>(app_.proc())) p->set_char_list_received(1);
}

void ClientSession::char_choice_refresh() {
  // the character preview models (G2, fl_main/front_screens).
  if (on_char_choice_refresh) on_char_choice_refresh();
}

void ClientSession::zone_list_refreshed() {
  if (on_zone_list) on_zone_list();
}

bool ClientSession::load_avatar_shop(int index) {
  // for the map of ChannelList row.
  if (vfs_ == nullptr) {
    log::linef("World: no game folder, shop {} not loaded", index);
    return true;
  }
  const int map = g_.channels[static_cast<std::size_t>(g_.channel_row)].map_index;
  data::ShopFile file;
  data::ShopLists lists;
  data::LoadLog lg;
  const bool ok = data::load_shop(*vfs_, index, map, file, lists, lg);
  for (const std::string& l : lg.lines) log::line(l);
  for (const std::string& e : lg.errors) log::line(e);
  if (ok) {
    shop_file_ = std::move(file);
    shop_lists_ = std::move(lists);
  }
  return ok;
}

std::optional<net::ItemStats> ClientSession::item_stats(std::int32_t item_key) {
  if (!data_) return std::nullopt;
  const int i = data_->items.items.find_by_code(static_cast<std::uint32_t>(item_key));
  if (i < 0) return std::nullopt;
  const data::ItemRecord& r = data_->items.items.records[static_cast<std::size_t>(i)];
  net::ItemStats s;
  s.a = static_cast<std::int32_t>(r.v4c);
  s.b = static_cast<std::int32_t>(r.v54);
  s.c = static_cast<std::int32_t>(r.v50);
  s.d = static_cast<std::int32_t>(r.v58);
  s.e = r.v5c;
  return s;
}

std::optional<net::FishInfo> ClientSession::fish_info(std::uint32_t fish_id) {
  if (!data_) return std::nullopt;
  const data::FishRecord* f = data_->items.fish.find(static_cast<std::uint16_t>(fish_id));
  if (f == nullptr || fish_id > 0xFFFF) return std::nullopt;
  net::FishInfo i;
  i.catalog_no = f->enabled;
  i.category = f->f5103;
  i.name = f->name;
  i.f5105 = f->fl5105();
  i.f5106 = f->fl5106();
  i.f5107 = f->fl5107();
  return i;
}

// L5: ITEM use kind and the item name for the cash handlers.
int ClientSession::item_use_kind(std::int32_t item_key) {
  if (!data_) return -1;
  const int i = data_->items.items.find_by_code(static_cast<std::uint32_t>(item_key));
  return i < 0 ? -1 : static_cast<int>(data_->items.items.records[static_cast<std::size_t>(i)].v78);
}

std::string ClientSession::string_data(int id) {
  return data_ ? std::string(data_->strings.get(id)) : std::string();
}

std::string ClientSession::gamein_text(int id) {
  return data_ && id >= 0 ? std::string(data_->gamein.text(static_cast<std::size_t>(id))) : std::string();
}

void ClientSession::chat_line(const std::string& text) {
  // The handlers already log the line ("[chat] ..."); the HUD's chat window shows it (LUI's glue
  // when it is up, else G4b's hook). L5's say_gamein sends the same GAMEIN line through
  // system_chat first: shown once.
  if (text == last_system_text_) {
    last_system_text_.clear();
    return;
  }
  if (on_system_line) on_system_line(text);
  else if (on_chat_line) on_chat_line(text);
}

std::optional<std::string> ClientSession::item_name(std::int32_t item_key) {
  if (!data_) return std::nullopt;
  const int i = data_->items.items.find_by_code(static_cast<std::uint32_t>(item_key));
  if (i < 0) return std::nullopt;
  return data_->items.items.records[static_cast<std::size_t>(i)].name;
}

void ClientSession::sub_ui_broadcast(std::uint32_t msg, int a, int b, int c) {
  // the in-game sub-UI windows (Quest.mpd: LUI's quest panels).
  log::linef("UI sub message 0x{:X} ({}, {}, {})", msg, a, b, c);
  if (msg == 0x2013503 && (a == 1 || a == 2)) g_.quest.pelikan_shown = a == 2 ? 1 : 0;
  if (on_sub_ui) on_sub_ui(msg, a, b, c);
}

std::int32_t ClientSession::item_durability(std::int32_t item_key) {
  if (!data_) return 0;
  const int i = data_->items.items.find_by_code(static_cast<std::uint32_t>(item_key));
  if (i < 0) return 0;
  return static_cast<std::int32_t>(data_->items.items.records[static_cast<std::size_t>(i)].v64);
}

void ClientSession::system_chat(int gamein_id) {
  // a system line in the chat window (the chat window is G6u); logged meanwhile.
  std::string text;
  if (data_) text = std::string(data_->gamein.text(static_cast<std::size_t>(gamein_id)));
  log::linef("[chat] {}", text.empty() ? std::format("GAMEIN 0x{:X}", gamein_id) : text);
  last_system_text_ = text;
  if (text.empty()) return;
  if (on_system_line) on_system_line(text);  // LUI: the chat window
  else if (on_chat_line) on_chat_line(text);  // G4b
}

bool ClientSession::connect_game(const std::string& host, std::uint32_t port) {
  return world_->connect_game(host, port);  // mode 0
}

void ClientSession::disconnect_all() {
  net::msg::LogoutReq logout;
  net::send_logout_req(net_, logout);
  world_->disconnect_all();
}

// ---------------------------------------------------------------- probes

nlohmann::json ClientSession::state_json() const {
  nlohmann::json j = world_->state_json();
  const net::CharSlot& p = g_.player.info;
  j["client"] = {{"state", app_.state()},
                 {"active_state", app_.active_state()},
                 {"selected_char", g_.selected_char},
                 {"map_index", g_.channels[0].map_index},
                 {"object_id", g_.my_object_id},
                 {"spawn", nlohmann::json::array({g_.spawn_x, g_.spawn_z})},
                 {"name", text::cp949_to_utf8(p.name)},
                 {"level", p.level},
                 {"gold", p.gold},
                 {"hp", p.hp},
                 {"hp_max", p.hp_max},
                 {"game_time", nlohmann::json::array({g_.game_hour, g_.game_minute})}};
  // W4: what the fishing handlers wrote.
  const net::FishingClient& f = g_.fishing;
  int keep_net = 0;
  for (const net::FishEntry& e : g_.player.keep_net) keep_net += e.fish_id >= 0 ? 1 : 0;
  j["client"]["fishing"] = {{"seated", f.seated},
                            {"take_chair_status", f.take_chair_status},
                            {"ready_count", f.ready_count},
                            {"cork_landed", f.cork_landed},
                            {"fish_id", f.fish_id},
                            {"bite_size", f.bite_size},
                            {"distance", f.distance},
                            {"fight_table_built", f.fight_table_built},
                            {"finish_status", f.finish_status},
                            {"caught", f.caught_count},
                            {"lost", f.lost_count},
                            {"last_exp", f.last_exp_display},
                            {"last_line", f.last_catch_line},
                            {"keep_net", keep_net},
                            {"exp", p.exp},
                            {"exp_progress", p.exp_progress}};
  // FIX3: the session's catch list (FLItemManager), oldest first: {fish, slot}.
  nlohmann::json catches = nlohmann::json::array();
  for (const net::CatchEntry& c : g_.catch_list) catches.push_back({{"fish", c.fish_id}, {"slot", c.slot}});
  j["client"]["catch_list"] = {{"count", catches.size()}, {"entries", catches}};
  // Q1: the worn equipment (player info slots 1..13) as ITEM keys and counts, e.g.
  // `expect world /client/equipment/10/key == 655364` (0x0A0004, a bait).
  nlohmann::json equip = nlohmann::json::array();
  for (const net::ItemData& d : g_.player.equipment) {
    equip.push_back({{"key", d.item_key}, {"count", d.count}, {"durability", d.durability}});
  }
  j["client"]["equipment"] = equip;
  // L6: the other avatars the presence handlers keep.
  nlohmann::json others = nlohmann::json::array();
  for (const net::OtherAvatar& a : others_.list) {
    others.push_back({{"id", a.object_id}, {"name", text::cp949_to_utf8(a.name)}, {"fsm", net::other_fsm_name(a.fsm)},
                      {"seat", a.seat}, {"animation", a.animation}});
  }
  j["client"]["others"] = others;
  j["client"]["others_count"] = others_.list.size();
  j["client"]["other_errors"] = others_.errors.size();
  // L2: what the quest handlers wrote (FLQuestData / FLQuestPannel fields).
  const net::QuestClient& q = g_.quest;
  nlohmann::json rows = nlohmann::json::array();
  for (const net::QuestDef& r : q.quests) rows.push_back({{"quest", r.number}, {"state", r.state}, {"start", r.start}});
  j["client"]["tmt"] = tmt_state_json();  // L4
  j["client"]["quest"] = {{"loaded", q.loaded},
                          {"current", q.current_quest},
                          {"available", q.available_count},
                          {"panel_mode", q.panel_mode},
                          {"pending", q.pending},
                          {"progress", q.progress_text},
                          {"list_records", q.quest_list_records},
                          {"start_status", q.last_start_status},
                          {"finish_status", q.last_finish_status},
                          {"fail_status", q.last_fail_status},
                          {"rewards", q.rewards_received},
                          {"grade", p.grade},
                          {"grade_exp", p.grade_exp},
                          {"rows", rows}};
  return j;
}

std::optional<nlohmann::json> ClientSession::query(std::string_view json_pointer) {
  try {
    const nlohmann::json j = state_json();
    const nlohmann::json::json_pointer ptr{std::string(json_pointer)};
    if (!j.contains(ptr)) return std::nullopt;
    return j.at(ptr);
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

bool ClientSession::known(std::string_view name) const {
  return net::msg::find_message_info(name) != nullptr;
}

std::uint64_t ClientSession::count(std::string_view name) const {
  auto it = seen_.find(name);
  return it == seen_.end() ? 0 : it->second;
}

bool ClientSession::act(std::string_view args, std::string& error) {
  std::vector<std::string> w;
  std::istringstream in{std::string(args)};
  for (std::string s; in >> s;) w.push_back(s);
  auto to_int = [](const std::string& s, int& v) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
  };
  int n = 0;
  if (w.size() == 2 && w[0] == "slot" && to_int(w[1], n)) return click_server_slot(n, error);
  if (w.size() == 3 && w[0] == "create" && to_int(w[1], n)) return create_character(n, w[2], error);
  if (w.size() == 2 && w[0] == "select") return select_character(w[1], error);
  if (!w.empty() && w[0] == "fish") return fishing_action(w, error);  // W4
  if (!w.empty() && w[0] == "quest") return quest_action(w, error);   // L2
  if (!w.empty() && w[0] == "tmt") return tmt_action(w, error);       // L4
  error = "usage: front slot <0..10> | front create <1..4> <name> | front select <name> | front fish ... | "
          "front quest ... | front tmt ...";
  return false;
}

// ---------------------------------------------------------------- headless front end

// (Map Select click handler), the part after the control-id lookup.
bool ClientSession::click_server_slot(int slot, std::string& error) {
  if (slot < 0 || slot >= 0xB) {
    error = "slot must be 0..10";
    return false;
  }
  // click sound (S1).
  if (g_.checked_in == 0) {  // not checked in (or already clicked): ignored
    error = "the login server has not checked us in yet (CheckInReply)";
    return false;
  }
  const int idx = slot + g_.server_page * 12;
  g_.selected_server_slot = slot;
  if (idx >= net::kServerSlots || g_.servers[static_cast<std::size_t>(idx)].disabled()) {
    error = std::format("Map Select slot {} has no server", slot);
    return false;  // the original returns without doing anything
  }
  // (UI + slot*4 == 1: the slot is full -> box 0x38; the UI keeps that flag, G2.)
  auto* proc = dynamic_cast<ServerChoiceProc*>(app_.proc());  // (state 2 only)
  if (proc == nullptr) {
    error = "Map Select needs state 2 (the original dereferences the ServerChoice proc)";
    return false;
  }
  if (proc->char_list_received() == 0) {
    const net::ServerEntry& e = g_.servers[static_cast<std::size_t>(idx)];
    if (!connect_game(e.host, e.port)) {
      ui_broadcast(0x2089000, 2, 0x3A, 0);
      error = "connecting to the map server failed";
      return false;
    }
    proc->set_waiting(1);
  }
  g_.checked_in = 0;
  ui_broadcast(0x2089901, 1, 0, 0);
  ui_broadcast(0x2082203, 2, 0, 0);
  g_.d51520 = 1;
  return true;
}

// W4 headless fishing actions (what the avatar FSM sends, G3/G4 will replace them):
//   front fish sit <seat> | ready | cast <x> <z> <power> | strike <0|1> | finish <0|1> [score] |
//   rise | catalog <keep-net slot>
bool ClientSession::fishing_action(const std::vector<std::string>& w, std::string& error) {
  auto num = [](const std::string& s, float& v) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
  };
  if (app_.state() != FLApp::kMainGame) {
    error = "fishing needs state 7";
    return false;
  }
  if (w.size() >= 2 && w[1] == "core") {  // G4b: the avatar's fishing core (debug path)
    if (!on_fish_debug) {
      error = "no MainGame proc";
      return false;
    }
    return on_fish_debug(std::vector<std::string>(w.begin() + 2, w.end()), error);
  }
  net::SendResult r = net::SendResult::kNotConnected;
  float a = 0, b = 0, c = 0;
  if (w.size() == 3 && w[1] == "sit" && num(w[2], a)) {
    r = net::send_take_chair(net_, static_cast<int>(a));
  } else if (w.size() == 2 && w[1] == "ready") {
    r = net::send_fishing_ready(net_);  // (S2 begin)
  } else if (w.size() == 5 && w[1] == "cast" && num(w[2], a) && num(w[3], b) && num(w[4], c)) {
    r = net::send_throw_cork(net_, a, b, c);
  } else if (w.size() == 3 && w[1] == "strike" && num(w[2], a)) {
    r = net::send_strike(net_, g_, a != 0.0f);
  } else if ((w.size() == 3 || w.size() == 4) && w[1] == "finish" && num(w[2], a) && (w.size() == 3 || num(w[3], b))) {
    const auto fish = g_.fishing.fish_id >= 0 ? static_cast<std::uint32_t>(g_.fishing.fish_id) : g_.fishing.strike_fish_id;
    r = net::send_fighting_finish(net_, g_, a != 0.0f, fish, b);
  } else if (w.size() == 2 && w[1] == "rise") {
    r = net::send_rise_chair(net_);
  } else if (w.size() == 3 && w[1] == "catalog" && num(w[2], a)) {
    r = net::send_catalog_update(net_, g_, static_cast<int>(a));
  } else {
    error = "usage: front fish sit <seat> | ready | cast <x> <z> <power> | strike <0|1> | finish <0|1> [score] | "
            "rise | catalog <slot>";
    return false;
  }
  if (r != net::SendResult::kSent) {
    error = r == net::SendResult::kDropped ? "dropped by the send limiter" : "not connected";
    return false;
  }
  return true;
}

// L2 headless quest actions (what the quest NPC, the quest list and Quest.mpd's buttons do;
// the panel UI is a later phase):
//   front quest talk talk to the quest NPC
//   front quest pick <row> click row <row> of the offered list
//   front quest accept <quest> talk + pick the row of QuestNumber <quest> + Accept (0x11)
//   front quest open HUD quest button: panel on the current quest,
//                               progress and hand-in selection
//   front quest finish open + Complete (0x14 -> FinishQuestReq); fails unless
//                               the panel is in mode 3 (all requests met), like the disabled button
//   front quest giveup open + Give up (0x13 -> FailQuestReq)
//   front quest close           Close (0x10)
//   front quest button <id> any panel button id
bool ClientSession::quest_action(const std::vector<std::string>& w, std::string& error) {
  auto to_int = [](const std::string& s, int& v) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
  };
  if (app_.state() != FLApp::kMainGame) {
    error = "quests need state 7";
    return false;
  }
  if (!g_.quest.loaded) {
    error = "the quest tables (QUESTDATA) are not loaded";
    return false;
  }
  auto sent = [&error](net::SendResult r) {
    if (r == net::SendResult::kSent) return true;
    error = r == net::SendResult::kDropped ? "dropped by the send limiter" : "not connected / no quest on the panel";
    return false;
  };
  int n = 0;
  if (w.size() == 2 && w[1] == "talk") {
    const int r = net::quest_talk(g_, *this);
    log::linef("Quest NPC: {}", r);
    return true;
  }
  if (w.size() == 3 && w[1] == "pick" && to_int(w[2], n)) {
    if (!net::quest_pick(g_, *this, n)) {
      error = std::format("the quest list has no row {}", n);
      return false;
    }
    return true;
  }
  if (w.size() == 3 && w[1] == "accept" && to_int(w[2], n)) {
    net::quest_talk(g_, *this);
    for (int row = 0; row < g_.quest.available_count; ++row) {
      const net::QuestDef* q = g_.quest.row(g_.quest.available[static_cast<std::size_t>(row)]);
      if (q && q->number == n) {
        net::quest_pick(g_, *this, row);
        return sent(net::quest_panel_button(net_, g_, *this, 0x11));
      }
    }
    error = std::format("quest {} is not offered here (map, level, grade or state)", n);
    return false;
  }
  if (w.size() == 2 && w[1] == "open") {
    if (!net::quest_open_current(g_, *this)) {
      error = "no current quest";
      return false;
    }
    return true;
  }
  if (w.size() == 2 && (w[1] == "finish" || w[1] == "giveup")) {
    if (!net::quest_open_current(g_, *this)) {
      error = "no current quest";
      return false;
    }
    // Quest.mpd enables Complete only in mode 3 (control); `button 20` forces it.
    if (w[1] == "finish" && g_.quest.panel_mode != 3) {
      error = std::format("Complete is disabled (panel mode {}: {})", g_.quest.panel_mode, g_.quest.progress_text);
      return false;
    }
    return sent(net::quest_panel_button(net_, g_, *this, w[1] == "finish" ? 0x14 : 0x13));
  }
  if (w.size() == 2 && w[1] == "close") return sent(net::quest_panel_button(net_, g_, *this, 0x10));
  if (w.size() == 3 && w[1] == "button" && to_int(w[2], n)) return sent(net::quest_panel_button(net_, g_, *this, n));
  error = "usage: front quest talk | pick <row> | accept <quest> | open | finish | giveup | close | button <id>";
  return false;
}

bool ClientSession::create_character(int avatar, const std::string& name, std::string& error) {
  if (app_.state() != FLApp::kCharChoice) {
    error = "character creation needs state 4";
    return false;
  }
  net::msg::CharCreateReq req;
  req.avatar_slot_1to4 = static_cast<std::uint8_t>(avatar);
  req.name = text::utf8_to_cp949(name);
  const net::SendResult r = net::send_char_create_req(net_, req);  // slot 1
  if (r != net::SendResult::kSent) {
    error = r == net::SendResult::kDropped ? "dropped by the send limiter (slot 1)" : "not connected";
    return false;
  }
  return true;
}

bool ClientSession::select_character(const std::string& name, std::string& error) {
  if (app_.state() != FLApp::kCharChoice) {
    error = "character selection needs state 4";
    return false;
  }
  const std::string cp = text::utf8_to_cp949(name);
  for (std::uint32_t i = 0; i < net::kCharSlots; ++i) {
    if (g_.chars[i].slot != 0 && g_.chars[i].name == cp) {
      g_.selected_char = i;  // (the select screen sets it on click)
      // (character slot click): ZoneListReq with row 0's channel id
      // the world answers only this request (A-W2-18).
      net::msg::ZoneListReq zl;
      zl.f0 = static_cast<std::int16_t>(g_.channels[0].channel_id);
      net::send_zone_list_req(net_, zl);
      net::msg::CharSelectReq req;
      req.name = cp;
      if (net::send_char_select_req(net_, req) != net::SendResult::kSent) {
        error = "not connected";
        return false;
      }
      return true;
    }
  }
  error = "no character named '" + name + "' in the list";
  return false;
}

// tail (L1c): in state 5 an ItemMoveReply counts down the aquarium UI's pending
// moves while it waits; the last one ends the wait.
void ClientSession::item_moved() {
  net::AquaUiState& ui = aqua_.ui;
  if (!ui.waiting) return;
  if (ui.pending > 0) --ui.pending;
  if (ui.pending != 0) return;
  ui.waiting = false;
}

}  // namespace fc
