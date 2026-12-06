// The in-game HUD wired into the app (phase HUD): the GameInContext the HUD panels read (over
// ClientSession's GameGlobals and NetClient, FLApp and the keyboard), the MainGame proc's UI hooks
// (state 7 begin / per-frame / end), the ChatNotify handler and a scenario probe
// that adds "/hud/..." to `expect world`.
//
// G3 plugs the local avatar in with set_avatar(); until then the minimap marker sits on the
// spawn point and the avatar is "standing, not busy".
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <nlohmann/json.hpp>

#include "engine/core/msvc_rand.h"
#include "fl_2dui/managers/game_in_context.h"
#include "fl_main/procs/main_game_hud.h"
#include "fl_main/scenario_probes.h"

namespace fc::platform {
class Input;
}
namespace fc::ui {
class UiRoot;
class GameInControl;
}  // namespace fc::ui
namespace fc::data {
struct GameData;
}

namespace fc {

class ClientSession;

// The local avatar's answers the HUD needs (G3 / G4 fill these in).
struct HudAvatarHooks {
  std::function<ui::HudPose()> pose;
  std::function<bool()> busy;
  std::function<bool()> flag_100;
  std::function<bool()> seated;
  std::function<bool()> blocks_minimap;
  std::function<bool(ui::HudAction, int)> action;  // shop, inventory, stand up ... (G3/G5)
  std::function<void(std::int32_t, std::string_view, int)> chat_balloon;
};

class HudContext final : public ui::GameInContext, public MainGameHud, public scenario::WorldProbe {
 public:
  HudContext(ClientSession& session, platform::Input& input, const data::GameData* data, std::uint32_t seed);
  ~HudContext() override;
  HudContext(const HudContext&) = delete;
  HudContext& operator=(const HudContext&) = delete;

  // The UI the HUD lives in (null: no UI, e.g. --no-ui; the hooks then do nothing).
  void set_ui(ui::UiRoot* ui);
  void set_avatar(HudAvatarHooks hooks) { avatar_ = std::move(hooks); }
  // The in-game UI manager while state 7 runs, else null.
  ui::GameInControl* game_in() const;
  // on FlCGameInMyChaInfo: the exp %, bar, level and
  // grade texts again (UpdateExpNotify, LevelUpNotify). No-op outside state 7.
  void refresh_player_panel();

  // ---- MainGameHud
  void begin() override;
  void per_frame() override;
  void end() override;

  // ---- GameInContext
  ui::HudPlayer player() const override;
  ui::HudCatalogEntry catalog_entry(int index) const override;  // L11
  void refresh_album();  // L11: CatalogUpdateReply 1
  int map_index() const override;
  int server_slot() const override;
  int zone_id() const override;
  bool pc_bang() const override;
  void game_time(int& hour, int& minute) const override;
  bool take_game_time_changed() override;
  int quick_slot_count() const override;
  ui::HudItem quick_slot(int slot) const override;
  ui::HudPose player_pose() const override;
  bool avatar_busy() const override;
  bool avatar_flag_100() const override;
  bool avatar_seated() const override;
  bool avatar_blocks_minimap() const override;
  int rand() override { return rng_.rand(); }
  bool send_chat(std::string_view text_cp949, int type) override;
  bool use_item(std::int32_t key, int container, int slot) override;
  void set_chat_typing(bool on) override { typing_ = on; }
  bool chat_typing() const override { return typing_; }
  bool action(ui::HudAction a, int arg) override;
  void chat_balloon(std::int32_t object_id, std::string_view text_cp949, int type) override;
  void log(const std::string& line) override;

  // ---- scenario::WorldProbe: "/hud/..." from the HUD, everything else from the session
  std::optional<nlohmann::json> query(std::string_view json_pointer) override;
  nlohmann::json hud_json() const;

 private:
  ClientSession& session_;
  platform::Input& input_;
  const data::GameData* data_;
  ui::UiRoot* ui_ = nullptr;
  HudAvatarHooks avatar_;
  MsvcRand rng_;
  bool typing_ = false;
  int chat_lines_seen_ = 0;
};

}  // namespace fc
