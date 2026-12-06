// The client's network side wired into the app (phase W2): the offline world service, the
// client NetClient with the ported session handlers and GameGlobals, and the hooks FLApp and
// the scenario runner use.
//
// Per frame (FLApp::frame, PLAN §1.2 decision 5): world tick (the world answers what the client
// sent last frame) -> client receive loop (handlers run, states are requested) -> watchdog ->
// state tick. Both happen inside WorldTickHook::tick.
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "fl_data/shop.h"
#include "fl_main/app_hooks.h"
#include "fl_main/front_end.h"
#include "fl_main/procs/main_game_hud.h"
#include "fl_main/procs/proc.h"
#include "fl_main/scenario_probes.h"
#include "fl_network/handlers/aqua_state.h"
#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/game_globals.h"
#include "fl_network/handlers/presence_handlers.h"
#include "fl_network/send_message.h"
#include "world/world_service.h"

namespace fc::assets {
class Vfs;
}
namespace fc::data {
struct GameData;
}

namespace fc {

class FLApp;

class ClientSession final : public WorldTickHook,
                            public ConnectionStatus,
                            public FrontEnd,
                            public net::ClientApp,
                            public scenario::WorldProbe,
                            public scenario::MessageProbe,
                            public scenario::FrontProbe {
 public:
  // `vfs` and `data` may be null (no game folder): names come from the rules, shop loading is
  // skipped (logged) and item stats are 0.
  ClientSession(FLApp& app, world::WorldConfig world_config, const assets::Vfs* vfs, const data::GameData* data);
  ~ClientSession() override;
  ClientSession(const ClientSession&) = delete;
  ClientSession& operator=(const ClientSession&) = delete;

  // Loads the save file (logs problems; false when the file was unreadable).
  bool start();

  // Builds the proc of a state with this session as its front end (FLApp::set_proc_factory).
  std::unique_ptr<Proc> make_proc(int state);
  // The in-game UI hooks the MainGame proc calls (phase HUD, fl_main/hud_context.*).
  void set_main_game_hud(MainGameHud* hud) { main_game_hud_ = hud; }

  world::WorldService& world() { return *world_; }
  net::NetClient& net() { return net_; }
  net::GameGlobals& globals() { return g_; }
  net::OtherAvatars& others() { return others_; }
  net::AquaGlobals& aqua_globals() { return aqua_; }  // L1a

  // ---- WorldTickHook ----
  void tick(float dt) override;
  // ---- ConnectionStatus (on the two connection singletons) ----
  bool login_alive() const override;
  bool game_alive() const override;
  // ---- FrontEnd ----
  bool connect_login() override;
  void block_ms(int ms) override;  // FIX2: Sleep() inside a handler (CheckOutReply)
  void request_state(int state) override;
  void ui_broadcast(std::uint32_t msg, int a, int b, int c) override;
  // ---- net::ClientApp ----
  int state() const override;
  void set_state(int state) override;
  void state_tick() override;
  int return_state() const override;
  void set_return_state(int state) override;
  void item_moved() override;
  void set_login_expected(bool on) override;
  void set_game_expected(bool on) override;
  void start_clock(int hour, int minute) override;
  void server_choice_set_char_list_flag() override;
  void char_choice_refresh() override;
  void zone_list_refreshed() override;
  bool load_avatar_shop(int index) override;
  std::optional<net::ItemStats> item_stats(std::int32_t item_key) override;
  std::int32_t item_durability(std::int32_t item_key) override;
  void system_chat(int gamein_id) override;
  std::optional<net::FishInfo> fish_info(std::uint32_t fish_id) override;  // W4
  std::string string_data(int id) override;
  std::string gamein_text(int id) override;
  int item_use_kind(std::int32_t item_key) override;      // L5
  void chat_line(const std::string& text) override;
  std::optional<std::string> item_name(std::int32_t item_key) override;              // L2
  void sub_ui_broadcast(std::uint32_t msg, int a, int b, int c) override;           // L2
  bool connect_game(const std::string& host, std::uint32_t port) override;
  void disconnect_all() override;
  // ---- scenario probes ----
  std::optional<nlohmann::json> query(std::string_view json_pointer) override;
  bool known(std::string_view name) const override;
  std::uint64_t count(std::string_view name) const override;
  bool act(std::string_view args, std::string& error) override;

  // The world state plus a "/client" view of GameGlobals (for `expect world`).
  nlohmann::json state_json() const;

  // G2: hooks the front screens (fl_main/front_screens) set: the CharChoice preview refresh
  // the zone frame refresh after ZoneListReply.
  std::function<void()> on_char_choice_refresh;
  std::function<void()> on_zone_list;
  // G3: the MainGame proc's side of the handlers (fl_main/main_game.*): the avatar / fishing
  // reactions (W4's fishing_event), the clock in state 7 and wearing.
  std::function<void(net::FishingEvent, std::int32_t, std::int32_t)> on_fishing_event;
  std::function<void(int, int)> on_game_time;
  // G4b: `front fish core ...` (MainGameProc::debug_fishing).
  std::function<bool(const std::vector<std::string>&, std::string&)> on_fish_debug;
  // G4b: into the HUD's chat window (the catch line, GAMEIN texts).
  std::function<void(const std::string&)> on_chat_line;
  // Q1: UpdateExpNotify / LevelUpNotify refresh FlCGameInMyChaInfo (HudContext, main.cpp).
  std::function<void()> on_refresh_album;
  void refresh_album() override {
    if (on_refresh_album) on_refresh_album();
  }
  std::function<void()> on_refresh_player_panel;
  void refresh_player_panel() override {
    if (on_refresh_player_panel) on_refresh_player_panel();
  }
  std::function<void(std::int32_t, int)> on_wear_item;
  void fishing_event(net::FishingEvent ev, std::int32_t object_id, std::int32_t value) override {
    if (on_fishing_event) on_fishing_event(ev, object_id, value);
  }
  void game_time_changed(int hour, int minute) override {
    if (on_game_time) on_game_time(hour, minute);
  }
  void wear_item(std::int32_t item_key, int slot) override {
    if (on_wear_item) on_wear_item(item_key, slot);
  }
  // X1: (an EFFECT.FOB effect on an avatar: item use, cooking) and (weather).
  std::function<void(int, std::int32_t)> on_avatar_motion;
  std::function<void(int, int)> on_weather;
  void avatar_motion(int motion, std::int32_t object_id) override {
    if (on_avatar_motion) on_avatar_motion(motion, object_id);
  }
  void weather_changed(int type, int value) override {
    if (on_weather) on_weather(type, value);
  }
  // LUI (fl_main/lui_glue.*): the bait / cooking handlers' avatar side, the quest windows of the
  // sub UI and the chat window for system lines.
  std::function<bool(net::CookEvent, std::int32_t, std::int32_t)> on_cook_event;
  std::function<void(std::uint32_t, int, int, int)> on_sub_ui;
  std::function<void(const std::string&)> on_system_line;
  bool cook_event(net::CookEvent ev, std::int32_t object_id, std::int32_t value) override {
    return on_cook_event ? on_cook_event(ev, object_id, value) : false;
  }

  // Headless front-end actions (what the screens do; also used by `front` in scenarios).
  // Map Select click on `slot` (0..10) + Ready.
  bool click_server_slot(int slot, std::string& error);
  // CharCreate OK (CharCreateReq, limiter slot 1).
  bool create_character(int avatar, const std::string& name, std::string& error);
  // CharSelect Enter: select the slot whose name matches, then CharSelectReq.
  bool select_character(const std::string& name, std::string& error);
  // W4: `front fish ...` (the fishing requests the avatar FSM sends, until G3/G4).
  bool fishing_action(const std::vector<std::string>& words, std::string& error);
  // L2: `front quest ...` (what the quest NPC, the quest list and Quest.mpd's buttons do).
  bool quest_action(const std::vector<std::string>& words, std::string& error);
  // L4: `front tmt ...` (what the FlCTournament* panels send) and the /client/tmt view
  // (fl_main/client_session_tmt.cpp).
  bool tmt_action(const std::vector<std::string>& words, std::string& error);
  nlohmann::json tmt_state_json() const;

 private:
  FLApp& app_;
  MainGameHud* main_game_hud_ = nullptr;
  const assets::Vfs* vfs_;
  const data::GameData* data_;
  std::unique_ptr<world::WorldService> world_;
  net::NetClient net_;
  net::GameGlobals g_;
  net::OtherAvatars others_;  // L6: FLOtherAvatar state (presence_handlers.*)
  net::AquaGlobals aqua_;  // L1a: aquarium handler state
  std::map<std::string, std::uint64_t, std::less<>> seen_;  // message name -> count
  std::unique_ptr<std::ofstream> frame_log_;  // G4a: <profile>/frames.log (every message, in order)
  std::uint64_t frame_seq_ = 0;

 public:
  // G4a: write every message the client sends or receives to `path`, one line each, in the
  // fc_worldd frames.log style ("#<seq> C->S|S->C 0x<op> <Name> len=<n> | <hex>"), so a run can be
  // compared with the original client's O1 frame logs.
  void set_frame_log(const std::filesystem::path& path);

 private:
  // FLShop for the avatar, kept for the shop phases (W3/G5).
  std::optional<data::ShopFile> shop_file_;
  std::optional<data::ShopLists> shop_lists_;
  std::string last_system_text_;  // LUI: de-duplicates system_chat + chat_line of one line
};

}  // namespace fc
