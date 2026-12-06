// FLTensionSystem: the fight HUD/logic container (MainGame object, avatar).
//
// Init, Enable, Visible, Generate
// Animate, FightingReset, round triggers
// with the table (decoded: rows 0 and 1 only, fishing_tables.h).
// Sub-objects (offsets inside the system): Status, Bar, Arrow
// FishFace, Round, Combo.
// The two timed-effect lists: the user's critical hit and
// the fish's skill (FIX6, fight_skills.h); Animate runs them after the round triggers.
#pragma once

#include "engine/core/msvc_rand.h"
#include "fl_data/fighting_data.h"
#include "fl_objects/fishing/fishing_events.h"
#include "fl_objects/tension/fight_skills.h"
#include "fl_objects/tension/fight_table.h"
#include "fl_objects/tension/tension_arrow.h"
#include "fl_objects/tension/tension_hud.h"

namespace fc::tension {

class TensionSystem {
 public:
  // (logic part: the arrow's FIGHTINGDATA).
  void init(const data::FightingData& fd) { arrow.init(fd); }
  void enable(bool on, const FishFightColumns& fish, MsvcRand& rng);
  void set_visible(bool on);
  // (with Generate). Returns false when not generated (disabled).
  bool animate(float dt, const FishFightColumns& fish, ArrowContext& ctx);
  // Also resets the MainGame reel vector to (0, 120) and sets avatar
  // (the caller applies those two: see FishingCore::fighting_reset()).
  void fighting_reset();
  void start_round(int round, fishing::Events* ev);

  bool enabled() const { return enabled_ != 0; }
  bool visible() const { return visible_ != 0; }

  FightTable table;   // arrow (system), built by StrikeFishReply
  TensionArrow arrow;
  StatusHud status;
  BarHud bar;
  FishFaceHud face;
  RoundHud round;
  ComboHud combo;
  FightSkills skills;

  int enabled_ = 0;
  int visible_ = 0;
  int triggers_on_ = 0;
  int trigger_round_ = 0;
  float trigger_t_ = 0;
  int fired_[4] = {0, 0, 0, 0};

 private:
  void triggers_done();
};

}  // namespace fc::tension
