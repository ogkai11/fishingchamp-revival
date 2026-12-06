// UiRoot: FL2DUI, the owner of the UI (FL2DUI.CPP; object).
//
//   create: fonts (Arial 15/600), the common manager
//                 common.mpd and the background manager
//   pages 5 slots, load (path, slot), release.
//                 Slot use: 0 backgrounds, 1 CharCreate/popups/Shop, 2 common, 3 the state's
//                 main screen, 4 GameInUISub/Quest.
//   Broadcast: the common manager, the state manager
//                 the sub UI - each switches on msg.
//   state UI, replaced per state (server, character, ...)
//   input: the common manager first, then (unless a modal box is up) the
//                 state manager
//   render: the state manager's pages, then the common manager's on top. The
//                 background manager draws first (its pages are behind everything).
//   UI states (7 states, current, previous).
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "fl_2dui/managers/managers.h"
#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/text_renderer.h"
#include "fl_2dui/ui_renderer.h"

namespace fc::assets {
class Vfs;
}
namespace fc::render {
class FfpDevice;
}
namespace fc::data {
struct GameData;
}

namespace fc::ui {

class FrontGame;

class UiRoot {
 public:
  static constexpr int kPageSlots = 5;

  struct Config {
    const assets::Vfs* vfs = nullptr;
    render::FfpDevice* device = nullptr;  // null: no drawing (tests of the logic only)
    const data::GameData* data = nullptr; // FL_DATA tables (A2): GAMEINMESSAGE, STRINGDATA
    int screen_w = 1024, screen_h = 768;
  };

  // Globals the exit prompt shares with FLApp (fl_main/fl_app.h ExitPromptGlobals). Bound by
  // main.cpp; without a binding UiRoot uses its own copies.
  struct ExitPromptRefs {
    int* box_mode_db56c0 = nullptr;
    int* pos_db5668 = nullptr;  // 2 ints
    int* pos_db54e0 = nullptr;
    int* pos_db54c8 = nullptr;
    int* popup_db5694 = nullptr;  // a common popup is up (one F4 / Escape is swallowed)
  };

  UiRoot();
  ~UiRoot();
  UiRoot(const UiRoot&) = delete;
  UiRoot& operator=(const UiRoot&) = delete;

  // Loads common.mpd; false + error when the game data is missing.
  bool create(const Config& cfg, std::string& error);
  bool created() const { return created_; }

  // --- page slots
  Page* load_page(std::string_view file, int slot, std::string& error);
  void release_page(int slot);
  Page* page(int slot) const;

  // --- managers
  CommonControl& common() { return *common_; }
  BgControl& bg() { return *bg_; }
  UiManager* state_ui() const { return state_ui_.get(); }
  // Replaces the state UI manager and runs its Init.
  bool set_state_ui(std::unique_ptr<UiManager> m, std::string& error);
  void clear_state_ui();
  // The sub UI (FLGameInSubControl: GameInUISub.mpd / Quest.mpd
  // in page slot 4), created with the in-game UI. Broadcast, update, render and input reach it
  // after the state manager. Init is NOT run here (it loads its page on demand).
  void set_sub_ui(std::unique_ptr<UiManager> m);
  UiManager* sub_ui() const { return sub_ui_.get(); }

  // --- message bus
  void broadcast(std::uint32_t msg, int a, int b, int c);

  // --- the UI state machine (current, previous; the switch is
  //     deferred like and happens in the next update, G2). 2 = Map Select
  //     4 = character select/create, 7 = the in-game UI (G3; a placeholder line here).
  void request_ui_state(int s);
  int ui_state() const { return ui_state_; }
  // UI state 7's begin (new FLGameInControl, Init). Set by the HUD
  // (fl_main/hud_context): without it UI state 7 has no state UI.
  std::function<std::unique_ptr<UiManager>()> game_in_factory;
  // UI state 5's begin (new FLAquaControl, Init). Set by the
  // aquarium host (fl_main/procs/aquarium_proc_host, L1c): without it UI state 5 has no state UI.
  std::function<std::unique_ptr<UiManager>()> aqua_factory;
  // Message-box hooks of later phases (L1c aquarium): the text of a box whose GAMEINMESSAGE
  // token the original formats with live data (0x4D, 1000, 0x3E9; true = `out` set),
  // and the OK of the two-button box for texts the common handler does not know
  // 99, 0x65, 0x66, 0x67, 1000, 0x3E9; true = handled, the box closes.
  std::function<bool(int text_id, std::string& out_cp949)> box_text_hook;
  std::function<bool(int text_id)> box_ok_hook;
  // L9: what the options page (FLCSoundOption 0x2088100, fl_2dui/panels/options_panel.*) reads
  // and writes (set by main.cpp; unset hooks read 0 and write nothing).
  struct OptionsHooks {
    std::function<int()> stream_volume;                // (FLSoundMgr), centibels
    std::function<int()> effect_volume;
    std::function<void(int stream_cb, int effect_cb)> set_volumes;  // save + apply
    std::function<int()> map_option;                   // (registry MapOption)
    std::function<void(int)> set_map_option;
    std::function<int()> reel_scheme;
    std::function<void(int)> set_reel_scheme;
  };
  OptionsHooks options;
  // (UI state 7's end) when the MainGame proc is released: the state UI goes and
  // the next request of UI state `s` is honoured again.
  void end_ui_state(int s);
  // The game behind the front-screen panels (fl_main/front_screens, G2). May be null.
  void set_game(FrontGame* g) { game_ = g; }
  FrontGame* game() const { return game_; }
  // The character manager when it is the state UI (UI state 4), else null.
  CharacterControl* character_ui() const;
  // FL_DATA tables (TXTDATA lists for the grade names, G2). May be null.
  const data::GameData* data() const { return cfg_.data; }

  // --- per frame
  void update(float dt);
  void render(UiRenderer& r);
  void render();  // with the internal renderer (needs a device)
  // The same split in two (render order: background page, then the
  // proc's 3D drawing, then the UI): background manager / everything else.
  void render_background();
  void render_foreground();
  // Placeholder text drawn in UI state 7 until G3 builds the in-game UI (empty = none); only
  // while no state UI is installed (G5UI's in-game item panels install one).
  std::string placeholder_text;

  // --- input (order). True when the UI consumed it.
  bool input(const UiInput& in);
  // Feeds window-level state once per frame: cursor + left/right button edges + key-down
  // messages + typed text (what main.cpp has from engine/platform/input).
  void feed_frame_input(Point cursor, bool left_down, bool right_down);
  void set_cursor(Point p) { cursor_ = p; }
  Point cursor() const { return cursor_; }

  // --- debug / scenario
  // `ui show <Screen>`: MapSelect, CharCreate, CharSelect, or any Models\Menu file name.
  bool show_screen(std::string_view screen, std::string& error);
  // A control by name ("Ready"), class name ("FlCServerFrame") or "Class/id" path
  // ("FlCServerFrame/11"), searched in the drawn pages top-down.
  Control* find_control(std::string_view name) const;
  std::vector<Page*> drawn_pages() const;  // bottom to top

  struct EventRecord {
    std::string page, control;
    std::uint32_t control_id = 0;
    std::uint32_t event = 0;
  };
  const std::vector<EventRecord>& events() const { return events_; }

  // --- services for managers and panels
  const assets::Vfs& vfs() const { return *cfg_.vfs; }
  Point screen() const { return {cfg_.screen_w, cfg_.screen_h}; }
  UiServices services();
  FontCache* fonts() { return fonts_.get(); }
  void bind_exit_prompt(const ExitPromptRefs& refs);
  int& box_mode() { return *exit_.box_mode_db56c0; }
  int& popup_up() { return *exit_.popup_db5694; }
  Point exit_pos(std::uint32_t msg) const;
  void set_exit_pos(std::uint32_t msg, Point p);
  // GAMEINMESSAGE token `id` exactly as the original keeps it (with its CR; the message box
  // text) and STRINGDATA entry `id` (LETxtData), both
  // from FL_DATA (A2). Empty when the id is out of range or no data is loaded.
  std::string_view gamein_raw(int id) const;
  std::string_view string_text(int id) const;

  // Hooks to the app (set by main.cpp): log lines and FLApp::SetState requests.
  std::function<void(const std::string&)> log;
  std::function<void(int)> request_state;
  // LogoutReq + on both connections (the quit box, case 0x37).
  std::function<void()> logout;
  void logf(const std::string& s) { if (log) log(s); }

 private:
  Config cfg_;
  bool created_ = false;
  std::unique_ptr<FontCache> fonts_;
  std::unique_ptr<UiRenderer> renderer_;
  std::unique_ptr<Page> pages_[kPageSlots];
  std::unique_ptr<CommonControl> common_;
  std::unique_ptr<UiManager> state_ui_;
  std::unique_ptr<UiManager> sub_ui_;
  std::unique_ptr<BgControl> bg_;
  Point cursor_{-1, -1};
  bool left_down_ = false, right_down_ = false;
  std::vector<EventRecord> events_;
  ExitPromptRefs exit_;
  FrontGame* game_ = nullptr;
  int ui_state_ = 0;
  int ui_state_prev_ = 0;
  int ui_state_pending_ = 0;  // (+8 of the state slot)
  void switch_ui_state(int s);
  int own_box_mode_ = 0;
  int own_popup_up_ = 0;
  int own_pos_[3][2] = {{0, 0}, {0, 0}, {0, 0}};
};

}  // namespace fc::ui
