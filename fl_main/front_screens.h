// The front screens (phase G2): what ties the real screens to the client session.
//
// FrontScreens is
//   * the game behind the FL_2DUI panels (ui::FrontGame): Map Select clicks, character select,
//     zones, create/delete/select requests, the CharChoice preview;
//   * the FrontEnd of the procs: login connect, state and UI-state requests, the clear colour,
//     the background page;
//   * the proc factory: GameStart (intro pictures), ServerChoice (Map Select UI), CharChoice
//     (preview avatars + character UI) and the state-7 placeholder until G3.
// Without a UI (--no-ui, no game data) it falls back to the W2 headless procs of ClientSession,
// so the G1/W2 scenarios keep their behaviour.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "engine/render/model.h"
#include "fl_2dui/front_game.h"
#include "fl_main/front_end.h"
#include "fl_main/procs/proc.h"

namespace fc::assets {
class Vfs;
}
namespace fc::data {
struct GameData;
}
namespace fc::objects {
class AvatarModelMng;
}
namespace fc::ui {
class UiRoot;
}

namespace fc {

class ClientSession;
class CharChoiceProc;
class FLApp;

class FrontScreens final : public ui::FrontGame, public FrontEnd {
 public:
  // `ui` (null or not created: headless), `device`, `vfs`, `data` may be null.
  FrontScreens(FLApp& app, ClientSession& session, ui::UiRoot* ui, render::FfpDevice* device,
               const assets::Vfs* vfs, const data::GameData* data);
  ~FrontScreens() override;
  FrontScreens(const FrontScreens&) = delete;
  FrontScreens& operator=(const FrontScreens&) = delete;

  // True when the screens are drawn (a UI exists).
  bool visual() const;
  // FLApp::set_proc_factory target.
  std::unique_ptr<Proc> make_proc(int state);
  // The clear colour of this frame (FLApp).
  std::uint32_t clear_color() const { return clear_argb_; }
  // the proc's drawing (between the background page and the UI).
  void render_proc(render::FfpDevice& device);

  // ---- FrontEnd
  bool connect_login() override;
  void request_state(int state) override;
  void ui_broadcast(std::uint32_t msg, int a, int b, int c) override;
  void request_ui_state(int state) override;
  void set_background_color(std::uint32_t argb) override { clear_argb_ = argb; }
  void release_background() override;

  // ---- ui::FrontGame
  void ui_sound(int id) override;  // FLApp::sound() (S1)
  bool map_select_click(int slot) override;
  void map_select_reconnect() override;
  ui::FrontCharView char_slot(int index) const override;
  bool character_enabled(int avatar) const override;
  int selected_char() const override;
  void select_char(int index) override;
  void request_zone_list() override;
  ui::FrontZoneView zone(int k) const override;
  int zone_count() const override;
  int zone_id() const override;
  void set_zone_id(int id) override;
  int selected_server_slot() const override;
  int channel_load_a() const override;
  int channel_load_b() const override;
  void enter_game() override;
  void enter_aquarium() override;
  void delete_selected_char() override;
  void check_out() override;
  int app_state() const override;
  void leave_to_map_select() override;   // FIX2: game part
  void leave_to_aquarium() override;     // FIX2: game part
  void leave_to_char_select() override;  // FIX2: game part
  ui::FrontRepairView repair_view() const override;  // FIX2: inputs
  void send_repair() override;
  void create_character(const std::string& name_cp949, int avatar) override;
  // LUI: the Kinyo / Sena cash unlock (docs/cash_shop_rules.md §5, FlCCharKinyoFrame).
  bool avatar_unlocked(int avatar) const override;
  void unlock_start(int avatar) override;
  std::int64_t unlock_cash() const override;
  void unlock_buy(const std::string& name_cp949) override;
  void unlock_charge() override;
  void preview_select(int avatar) override;
  int preview_selected() const override;
  void preview_rotation(int mode) override;
  void preview_mode(int mode) override;

  // The CharChoice proc when state 4 is active, else null.
  CharChoiceProc* char_choice() const;
  // The avatar model manager, initialised on first use.
  objects::AvatarModelMng* models();
  // G3: builds the state-7 proc (fl_main/main_game.*); without it state 7 shows the G2
  // placeholder line.
  std::function<std::unique_ptr<Proc>()> main_game_factory;
  // L1c: builds the state-5 proc (fl_main/procs/aquarium_proc_host.*); without it the W2/L1b
  // headless AquariumProc runs (no screens).
  std::function<std::unique_ptr<Proc>()> aquarium_factory;

 private:
  void send_char_select();  // with the selected slot's name

  FLApp& app_;
  ClientSession& session_;
  ui::UiRoot* ui_;
  render::FfpDevice* device_;
  const assets::Vfs* vfs_;
  const data::GameData* data_;
  // White until GameStart's (ASSUMPTION A-G2-05; the original's initial value of
  // FLApp was not traced).
  std::uint32_t clear_argb_ = 0xFFFFFFFFu;
  std::unique_ptr<render::TextureCache> textures_;
  std::unique_ptr<objects::AvatarModelMng> models_;
  bool models_tried_ = false;
  int unlock_avatar_ = 3;  // LUI: the avatar the Kinyo frame buys (3 Kinyo, 4 Sena)
};

}  // namespace fc
