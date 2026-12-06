// The main game (state 7) wired into the app (phase G3): builds the MainGameProc with what it
// needs, routes the handlers' callbacks (W4 fishing events, the clock, wearing) to the current
// proc, and answers the scenario probes `expect fsm`, `chair <n>` and `expect world /avatar/..`,
// and FLApp's F4 questions (MainGameQueries).
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include "fl_main/app_hooks.h"
#include "fl_main/procs/main_game_proc.h"
#include "fl_main/scenario_probes.h"

namespace fc {

class MainGameHost final : public scenario::FsmProbe,
                           public scenario::ChairProbe,
                           public scenario::WorldProbe,
                           public MainGameQueries {
 public:
  // `env.models` may be null; `models` (if set) is asked for the avatar model manager when a
  // proc is built (FrontScreens initialises it lazily). `fallback` answers the world pointers
  // that are not "/avatar/..." (the session, or a probe that wraps it).
  MainGameHost(const MainGameEnv& env, std::function<objects::AvatarModelMng*()> models,
               scenario::WorldProbe* fallback);
  ~MainGameHost() override;
  MainGameHost(const MainGameHost&) = delete;
  MainGameHost& operator=(const MainGameHost&) = delete;

  // FrontScreens' factory for state 7 (visual runs).
  std::unique_ptr<Proc> make_proc();
  // The MainGame proc while state 7 runs, else null.
  MainGameProc* proc() const;
  void set_hud(MainGameHud* hud) { env_.hud = hud; }
  void set_fallback(scenario::WorldProbe* p) { fallback_ = p; }
  // L9: (the options page's OK): the next MainGame procs and the running one.
  void set_reel_scheme(int scheme);

  // ---- scenario probes
  std::optional<int> local_avatar_state() const override;
  std::optional<scenario::Point> chair_screen_pos(int chair) override;
  std::optional<nlohmann::json> query(std::string_view json_pointer) override;

  // ---- MainGameQueries (FLApp's F4 branch)
  bool local_avatar_busy() const override;
  bool local_avatar_flag_100() const override;
  void system_chat_line(int type) override;

 private:
  MainGameEnv env_;
  std::function<objects::AvatarModelMng*()> models_;
  scenario::WorldProbe* fallback_ = nullptr;
};

}  // namespace fc
