// X1: the scenario command `front fx <verb> ...` (debug triggers of the zone's effects, see
// docs/effects.md), routed to the MainGame proc; every other `front` command goes on to `next`.
#pragma once

#include <string>
#include <string_view>

#include "fl_main/main_game.h"
#include "fl_main/scenario_probes.h"

namespace fc {

class FxFrontProbe final : public scenario::FrontProbe {
 public:
  FxFrontProbe(scenario::FrontProbe* next, MainGameHost& host) : next_(next), host_(host) {}
  void set_next(scenario::FrontProbe* next) { next_ = next; }
  bool act(std::string_view args, std::string& error) override {
    if (args.rfind("fx ", 0) == 0) {
      MainGameProc* p = host_.proc();
      if (!p) {
        error = "fx: the zone (state 7) is not running";
        return false;
      }
      return p->fx_command(args.substr(3), error);
    }
    if (next_) return next_->act(args, error);
    error = "no front end";
    return false;
  }

 private:
  scenario::FrontProbe* next_;
  MainGameHost& host_;
};

}  // namespace fc
