// Aiming and casting math of the seated avatar (state S2, animation 7).
#pragma once

#include <cstdint>

namespace fc::fishing {

struct AimResult {
  float angle = 0.0f;
  float yaw_delta = 0.0f;  // rotation applied to the avatar this frame, radians
  bool clamped = false;    // the angle hit +-0.61; sets the avatar yaw to it
  bool changed = false;    // false when the mouse did not move (early return)
};

// FLMyAvatar aim. dx = cursor x - previous cursor x.
// `facing_positive` is the sign test > 0 (a dot product of the avatar's and the
// camera's axes; the rewrite's caller computes it, true for the normal seated camera).
// angle -= / += dx * 0.00305, clamped to [-0.61, 0.61] (0x3F1C28F6); while inside the range the
// avatar turns by the same step.
AimResult aim_step(float angle, int dx, bool facing_positive);

// cast style 2 when |angle| <= 0.35 (double), else 1.
int cast_style(float angle);

// ThrowCorkReq power = table [style + char_type * 4].
float cast_power(int style, int char_type);

// Pre-checks in their original order. The first failing one wins.
enum class CastCheck {
  kOk,
  kAlreadyCasting,    // set: returns 1 without sending (no message)
  kNoBait,            // equip slot 10 empty -> text (GAMEIN 0x16), id 100
  kNoFloat,           // slot 11 empty -> (GAMEIN 0x17)
  kNoHook,            // slot 12 empty -> (GAMEIN 0x18)
  kRodBroken,         // slot 8 record < 1 -> UI 0x2089000(2, 0xFB) "repair your pole"
  kAreaBlocked,       // (MainGame)
  kKeepNetFull,       // no -1 slot in the keep-net list -> (+tip 6 < lv11)
};
struct CastEquipment {
  bool casting = false;
  bool slot10 = true;        // (R03 §6.5: bait)
  bool slot11 = true;
  bool slot12 = true;
  int rod_value = 1;         // slot 8 record (R03 §6.2: durability)
  bool area_blocked = false;
  bool keep_net_free = true;
};
CastCheck cast_precheck(const CastEquipment& eq);

}  // namespace fc::fishing
