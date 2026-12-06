// The LUI glue (phase LUI): the world-side windows of fl_2dui/panels/{quest,cook,cash}_panels
// bound to the client. It implements ui::lui::LuiBridge over net::GameGlobals and the ported L2 /
// L3 / L5 client code (fl_network/handlers/{quest,cook,cash}_handlers), routes the session's
// hooks (cook_event -> the MainGame proc, the quest sub-UI messages -> FLGameInSubControl, system
// lines -> the HUD chat window), and adds scenario commands and probes:
//
//   front lui quest talk the quest NPC as a click on it does
//   front lui use <slot> a right press on consumables slot <slot>
//   front lui give <slot> <hex key> [count]   a client-side bag-4 record (debug, like front item give)
//   expect world /lui/...           quest (panel, list), cook (gauge, temp item, bait), cash (cash,
//                                   rename, lucky box, stat bars, special), main (the picks)
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "engine/core/msvc_rand.h"
#include "fl_2dui/panels/fish_viewer_panels.h"
#include "fl_2dui/panels/lui_bridge.h"
#include "fl_main/scenario_probes.h"
#include "fl_network/handlers/cook_handlers.h"

namespace fc::ui {
class UiRoot;
}

namespace fc {

class ClientSession;
class HudContext;
class MainGameProc;

class LuiGlue final : public ui::lui::LuiBridge,
                      public ui::fishview::FishViewerHost,  // FIX3: the fish card's reads and actions
                      public scenario::FrontProbe,
                      public scenario::WorldProbe {
 public:
  LuiGlue(ClientSession& session, std::uint32_t seed);
  ~LuiGlue() override;
  LuiGlue(const LuiGlue&) = delete;
  LuiGlue& operator=(const LuiGlue&) = delete;

  // `ui` may be null (no UI). `proc` returns the MainGame proc while state 7 runs. `hud` gives the
  // chat window. `front` / `world` are the next probes of the chains.
  void attach(ui::UiRoot* ui, HudContext* hud, std::function<MainGameProc*()> proc, scenario::FrontProbe* front,
              scenario::WorldProbe* world);

  // ---- LuiBridge
  int quest_available_count() const override;
  std::optional<ui::lui::QuestRowView> quest_available(int row) const override;
  std::optional<ui::lui::QuestRowView> quest_row(int index) const override;
  ui::lui::QuestPanelView quest_panel() const override;
  std::vector<std::string> quest_speech(int quest, int type) const override;
  std::optional<ui::lui::RewardView> quest_reward(int number) const override;
  void quest_pick(int list_row) override;
  void quest_button(int control_id) override;
  void quest_close_all() override;
  bool quest_time_left() const override;
  void bait_progress(int& done, int& total) const override;
  int cook_gauge_tick(float dt) override;
  int cook_gauge_target() const override { return gauge_.target(); }
  bool cook_gauge_active() const override { return gauge_.active(); }
  ui::lui::TempItemView temp_item() const override;
  bool temp_take() override;
  bool temp_discard() override;
  void start_cooking_confirmed() override;
  bool fish_net_press(int slot) override;
  std::int64_t cash() const override;
  std::int64_t gold() const override;
  int cash_zone() const override;
  bool cash_waiting() const override;
  void cash_refresh() override;
  void cash_buy(std::int32_t key, int column) override;
  void cash_charge() override;
  void use_consumable(int slot) override;
  void lucky_box_finish() override;
  void name_check(const std::string& name_cp949) override;
  void change_name(const std::string& name_cp949) override;
  int name_check_status() const override;
  void name_check_reset() override;
  std::string my_name_cp949() const override;
  ui::lui::StatBarView stat_bar(int i) const override;
  void stat_bars_tick(float dt) override;
  bool special_active(int i) const override;
  std::uint32_t special_expiry(int i) const override;
  void log(const std::string& line) override;

  // ---- FishViewerHost (FIX3)
  bool avatar_seated() const override;
  bool avatar_cook_area() const override;
  bool avatar_flag_144() const override;
  bool cook_pending() const override;
  bool catalog_registered(int catalog_no) const override;
  float catalog_length(int catalog_no) const override;
  void register_catalog(int keep_net_slot) override;
  void system_text(int gamein_id) override;

  // ---- HUD quest button
  bool quest_button_hud();

  // ---- probes
  bool act(std::string_view args, std::string& error) override;
  std::optional<nlohmann::json> query(std::string_view json_pointer) override;
  nlohmann::json state_json() const;

 private:
  void cook_frame_start(int kind);
  void system_line(const std::string& cp949);

  ClientSession& session_;
  ui::UiRoot* ui_ = nullptr;
  HudContext* hud_ = nullptr;
  std::function<MainGameProc*()> proc_;
  scenario::FrontProbe* front_next_ = nullptr;
  scenario::WorldProbe* world_next_ = nullptr;
  net::CookingGauge gauge_;
  MsvcRand rng_;
  int gauge_finish_sent_ = 0, cook_frames_ = 0, takes_ = 0, discards_ = 0, uses_ = 0, quest_buttons_ = 0;
  int last_use_slot_ = -1;
  std::string last_system_line_;
  int system_lines_ = 0;
};

}  // namespace fc
