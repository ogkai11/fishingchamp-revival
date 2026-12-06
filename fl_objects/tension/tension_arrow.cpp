#include "fl_objects/tension/tension_arrow.h"

#include <cmath>

#include "fl_objects/fishing/fishing_tables.h"
#include "fl_objects/fishing/orig_math.h"

namespace fc::tension {

namespace T = fishing::tables;
using fishing::Ev;
using fishing::orig::ftol;
using fishing::orig::mul_rand_div32768;

namespace {

// D3DXMatrixRotationZ with a row vector: x' = x cos - y sin, y' = x sin + y cos
// (builds the matrix, transforms the vector in place).
void rotate_z(float& x, float& y, float a) {
  const float c = std::cos(a), s = std::sin(a);
  const float nx = x * c - y * s;
  const float ny = x * s + y * c;
  x = nx;
  y = ny;
}

std::int32_t slot_real(const FightTable* t, int round, int field) {
  if (t == nullptr || !t->valid) return 0;
  return t->real(round, field);
}

// The stored (obfuscated, v * 100 >> 2) value itself, for the one read that skips the
// de-obfuscation: the fish-turn chance.
std::int32_t slot_raw(const FightTable* t, int round, int field) {
  if (t == nullptr || !t->valid) return 0;
  return t->stored[static_cast<std::size_t>(round)][static_cast<std::size_t>(field)];
}

// HP = v, clamped to the maximum.
void set_player_hp(ArrowContext& ctx, int v) {
  if (ctx.player_hp == nullptr) return;
  *ctx.player_hp = v;
  if (ctx.player_max_hp <= v) *ctx.player_hp = ctx.player_max_hp;
}

}  // namespace

bool roll_side(std::uint16_t f510c, MsvcRand& rng) {
  switch (f510c) {
    case 1: return mul_rand_div32768(rng.rand(), 10) + 1 < 6;
    case 2: return mul_rand_div32768(rng.rand(), 10) + 1 < 3;
    case 3: return 2 < mul_rand_div32768(rng.rand(), 10) + 1;
    case 5: return true;
    default: return false;
  }
}

TensionArrow::TensionArrow() {
  // (0, 120, 0).
  opp_base_ = T::kArrowOppBase;
  danger_y_ = T::kArrowDangerY;
  speed_mul_ = 1.0f;
  vx_ = bx_ = 0.0f;
  vy_ = by_ = T::kArrowRadius;
}

void TensionArrow::init(const data::FightingData& fd) { fd_ = fd; }

void TensionArrow::enable(bool on, const FishFightColumns& fish, FightTable* table,
                          MsvcRand& rng) {
  active_ = on ? 1 : 0;
  table_ = table;
  if (!on) {
    gen_elapsed_ = 0;
    gen_armed_ = 0;
    gen_period_ = 0;
    gen_repeats_ = 0;
    return;
  }
  side_ = fishing::orig::rand_mod2(rng.rand());
  const int lo = ftol(static_cast<double>(fish.f510a) * T::kPullTenths);
  const int r = rng.rand();
  const int hi = ftol(static_cast<double>(fish.f510b) * T::kPullTenths);
  const int k = mul_rand_div32768(r, (lo - hi) + 1) - lo;
  const float dur = static_cast<float>(k) * T::kNibbleScale;  // 0.1 s steps in [f510a, f510b]
  period_ = dur;
  pull_dur_ = dur;
  gen_period_ = period_;
  gen_repeats_ = 0;
  gen_armed_ = 1;
  gen_elapsed_ = 0;
  round_ = rng.rand() % FightTable::kSlots;
  hp_ = static_cast<float>(slot_real(table_, round_, 4));
}

void TensionArrow::setup_fish(float raw_size, int fish_id, float fish_f5109,
                              const fishing::FishOnHook& fish) {
  size_ = raw_size;
  fish_id_ = fish_id;
  tier_ = ftol((static_cast<double>(raw_size) - T::kOne) * T::kSizeTierScale);
  float bonus = 0.0f;
  if (tier_ >= 0 && tier_ < static_cast<int>(T::kSizeTierBonus.size())) {
    bonus = T::kSizeTierBonus[static_cast<std::size_t>(tier_)];
  }  // the original reads past the 15-entry table for sizes >= 301 (A-GC-04): treated as 75
  else if (tier_ >= static_cast<int>(T::kSizeTierBonus.size())) {
    bonus = T::kSizeTierBonus.back();
  }
  base_pull_ = fish_f5109 + bonus;
  distance_ = fish.distance0;
}

void TensionArrow::set_speed_key(bool held) { speed_mul_ = held ? fd_.w_fish_speed : 1.0f; }

void TensionArrow::fighting_reset() {
  active_ = 0;
  hit_ = 0;
  hold_ = 0;
  turn_ = 0;
  danger_ = 0;
  hit_flag_ = 0;
  since_turn_ = 0;
  reel_speed_ = 0;
  pull_t_ = 0;
  pull_dur_ = 0;
  pull_amp_ = 0;
  pull_pos_ = 0;
  period_ = 0;
  hit_t_ = 0;
  speed_mul_ = 1.0f;
  angle_ = 0;
  last_gain_ = 0;
  bonus_ = 0;
  danger_t_ = 0;
  progress_ = 0;
  score_ = 0;
  special_t_ = 0;
  hold_count_ = 0;
  side_ = 0;
  special_ = 0;
  strength_ = 0;
  // Both vectors back to (0).
  vx_ = bx_ = 0.0f;
  vy_ = by_ = T::kArrowRadius;
  gen_elapsed_ = 0;
  gen_armed_ = 0;
  gen_period_ = 0;
  gen_repeats_ = 0;
}

// new pull pattern.
void TensionArrow::new_pattern(const FishFightColumns& fish, ArrowContext& ctx) {
  MsvcRand& rng = *ctx.rng;
  auto reroll = [&] {
    if (mul_rand_div32768(rng.rand(), 10) + 1 < 8) {
      hold_ = 1;
      hold_count_ = 1;
    } else {
      const int s = roll_side(fish.f510c, rng) ? 1 : 0;
      hold_ = 0;
      if (side_ != s && ctx.ev) ctx.ev->push(Ev::kSound, 0x10, 0);
      side_ = s;
    }
  };
  if (hold_ == 0) {
    reroll();
  } else {
    hold_count_ -= 1;
    const int s = roll_side(fish.f510c, rng) ? 1 : 0;
    if (side_ != s && ctx.ev) ctx.ev->push(Ev::kSound, 0x10, 0);
    side_ = s;
    if (hold_ == 0 || hold_count_ == 0) reroll();
  }
  gen_elapsed_ = 0;
  gen_armed_ = 0;
  gen_period_ = 0;
  gen_repeats_ = 0;
  const int lo = ftol(fish.f510a);
  const int r = rng.rand();
  const int hi = ftol(fish.f510b);
  const float dur = static_cast<float>(mul_rand_div32768(r, (hi - lo) + 1) + lo);
  period_ = dur;
  pull_dur_ = dur;
  bx_ = vx_;  // base vector = displayed vector
  by_ = vy_;
  pull_amp_ = speed_mul_ * base_pull_;
  if (!ctx.input_enabled && ctx.ev) {
    // side cue sounds (only while).
    ctx.ev->push(Ev::kAnnounce, side_ == 0 ? 0x1F : 0x20);
  }
  // tension system, srand(time(NULL)) — the rewrite keeps its
  // own seeded generator (A-GC-05).
}

// Generate.
bool TensionArrow::generate(float dt, const FishFightColumns& fish, ArrowContext& ctx) {
  if (active_ == 0) return false;
  if (gen_armed_ == 0) {
    gen_period_ = period_;
    gen_repeats_ = 0;
    gen_armed_ = 1;
    gen_elapsed_ = 0;
  }
  gen_elapsed_ += dt;
  if (gen_armed_ != 0 && gen_period_ <= gen_elapsed_) {
    gen_repeats_ -= 1;
    if (gen_repeats_ < 0) {
      gen_armed_ = 0;
      if (!ctx.space_hint_done && ctx.ev) ctx.ev->push(Ev::kFightSound, 8, 0);
      pull_t_ = 0;
      hit_ = 0;
      hit_t_ = 0;
      new_pattern(fish, ctx);
      return true;
    }
    gen_elapsed_ = 0;  // LeCAlarm::Set
  }
  if (period_ != 0.0f) progress_ = gen_elapsed_ / period_;
  return true;
}

// Animate.
bool TensionArrow::animate(float dt, ArrowContext& ctx) {
  if (active_ == 0) return false;
  hp_ = ctx.player_hp ? static_cast<float>(*ctx.player_hp) : hp_;
  distance_ = ctx.fish ? ctx.fish->distance : distance_;
  const bool turned = (*ctx.turn_a != 0) || (*ctx.turn_b != 0);
  if (special_ != 0 || !turned) {
    since_turn_ += dt;
  } else {
    const float f = since_turn_ - dt;
    if (f <= T::kZero) reel_speed_ = 0.7f;
    else if (T::kReelGap1 < f) {
      if (f <= T::kReelGap2) reel_speed_ = 0.7f;
      else if (T::kReelGap3 < f) reel_speed_ = (T::kReelGap4 < f) ? 1.6f : 1.3f;
      else reel_speed_ = 1.0f;
    } else {
      reel_speed_ = 0.3f;
    }
    since_turn_ = 0;
  }
  if (hit_ == 0) {
    pull_t_ += dt;
    float k = T::kZero;
    if (T::kZero < pull_dur_) k = pull_t_ / pull_dur_;
    pull_pos_ = k * pull_amp_;
  }
  opp_in_ = (size_ + base_pull_) * T::kOppScale;
  if (ctx.control_scheme == 0 || ctx.control_scheme == 1 || ctx.control_scheme == 2) core(dt, ctx);
  // player HP = ftol HP.
  set_player_hp(ctx, ftol(hp_));
  max_hp_ = static_cast<float>(ctx.player_max_hp);
  return true;
}

void TensionArrow::core(float dt, ArrowContext& ctx) {
  int& ta = *ctx.turn_a;
  int& tb = *ctx.turn_b;
  const int turn_a = ta, turn_b = tb;
  angle_ = pull_pos_ / T::kArrowRadius;
  if (hit_ != 0) {
    hit_t_ = dt + hit_t_;
    if (T::kHitPause < hit_t_) {  // pause over
      hit_ = 0;
      hit_t_ = 0;
      bx_ = vx_;
      by_ = vy_;
      pull_dur_ = pull_dur_ - pull_t_;
      pull_t_ = 0;
      pull_amp_ = pull_amp_ - pull_pos_;
      if (pull_dur_ <= T::kZero) pull_dur_ = 0;
      if (pull_amp_ <= T::kZero) pull_amp_ = 0;
    }
    angle_ = 0;
  }

  const bool hit = (turn_a != 0 && side_ != 0) || (turn_b != 0 && side_ == 0);
  if (hit) {
    if (ctx.game_state == 6) strength_ = 8.0f;
    else if (ctx.game_state == 7) strength_ = static_cast<float>(slot_real(table_, round_, 0));
    // Opposition swing: clamp((17 - 0x1FC) * Opposition, Min, Max).
    opp_ = (opp_base_ - opp_in_) * fd_.opposition;
    if (opp_ <= fd_.max_opposition) {
      if (opp_ < fd_.min_opposition) opp_ = fd_.min_opposition;
    } else {
      opp_ = fd_.max_opposition;
    }
    // Gain: ftol(slot0 + 0x20C) + pending bonus.
    const int g = ftol(static_cast<double>(slot_real(table_, round_, 0)) + extra_gain_);
    const float gain = static_cast<float>(g) + bonus_;
    bonus_ = 0;
    last_gain_ = gain;
    score_ = gain + score_;
    total_gain_ = last_gain_ + total_gain_;
    distance_ = distance_ - last_gain_;
    if (ctx.fish) ctx.fish->distance = distance_;
    hit_ = 1;
    hit_flag_ = 1;
  } else if (turn_a != 0 || turn_b != 0) {
    hit_ = 0;
    hit_t_ = 0;
    hit_flag_ = 0;
  }

  if (side_ == 1) {
    angle_ = angle_ * T::kMinusOne;
    if (opp_ < T::kZero) opp_ = opp_ * T::kMinusOne;
  } else if (T::kZero < opp_) {
    opp_ = opp_ * T::kMinusOne;
  }

  if (hit_ == 0) {
    vx_ = bx_;
    vy_ = by_;
    rotate_z(vx_, vy_, angle_);
  } else {
    rotate_z(vx_, vy_, (T::kOne - hit_t_ * T::kHitSwing) * opp_);
    bx_ = vx_;
    by_ = vy_;
  }
  hud_x_ = (vx_ + T::kHudArrowX) - T::kHudArrowHalf;
  hud_y_ = vy_ + T::kArrowRadius + T::kHudArrowY;

  // Danger zone.
  if (static_cast<float>(danger_y_) - T::kDangerMargin <= hud_y_) {
    if (ctx.ev) ctx.ev->push(Ev::kSoundStop, 0x15);
    danger_ = 0;
    danger_t_ = 0;
  } else {
    danger_ = 1;
    if (ctx.ev) ctx.ev->push(Ev::kSound, 0x15, 1);
    danger_t_ = dt + danger_t_;
  }

  // Fish turn chance after a hit: (stored slot1 << 2) / 200 on the RAW stored value
  // (p1 * 100 >> 2), i.e. p1 / 2 %; unlike slots 0, 2, 3 and 4 it is not de-obfuscated first
  // (A-FIX4-02: the port read the de-obfuscated p1, giving p1 / 50 = 0 %).
  int chance = 8;
  if (ctx.game_state != 6) chance = (slot_raw(table_, round_, 1) << 2) / 200;
  if (turn_a != 0 && hit_ != 0) {
    ta = 0;
    if (ctx.rng->rand() % 100 < chance) turn_ = 1;
  } else if (turn_b != 0 && hit_ != 0) {
    tb = 0;
    if (ctx.rng->rand() % 100 < chance) turn_ = 1;
  }
  if (turn_ != 0) {
    ctx.turn_event = true;  // tension system
    int k;
    float f;
    if (ctx.game_state == 6) {
      k = 0x50;
      f = T::kTutorialTurnScale;
    } else {
      k = slot_real(table_, round_, 2);
      f = static_cast<float>(slot_real(table_, round_, 3)) * T::kTurnBonusScale;
    }
    turn_ = 0;
    bonus_ = static_cast<float>(k) * f;
  }

  // Line HP drain.
  auto drained_out = [&]() {
    const int left = slot_real(table_, round_, 4);
    set_player_hp(ctx, left);
    ctx.lost = true;
  };
  if (special_ == 0) {
    if (danger_ == 0) {
      if (ctx.ev) ctx.ev->push(Ev::kFightSoundStop, 0xE);
    } else {
      if (ctx.ev) ctx.ev->push(Ev::kFightSound, 0xE, 0);
      if (T::kStrikeWindowTime < danger_t_) {
        danger_t_ = 0;
        const int hp = slot_real(table_, round_, 4) - 1;
        hp_ = static_cast<float>(hp);
        if (table_ && table_->valid) table_->set_real(round_, 4, hp);
      }
      if (!(0 < slot_real(table_, round_, 4))) {
        if (ctx.ev) ctx.ev->push(Ev::kFightSoundStop, 0xE);
        hp_ = 0;
        drained_out();
      }
    }
  } else {
    special_t_ = dt + special_t_;
    if (T::kTurnBonusScale < special_t_) {
      special_t_ = 0;
      const int hp = slot_real(table_, round_, 4) - 1;
      hp_ = static_cast<float>(hp);
      if (table_ && table_->valid) table_->set_real(round_, 4, hp);
    }
    if (!(0 < slot_real(table_, round_, 4))) {
      special_ = 0;
      hp_ = 0;
      drained_out();
    }
  }
  ta = 0;
  tb = 0;
}

}  // namespace fc::tension
