// Fight parameters p0..p4 (StrikeFishReply) as an interface, so headless runs can be driven by
// the world's rules (W4, world::fight_params) or by a documented stand-in from FISH columns.
//
// What the client does with them is proven (fl_objects/tension/fight_table.h); the numbers are
// server rules without evidence (R03 §6.4, PLAN risk 5). The stand-in below was tuned with the
// headless fight simulation (tests/assets/test_fight_sim.cpp, unit.fight_sim); the resulting
// feedback for W4 is in docs/server_rules.md ("Fight parameters: client semantics").
#pragma once

#include <cstdint>

namespace fc::data {
struct FishRecord;
}

namespace fc::fishing {

// StrikeFishReply 0xD6 body (generated names: fish_id, size_factor_f32, gauge_a_u16, gauge_b_i32,
// p0..p4, flag).
struct StrikeReplyData {
  std::uint32_t fish_id = 0;
  float size = 0.0f;          // same meaning as the bite size (is fed by the bite)
  std::int16_t gauge_a = 0;   // boss gauge (category != 0 only)
  std::int32_t gauge_b = 0;   // boss HP total (category != 0 only)
  std::uint16_t p0 = 0, p1 = 0, p2 = 0, p3 = 0;  // read as u16
  std::int16_t p4 = 0;                           // read as i16
  std::uint8_t flag = 0;      // -> avatar
};

class FightParamSource {
 public:
  virtual ~FightParamSource() = default;
  // `distance` = the fight distance the client derives from the bite: size * FISH f5106
  // (x0.15 below level 11).
  virtual StrikeReplyData make(const data::FishRecord& fish, float size, float distance,
                               int level) const = 0;
};

// ASSUMPTION A-GC-10 (stand-in; the game uses W4's rules, tuned in A-GC-13): aims at a fight of `target_seconds` for a
// player landing `turns_per_second` correct reel turns, and a line HP that survives
// `hp_seconds` in the danger zone (10 HP per second, 0x0043B7xx).
//   p0 = max(1, ceil(distance / (turns_per_second * target_seconds)))   pull per turn
//   p1 = 20                                                             10 % fish-turn chance
//   p2 = p0, p3 = 50                                                    turn bonus = p0 * 0.5
//   p4 = 10 * hp_seconds                                                line HP
class FishColumnStandIn : public FightParamSource {
 public:
  float turns_per_second = 4.0f;
  float target_seconds = 40.0f;
  float hp_seconds = 40.0f;
  StrikeReplyData make(const data::FishRecord& fish, float size, float distance,
                       int level) const override;
};

}  // namespace fc::fishing
