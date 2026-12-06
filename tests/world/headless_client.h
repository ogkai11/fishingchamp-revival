// A client without procs or UI for the world tests: the real NetClient, the ported session
// handlers and GameGlobals, and a tiny FLApp stand-in that records state requests.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "fl_network/generated/messages.h"
#include "fl_data/game_data.h"
#include "fl_network/handlers/aqua_handlers.h"
#include "fl_network/handlers/item_handlers.h"
#include "fl_network/handlers/cash_handlers.h"
#include "fl_network/handlers/fishing_handlers.h"
#include "fl_network/handlers/quest_handlers.h"
#include "fl_network/handlers/quest_table.h"
#include "fl_network/handlers/register.h"
#include "fl_network/handlers/session_handlers.h"
#include "fl_network/handlers/tmt_handlers.h"
#include "fl_network/send_message.h"
#include "world/world_service.h"

namespace fc::test {

class HeadlessClient final : public net::ClientApp {
 public:
  explicit HeadlessClient(world::WorldService& w, const data::GameData* data = nullptr)
      : world_(w), net_(clock_), data_(data) {
    net::register_client_packets(net_.packets());
    net::register_session_handlers(net_, g_, *this);
    net::register_item_handlers(net_, g_, *this);
    net::register_fishing_handlers(net_, g_, *this);  // W4
    net::register_cash_handlers(net_, g_, *this);     // L5
    net::register_aqua_handlers(net_, g_, aqua_, *this);  // L1a/L1b
    net::register_quest_handlers(net_, g_, *this);    // L2
    if (data_) net::load_quest_table(g_, data_->quests);
    net::register_tmt_handlers(net_, g_, *this);      // L4
    net_.login().attach(&w.login_link().client());
    net_.game().attach(&w.game_link().client());
    auto observe = [this](const net::Message& m, bool outgoing) {
      (outgoing ? sent_ : received_).emplace_back(m.get_name());
    };
    net_.login().set_observer(observe);
    net_.game().set_observer(observe);
  }

  // One frame of the main loop: world first, then the client's receive loop.
  void frame(int n = 1) {
    for (int i = 0; i < n; ++i) {
      world_.tick(1.0f / 60.0f);
      net_.pump();
      clock_.advance(17);
    }
  }

  // The Map Select click (the part after the UI checks): connect the game socket
  // to the chosen slot's host/port.
  bool click_slot(int slot) {
    if (g_.checked_in == 0) return false;
    const net::ServerEntry& e = g_.servers[static_cast<std::size_t>(slot)];
    if (e.disabled()) return false;
    g_.selected_server_slot = slot;
    if (!connect_game(e.host, e.port)) return false;
    g_.checked_in = 0;
    g_.d51520 = 1;
    return true;
  }

  // ---- ClientApp ----
  int state() const override { return state_; }
  void set_state(int s) override {
    if (s == state_) return;
    state_ = s;
    states_.push_back(s);
  }
  void state_tick() override { ++state_ticks_; }
  int return_state() const override { return return_state_; }
  void set_return_state(int s) override { return_state_ = s; }
  void item_moved() override { ++items_moved_; }
  void set_login_expected(bool on) override { login_expected_ = on; }
  void set_game_expected(bool on) override { game_expected_ = on; }
  void start_clock(int h, int m) override { clock_hm_ = {h, m}; }
  void ui_broadcast(std::uint32_t msg, int a, int b, int c) override { ui_.push_back({msg, a, b, c}); }
  void server_choice_set_char_list_flag() override { char_list_flag_ = true; }
  void system_chat(int id) override { chat_.push_back(id); }
  void wear_item(std::int32_t key, int slot) override { worn_.push_back({key, slot}); }
  std::optional<net::ItemStats> item_stats(std::int32_t key) override {
    const auto* d = world_.game_data();
    if (!d) return std::nullopt;
    const int i = d->items.items.find_by_code(static_cast<std::uint32_t>(key));
    if (i < 0) return std::nullopt;
    const auto& r = d->items.items.records[static_cast<std::size_t>(i)];
    return net::ItemStats{static_cast<std::int32_t>(r.v4c), static_cast<std::int32_t>(r.v54),
                          static_cast<std::int32_t>(r.v50), static_cast<std::int32_t>(r.v58), r.v5c};
  }
  std::int32_t item_durability(std::int32_t key) override {
    const auto* d = world_.game_data();
    if (!d) return 0;
    const int i = d->items.items.find_by_code(static_cast<std::uint32_t>(key));
    return i < 0 ? 0 : static_cast<std::int32_t>(d->items.items.records[static_cast<std::size_t>(i)].v64);
  }
  bool connect_login() override { return world_.connect_login(); }
  bool connect_game(const std::string& host, std::uint32_t port) override { return world_.connect_game(host, port); }
  // W4: FISH.FOB / STRINGDATA / GAMEINMESSAGE for the fishing handlers (when tables are given).
  std::optional<net::FishInfo> fish_info(std::uint32_t id) override {
    const data::FishRecord* f = data_ ? data_->items.fish.find(static_cast<std::uint16_t>(id)) : nullptr;
    if (f == nullptr) return std::nullopt;
    return net::FishInfo{f->enabled, f->f5103, f->name, f->fl5105(), f->fl5106(), f->fl5107()};
  }
  std::string string_data(int id) override { return data_ ? std::string(data_->strings.get(id)) : std::string(); }
  std::string gamein_text(int id) override {
    return data_ && id >= 0 ? std::string(data_->gamein.text(static_cast<std::size_t>(id))) : std::string();
  }
  void chat_line(const std::string& text) override { chat_lines_.push_back(text); }
  void fishing_event(net::FishingEvent ev, std::int32_t, std::int32_t) override { events_.push_back(ev); }
  // L5: ITEM use kind and name.
  int item_use_kind(std::int32_t key) override {
    const auto* d = world_.game_data();
    const int i = d ? d->items.items.find_by_code(static_cast<std::uint32_t>(key)) : -1;
    return i < 0 ? -1 : static_cast<int>(d->items.items.records[static_cast<std::size_t>(i)].v78);
  }
  void avatar_motion(int motion, std::int32_t) override { motions_.push_back(motion); }
  void lucky_box_animation(std::int32_t, int box) override { lucky_anims_.push_back(box); }
  void open_charge_page(const std::string& text) override { charge_pages_.push_back(text); }
  void avatar_renamed(const std::string& name) override { renamed_.push_back(name); }
  // L2
  std::optional<std::string> item_name(std::int32_t key) override {
    const auto* d = world_.game_data();
    if (!d) return std::nullopt;
    const int i = d->items.items.find_by_code(static_cast<std::uint32_t>(key));
    if (i < 0) return std::nullopt;
    return d->items.items.records[static_cast<std::size_t>(i)].name;
  }
  void sub_ui_broadcast(std::uint32_t msg, int a, int b, int c) override { sub_ui_.push_back({msg, a, b, c}); }
  void play_sound(int id) override { sounds_.push_back(id); }

  struct UiMsg {
    std::uint32_t msg;
    int a, b, c;
  };

  net::FakeClock clock_;
  world::WorldService& world_;
  net::NetClient net_;
  net::GameGlobals g_;
  int state_ = 1;
  std::vector<int> states_;
  int state_ticks_ = 0;
  bool login_expected_ = false, game_expected_ = false, char_list_flag_ = false;
  std::pair<int, int> clock_hm_{-1, -1};
  std::vector<UiMsg> ui_;
  std::vector<int> chat_;
  std::vector<std::pair<std::int32_t, int>> worn_;
  std::vector<std::string> sent_, received_;
  const data::GameData* data_ = nullptr;
  std::vector<std::string> chat_lines_;  // W4: chat_line texts
  std::vector<net::FishingEvent> events_;
  std::vector<int> motions_, lucky_anims_;                  // L5
  std::vector<std::string> charge_pages_, renamed_;         // L5
  net::AquaGlobals aqua_;  // L1b: what the aquarium handlers wrote
  int return_state_ = 0;
  int items_moved_ = 0;
  std::vector<UiMsg> sub_ui_;  // L2: calls
  std::vector<int> sounds_;    // L4
};

}  // namespace fc::test
