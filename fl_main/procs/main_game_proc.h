// State 7 procedure: the zone (phase G3). FL_MAIN\Procedure\FLMainGameProc.cpp.
//
// ctor (0x60F0 bytes), +4 Init, +8 Render
// Release Update mouse messages; the per-frame
// input is called by the state update before Update.
//
// Init: camera, sun (SUN.INF), the avatar model
// manager, LoadMap(ChannelList row 0 map index), the player object
// (FLMyAvatar at the ZoneJoinReply spawn point, terrain height added), the fishing
// core (GCORE, the tension init), UI state 7 (the HUD), the sky for the
// clock. A failure requests state 8, like the original.
// Mouse (messages from the window procedure that the UI did not take): every
// message first re-picks what is under the cursor (chairs: the PickedChair marker on the chair,
// cursor 1; nothing: cursor 0), then 1 move (right-drag turns the camera 0.00437 rad/px),
// 2 wheel (zoom), 3 left down (pick), 4 left up
// the fishing core's click, 6/7 right button down/up.
// Update: world (NPC clips, sky), the avatars (FSM, then animate).
// Render: the R3 world frame with the avatar drawn after the objects and before the
// water, the chair marker with it.
// HUD (phase HUD, fl_main/procs/main_game_hud.h): Init opens the in-game UI, the
// per-frame input runs its hot keys, Release closes it.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "fl_main/procs/main_game_hud.h"
#include "fl_main/procs/proc.h"

namespace fc {
class FLApp;
class ClientSession;
namespace assets {
class Vfs;
}
namespace data {
struct GameData;
}
namespace objects {
class AvatarModelMng;
}
namespace platform {
class Input;
}
namespace render {
class FfpDevice;
}
namespace ui {
class UiRoot;
}
namespace net {
enum class FishingEvent;
enum class CookEvent;
}

// What the MainGame proc uses from the app (fl_main/main_game.* fills it).
struct MainGameEnv {
  FLApp* app = nullptr;
  ClientSession* session = nullptr;
  ui::UiRoot* ui = nullptr;                // null: no UI (messages are logged by FLApp)
  render::FfpDevice* device = nullptr;     // null: no drawing (the logic still runs)
  const assets::Vfs* vfs = nullptr;
  const data::GameData* data = nullptr;
  objects::AvatarModelMng* models = nullptr;
  platform::Input* input = nullptr;
  MainGameHud* hud = nullptr;              // phase HUD (null until it lands)
  std::uint32_t seed = 1;
  int reel_scheme = 0;  // (Q1: --reel; A-Q1-01)
};

class MainGameProc final : public Proc {
 public:
  // Without the G3 environment (headless runs, --no-ui): the G1 skeleton with the HUD hooks only
  // (phase HUD's ClientSession::make_proc(7)).
  explicit MainGameProc(MainGameHud* hud = nullptr);
  explicit MainGameProc(const MainGameEnv& env);
  ~MainGameProc() override;

  const char* name() const override { return "MainGameProc"; }
  bool init() override;
  void update(float dt) override;
  void release() override;
  void render(render::FfpDevice& device) override;
  void mouse_message(int type, int x, int y, int z) override;

  // called by the state update before Update(dt): hotkeys (Ctrl: stand up while
  // seated, walk/run while standing), the HUD hot keys.
  void per_frame();

  // ---- the handlers' side (ClientApp hooks, fl_main/main_game.cpp)
  void fishing_event(net::FishingEvent ev, std::int32_t object_id, std::int32_t value);
  void game_time_changed(int hour, int minute);  // in state 7
  void wear_item(std::int32_t item_key, int slot);  // on the local avatar
  // LUI: the bait / cooking handlers (ClientApp::cook_event) and the collecting gauge's count.
  bool cook_event(net::CookEvent ev, std::int32_t object_id, std::int32_t value);
  void bait_progress(int& done, int& total) const;
  // The STAND UP button / Ctrl while seated: RiseChairReq.
  void stand_up();
  // X1 (fl_sfx/world_effects.h): (an EFFECT.FOB row on avatar `object_id`; the
  // screen-space rows are G4b's), (weather: snow), and the `front fx ...` commands.
  void play_effect(int row, std::int32_t object_id);
  void weather_changed(int type, int value);
  bool fx_command(std::string_view args, std::string& error);

  // ---- probes
  bool ready() const;
  int fsm_state() const;
  bool seated() const;
  bool busy() const;
  bool cooking_area() const;     // avatar (LUI: the keep-net cooking gate)
  bool tension_on() const;
  bool fighting() const;         // FSM == S6
  // The minimap marker (HUD): position and heading (the avatar matrix's turn about Y).
  bool pose(float& x, float& z, float& yaw) const;
  // A screen position whose click picks chair `seat` (near its projected bounding-sphere centre)
  // and that `covered` (the UI takes clicks there) does not reject; nullopt when there is none.
  std::optional<std::pair<int, int>> chair_screen_pos(int seat, const std::function<bool(int, int)>& covered = {}) const;
  // LUI: like chair_screen_pos for the `pick` targets (1000 quest NPC, 1001 repair NPC, 1002 bait
  // spot, 1100 + k cooking tile k): a pixel whose ray the MainGame picks resolve to that object.
  std::optional<std::pair<int, int>> lui_screen_pos(int target, const std::function<bool(int, int)>& covered = {}) const;
  std::string avatar_json() const;  // "/avatar" view for `expect world`
  // G4b debug path (`front fish core ...`, until G4a's cork model and cast point): "cast" sets the
  // cast point 5 units in front of the seated avatar and clicks; "hook" makes the strike detector
  // hook the next bite (result 2); "scheme <0|1>" sets.
  bool debug_fishing(const std::vector<std::string>& args, std::string& error);
  // L9: changed by the options page (the fishing core reads it from now on).
  void set_reel_scheme(int scheme);
  int map_index() const;

  struct Impl;

 private:
  std::unique_ptr<Impl> d_;
};

}  // namespace fc
