// The fight in the zone (phase G4b): GCORE's fishing core from S6 on, wired to the screen, the
// sound and the in-game UI. MainGameProc owns one MainGameFight and calls it at four points:
//
//   fill_input()   before FishingCore::update (after the proc read the "pressed" keys and copied
//                  the player's stats, MainGameProc::Impl::sync_core_inputs): W / UP into
//                  FlCFightingContol, and the tension snapshot = the input of the system's
//                  Generate
//   after_update() after it: the system's Animate side (round knob, sparks), a new pull pattern
//                  the fight HP back into the player
//                  info, the fight panels' context
//   on_event() each fishing event: sounds
//                  effects (SpriteEffects), the S / '1' keys of the fight
//                  the guide object's hint fields and the FLFish state
//   panel_message() the panels the fishing code looks up by address
//                  close, at ThrowCorkReply and StrikeFishReply
//                  gauges (boss lane)
//   render() MainGame render after the world: the tension HUD, then
//                  the effects of the effect list
// It also installs GameInControl message hooks for the fight panels (cases 0x2082134,
// 0x2082151, 0x2082155, 0x2082150) and the cork window frame (0x2082130 -> at
// 64), and is the FightPanelContext of FlCFightingContol / FlCFightingCombo
// (fl_2dui/fight/fight_panels.h).
#pragma once

#include <cstdint>
#include <functional>
#include <set>
#include <string>

#include <nlohmann/json.hpp>

#include "fl_2dui/fight/fight_panels.h"
#include "fl_2dui/fight/sprite_effects.h"
#include "fl_2dui/fight/tension_view.h"
#include "fl_main/procs/main_game_proc.h"

namespace fc::fishing {
class FishingCore;
struct FrameInput;
struct Event;
struct Events;
}  // namespace fc::fishing

namespace fc {

class MainGameFight final : public ui::fight::FightPanelContext {
 public:
  MainGameFight(const MainGameEnv& env, fishing::FishingCore& core);
  ~MainGameFight() override;

  void fill_input(fishing::FrameInput& in);
  void after_update(float dt);
  // True when the event is fully handled here (the proc's own switch then skips it).
  bool on_event(const fishing::Event& e);
  // A UI id: a panel the original looks up by address (see above).
  void panel_message(int address, int value);
  void render(render::FfpDevice& dev);
  // A STAND UP / Ctrl during S6: the give-up (avatar).
  bool give_up();
  nlohmann::json json() const;  // "/avatar/fight/..." probes
  // G4c: (the cork window frame was dropped at (x, y)): MainGame moves
  // FLCorkWindow's 3D view.
  void set_cork_moved(std::function<void(int, int)> f) { cork_moved_ = std::move(f); }

  // ---- FightPanelContext
  float fish_distance() const override;
  float fish_distance0() const override;
  float line_hp() const override;
  float line_hp_max() const override;
  int level() const override;
  int stat(int i) const override;
  int char_type() const override;
  int arrow_side() const override;
  float arrow_x() const override;
  float arrow_y() const override;
  float pattern_progress() const override;
  bool fish_is_boss() const override;
  const data::FightingData& fighting() const override;
  int control_scheme() const override;
  void set_extra_gain(float v) override;
  void set_reply_keyboard(double v) override;
  void set_reply_mouse(double v) override;
  void line_break() override;
  void fish_skill() override;
  int critical(int tier) override;
  void combo(int count) override;
  void effect(int id) override;
  void fight_sound(int id, bool loop) override;
  void fight_sound_stop(int id) override;
  int space_done() const override;
  void set_space_hint(int on) override;
  void set_space_done(int on) override;
  void log(const std::string& line) override;

 private:
  void install_hooks();             // the GameInControl message hooks + panel contexts
  ui::fight::FightingControlPanel* control() const;
  ui::fight::FightingComboPanel* combo_panel() const;
  void sound(int id, bool loop);    // Play on a playing buffer is a no-op
  // The events of a call made from the UI tick (the critical, the fish skill): handled at once.
  void run_now(const fishing::Events& ev);
  void play_effect(int id, int value);
  ui::fight::CorkWindowFramePanel* cork_frame() const;

  MainGameEnv env_;
  fishing::FishingCore& core_;
  ui::fight::TensionView view_;
  ui::fight::SpriteEffects effects_;
  bool view_ok_ = false;
  void* hooked_ = nullptr;          // the GameInControl the hooks are installed on
  int space_before_ = 0;
  int arrow_active_before_ = 0;
  bool was_running_ = false;
  std::set<int> loops_, fight_loops_;
  int combos_ = 0, sparks_arrived_ = 0, patterns_ = 0;
  int judged_cool_ = 0, judged_good_ = 0, judged_bad_ = 0;  // FlCFightingCombo results (probes)
  int judged_before_ = 0;
  std::string last_effect_;
  int minimap_closes_ = 0;
  int guide_strike_hint_ = 0;     // guide object (folded setter)
  int guide_strength_hint_ = -1;  // guide object
  int strike_grade_ = -1;
  int fish_state_ = 0;            // FLFish: 0 idle (0x5C4) 1 hooked (0x5D8) 2 lifted (0x5EC)
  std::function<void(int, int)> cork_moved_;
};

}  // namespace fc
