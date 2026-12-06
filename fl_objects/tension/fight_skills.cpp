#include "fl_objects/tension/fight_skills.h"

#include <format>

#include "fl_objects/fishing/orig_math.h"
#include "fl_objects/tension/tension_system.h"

namespace fc::tension {
namespace {

using fishing::Ev;
using fishing::orig::ftol;
using fishing::orig::mul_rand_div32768;
namespace X = skill_fx;

// `value` = arrow at that moment (the digits of
// read it).
void effect(SkillContext& c, int id, float value = 0.0f) {
  if (c.ev) c.ev->push(Ev::kAnnounce, id, 0, value);
}
void effect_stop(SkillContext& c, int id) {
  if (c.ev) c.ev->push(Ev::kAnnounceStop, id);
}
void sound(SkillContext& c, int id) {  // on the fight bank (MainGame)
  if (c.ev) c.ev->push(Ev::kFightSound, id, 0);
}
void sound_stop(SkillContext& c, int id) {
  if (c.ev) c.ev->push(Ev::kFightSoundStop, id);
}
void log(SkillContext& c, std::string s) {
  if (c.ev) c.ev->push(Ev::kLog, 0, 0, 0.0f, std::move(s));
}

}  // namespace

int FightSkills::critical(TensionSystem& sys, int tier, int focus_power, SkillContext& ctx) {
  Record r;
  r.type = tier;
  int damage = -1;
  if (tier >= 0 && tier <= 3) {
    effect_stop(ctx, 0);
    sys.start_round(0, ctx.ev);
    // ftol(focus power * (2 * (tier + 1) + tier))
    damage = ftol(static_cast<double>(focus_power) * static_cast<double>(2 * (tier + 1) + tier));
    const float dmg = static_cast<float>(damage);
    if (ctx.fish) ctx.fish->distance = ctx.fish->distance - dmg;
    sys.arrow.score_ += dmg;
    sys.arrow.total_gain_ += dmg;
    sys.arrow.last_gain_ = dmg;
    if (damage >= 1000) {
      effect(ctx, X::kDigit1000, sys.arrow.last_gain_);
      effect(ctx, X::kDigit0100, sys.arrow.last_gain_);
      effect(ctx, X::kDigit0010, sys.arrow.last_gain_);
      effect(ctx, X::kDigit0001, sys.arrow.last_gain_);
    } else {
      effect(ctx, X::kDigit100, sys.arrow.last_gain_);
      effect(ctx, X::kDigit010, sys.arrow.last_gain_);
      effect(ctx, X::kDigit001, sys.arrow.last_gain_);
    }
    sys.arrow.last_gain_ = 0.0f;
    r.duration = 1.0f;
  }
  if (tier == 3) {
    effect(ctx, X::kUserSkill);  // 0x21
    sys.face.visible = 0;
  } else {
    sys.face.set_mood(tier, 1);
  }
  sys.face.unlock(1);
  crit_.push_back(r);
  ++criticals_done;
  last_tier = tier;
  last_damage = damage;
  log(ctx, std::format("FLTensionSystem: critical tier {} damage {} (focus power {}), distance {:.1f}",
                       tier, damage, focus_power, ctx.fish ? ctx.fish->distance : 0.0f));
  return damage;
}

int FightSkills::fish_skill(TensionSystem& sys, int a, int b, bool boss, SkillContext& ctx) {
  int type = a;
  if (!boss) {
    type = b;
    if (a != 0 && ctx.rng) type = ((ctx.rng->rand() % 123456789) / 1000) % 3;
  }
  Record r;
  r.type = type;
  effect_stop(ctx, 0);
  sys.start_round(0, ctx.ev);
  bool known = true;
  switch (type) {
    case 0: {  // flee
      const int n = mul_rand_div32768(ctx.rng ? ctx.rng->rand() : 0, 6) + 5;
      r.duration = static_cast<float>(n);
      sys.arrow.visible_ = 0;
      sys.face.visible = 0;
      effect(ctx, X::kFleeClosed);
      effect(ctx, X::kFleeBall);
      sound(ctx, X::kSoundFlee);
      break;
    }
    case 1: {  // recover
      r.duration = 5.0f;
      const int n = mul_rand_div32768(ctx.rng ? ctx.rng->rand() : 0, 11) + 10;
      recover_ = static_cast<float>(n) * 0.01f;
      recover_ = static_cast<float>(n) * 0.01f / r.duration;
      effect(ctx, X::kRecover);
      recover_step_ = 1;
      sound(ctx, X::kSoundRecover);
      break;
    }
    case 2: {  // resist
      const int n = mul_rand_div32768(ctx.rng ? ctx.rng->rand() : 0, 7) + 4;
      r.duration = static_cast<float>(n);
      input_on_ = 0;
      if (ctx.turn_a) *ctx.turn_a = 0;
      if (ctx.turn_b) *ctx.turn_b = 0;
      effect(ctx, X::kResist);
      effect(ctx, sys.arrow.side_ != 0 ? X::kResistRight : X::kResistLeft);
      sound(ctx, X::kSoundResist);
      break;
    }
    default:
      known = false;  // no duration, no effect
      break;
  }
  (void)known;
  sys.face.set_mood(type, 0);  // mood type + 4
  skill_.push_back(r);
  ++skills_done;
  last_skill = type;
  log(ctx, std::format("FLTensionSystem: fish skill {} ({}) for {:.0f} s", type,
                       type == 0 ? "flee" : type == 1 ? "recover" : type == 2 ? "resist" : "?", r.duration));
  return type;
}

void FightSkills::animate(TensionSystem& sys, float dt, SkillContext& ctx) {
  // the critical records.
  for (auto it = crit_.begin(); it != crit_.end();) {
    face_crit_type = it->type;
    it->elapsed = dt + it->elapsed;
    if (it->elapsed < it->duration) {
      ++it;
      continue;
    }
    it = crit_.erase(it);
    if (crit_.empty() && ctx.ev) ctx.ev->push(Ev::kUi, X::kUiCriticalFlag, 0);
  }
  // the fish skill records.
  for (auto it = skill_.begin(); it != skill_.end();) {
    face_skill_type = it->type;
    it->elapsed = dt + it->elapsed;
    if (it->elapsed < it->duration) {
      if (it->type == 0) {
        if (it->duration <= it->elapsed + 0.4f) {
          if (flee_cue_ == 0) {
            effect_stop(ctx, X::kFleeClosed);
            effect(ctx, X::kFleeOpen);
            effect(ctx, X::kFleeBall);
            sound(ctx, X::kSoundFleeEnd);
          }
          flee_cue_ = 1;
        }
      } else if (it->type == 1 && static_cast<float>(recover_step_) <= it->elapsed && ctx.fish) {
        float d = ctx.fish->distance + ctx.fish->distance0 * recover_;
        if (ctx.fish->distance0 < d) d = ctx.fish->distance0;
        ctx.fish->distance = d;
        ++recover_step_;
      }
      ++it;
      continue;
    }
    switch (it->type) {
      case 0:
        flee_cue_ = 0;
        sys.arrow.visible_ = 1;
        sys.face.visible = 1;
        sound_stop(ctx, X::kSoundFlee);
        break;
      case 1:
        effect_stop(ctx, X::kRecover);
        recover_ = 0;
        recover_step_ = 0;
        sound_stop(ctx, X::kSoundRecover);
        break;
      case 2:
        input_on_ = 1;
        effect_stop(ctx, X::kResistRight);
        effect_stop(ctx, X::kResistLeft);
        sound_stop(ctx, X::kSoundResist);
        break;
      default:
        break;
    }
    it = skill_.erase(it);
    if (skill_.empty()) {
      if (ctx.ev) ctx.ev->push(Ev::kUi, X::kUiFishSkillFlag, 0);
      sys.face.unlock(1);
      log(ctx, "FLTensionSystem: fish skill over");
    }
  }
}

void FightSkills::reset() {
  crit_.clear();
  skill_.clear();
  flee_cue_ = 0;
  recover_ = 0;
  recover_step_ = 0;
  input_on_ = 1;
}

}  // namespace fc::tension
