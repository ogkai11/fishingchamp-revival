// The two timed-effect lists of FLTensionSystem (FIX6): the user's critical hit (the '1' key that
// spends the user gee, list) and the fish's skill (the fish gee at 100, list).
//
// (FL_OBJECTS\FLTensionSystem.cpp):
//   critical(tier) (from FlCFightingContol via avatar):
//     a 12-byte record {type = tier, duration, elapsed}
//     tier 0..3: MainGame stops the skill effects (EFFECT rows 0x19..0x1B, 0x21, 0x22),
//       restarts the round triggers (round 0: face and banner off), the damage is
//       ftol(focus power (player) * (2 * (tier + 1) + tier)) = focus power * (3 tier + 2);
//       the fish distance drops by it (no clamp: distance <= 0 is the catch of the S6
//       update), the arrow's score and total gain grow by it, the last
//       gain is set to it then back to 0; the damage digits are EFFECT rows
//       0x24..0x27 (F_CRI_NUM100-1000..-0001) when it is >= 1000, else 0x10..0x12
//       (F_CRI_NUM100-100..-001); duration 1 s.
//     tier 3: EFFECT 0x21 (USKILL_001_01) and the fish face hidden
//     else the face shows mood 7 (TB_FISH_014/015);
//     then (face unlocked) and the record goes into.
//   fish_skill(a, b) (at fish gee 100 with (1, 0)): the type is `a` for the
//     boss, `b` when a == 0, else ((rand() % 123456789) / 1000) % 3;
//     MainGame, then by type:
//     0 "flee" (FISH_SKILL_001): duration 5..10 s (rand() * 6 >> 15 + 5), the arrow
//       and the face hidden, EFFECT 0x1A (FISH_SKILL_001_CLOSED) and 0x1E
//       (FISHBALL_PONG), fight sound 0xB; 0.4 s before the end (once)
//       EFFECT 0x1B (FISH_SKILL_001_OPEN) and 0x1E, fight sound 0xC; at the end both shown again,
//       sound 0xB stopped;
//     1 "recover" (FISH_RERY_001): duration 5 s, = (rand() * 11 >> 15 + 10) * 0.01 / 5,
//       EFFECT 0x1C, fight sound 0xA; at elapsed >= 1, 2, 3, 4 s the fish swims away:
//       distance += distance0, at most distance0; at the end, sound 0xA
//       stopped;
//     2 "resist" (FISH_SKILL_002): duration 4..10 s (rand() * 7 >> 15 + 4), avatar
//       the arrow's new patterns then cue the fish's side with EFFECT 0x1F / 0x20,
//       the reel turn flags cleared, EFFECT 0x1D and
//       0x1F / 0x20 by the arrow's side, fight sound 9; at the end
//       (0x1F), sound 9 stopped;
//     the face shows mood type + 4 (TB_FISH_008..013) and the record goes into
//   Animate runs then after the round triggers, before the parts:
//     per critical record face, elapsed += dt, at the duration the record
//       is freed; when the list is empty FlCFightingContol (on arrow).
//     per skill record face, elapsed += dt, the per-type work above; when
//       the list is empty FlCFightingContol (the fish gee grows again) and
//       the face is unlocked.
// The rewrite keeps avatar here (`input_on`); TensionSystem::animate hands it to the arrow.
#pragma once

#include <vector>

#include "engine/core/msvc_rand.h"
#include "fl_objects/fishing/fish_on_hook.h"
#include "fl_objects/fishing/fishing_events.h"

namespace fc::tension {

class TensionSystem;

// EFFECT.FOB rows and fight sounds used by the two lists.
namespace skill_fx {
inline constexpr int kDigit100 = 0x10, kDigit010 = 0x11, kDigit001 = 0x12;  // F_CRI_NUM100-100/010/001
inline constexpr int kFleeClosed = 0x1A, kFleeOpen = 0x1B, kRecover = 0x1C, kResist = 0x1D,
                     kFleeBall = 0x1E, kResistLeft = 0x1F, kResistRight = 0x20;
inline constexpr int kUserSkill = 0x21;                                      // USKILL_001_01
inline constexpr int kDigit1000 = 0x24, kDigit0100 = 0x25, kDigit0010 = 0x26, kDigit0001 = 0x27;
inline constexpr int kSoundResist = 9, kSoundRecover = 0xA, kSoundFlee = 0xB, kSoundFleeEnd = 0xC;
// UI messages the lists send to FlCFightingContol (arrow): the folded setters.
inline constexpr int kUiCriticalFlag = 0x426240;
inline constexpr int kUiFishSkillFlag = 0x426250;
}  // namespace skill_fx

struct SkillContext {
  fishing::FishOnHook* fish = nullptr;
  int* turn_a = nullptr;
  int* turn_b = nullptr;
  fishing::Events* ev = nullptr;
  MsvcRand* rng = nullptr;              // the CRT rand() of the original
};

class FightSkills {
 public:
  struct Record {  // the 12-byte record of both lists
    int type = 0;
    float duration = 0;
    float elapsed = 0;
  };

  // Returns the damage (the distance taken), -1 for a tier outside 0..3.
  int critical(TensionSystem& sys, int tier, int focus_power, SkillContext& ctx);
  // `boss` on the hooked fish. Returns the type.
  int fish_skill(TensionSystem& sys, int a, int b, bool boss, SkillContext& ctx);
  // (inside Animate).
  void animate(TensionSystem& sys, float dt, SkillContext& ctx);
  // FightingReset -> avatar; the records go with the fight.
  void reset();

  const std::vector<Record>& criticals() const { return crit_; }
  const std::vector<Record>& skills() const { return skill_; }
  bool input_on() const { return input_on_ != 0; }

  // probes
  int criticals_done = 0, skills_done = 0;
  int last_damage = 0, last_tier = -1, last_skill = -1;
  int face_crit_type = 0;   // face (not read by the face)
  int face_skill_type = 0;  // face (not read by the face)

 private:
  std::vector<Record> crit_;
  std::vector<Record> skill_;
  int flee_cue_ = 0;
  float recover_ = 0;
  int recover_step_ = 0;
  int input_on_ = 1;
};

}  // namespace fc::tension
