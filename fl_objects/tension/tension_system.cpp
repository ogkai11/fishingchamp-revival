#include "fl_objects/tension/tension_system.h"

#include "fl_objects/fishing/fishing_tables.h"

namespace fc::tension {

namespace T = fishing::tables;

// every part's enable flag, in the original order.
void TensionSystem::enable(bool on, const FishFightColumns& fish, MsvcRand& rng) {
  enabled_ = on ? 1 : 0;
  status.enabled = enabled_;
  bar.enabled = enabled_;
  arrow.enable(on, fish, &table, rng);
  face.enabled = enabled_;
  round.enabled = enabled_;
  combo.enabled = enabled_;
}

void TensionSystem::set_visible(bool on) {
  visible_ = on ? 1 : 0;
  status.visible = visible_;
  bar.visible = visible_;
  arrow.set_visible(on);
  face.visible = visible_;
  round.visible = visible_;
  combo.visible = visible_;
}

void TensionSystem::start_round(int r, fishing::Events* ev) {
  if (trigger_round_ != 0) {
    // (empty) x2, then the face and the round banner are switched off.
    face.trigger(0, ev);
    round.trigger(0);
  }
  triggers_on_ = 1;
  trigger_round_ = r;
  trigger_t_ = 0;
}

void TensionSystem::triggers_done() {
  for (int f : fired_) {
    if (f == 0) return;
  }
  triggers_on_ = 0;
  trigger_t_ = 0;
  for (int& f : fired_) f = 0;
}

// Animate (Generate first).
bool TensionSystem::animate(float dt, const FishFightColumns& fish, ArrowContext& ctx) {
  // Generate: every part must be enabled; the arrow runs its pattern timer.
  if (enabled_ == 0) return false;
  if (status.enabled == 0 || bar.enabled == 0) return false;
  if (!arrow.generate(dt, fish, ctx)) return false;
  if (face.enabled == 0 || round.enabled == 0 || combo.enabled == 0) return false;

  if (triggers_on_ != 0) {
    trigger_t_ = dt + trigger_t_;
    const auto& row = T::kRoundTriggers[static_cast<std::size_t>(trigger_round_ & 1)];
    if (fired_[0] == 0 && row[0] <= trigger_t_) fired_[0] = 1;
    if (fired_[1] == 0 && row[1] <= trigger_t_) fired_[1] = 1;
    if (fired_[2] == 0 && row[2] <= trigger_t_) {
      face.trigger(trigger_round_, ctx.ev);
      fired_[2] = 1;
    }
    if (fired_[3] == 0 && row[3] <= trigger_t_) {
      round.trigger(trigger_round_);
      fired_[3] = 1;
    }
    triggers_done();
  }
  // the critical and fish skill lists (FIX6).
  SkillContext sc;
  sc.fish = ctx.fish;
  sc.turn_a = ctx.turn_a;
  sc.turn_b = ctx.turn_b;
  sc.ev = ctx.ev;
  sc.rng = ctx.rng;
  skills.animate(*this, dt, sc);
  ctx.input_enabled = skills.input_on();  // avatar (reads it)
  status.animate(dt);
  bar.animate(dt);
  arrow.animate(dt, ctx);
  if (ctx.turn_event) {
    start_round(1, ctx.ev);
    ctx.turn_event = false;
  }
  const float d0 = ctx.fish ? ctx.fish->distance0 : 0.0f;
  const float pct = (d0 != 0.0f && ctx.fish) ? ctx.fish->distance * 100.0f / d0 : 100.0f;
  face.animate(dt, pct);
  round.animate(dt);
  return true;
}

void TensionSystem::fighting_reset() {
  enabled_ = 0;
  status.enabled = bar.enabled = face.enabled = round.enabled = combo.enabled = 0;
  visible_ = 0;
  status.visible = bar.visible = face.visible = round.visible = combo.visible = 0;
  arrow.set_visible(false);
  status.reset();
  arrow.fighting_reset();
  face.reset();
  round.reset();
  for (int& f : fired_) f = 0;
  trigger_t_ = 0;
  triggers_on_ = 0;
  skills.reset();  // the lists and avatar
}

}  // namespace fc::tension
