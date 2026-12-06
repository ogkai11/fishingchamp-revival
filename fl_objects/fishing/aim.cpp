#include "fl_objects/fishing/aim.h"

#include <cmath>

#include "fl_objects/fishing/fishing_tables.h"

namespace fc::fishing {

// (branch structure kept literally).
AimResult aim_step(float angle, int dx, bool facing_positive) {
  AimResult r;
  r.angle = angle;
  if (dx == 0) return r;
  r.changed = true;
  const float step = static_cast<float>(dx) * tables::kAimStep;
  const float lo = -tables::kAimMax, hi = tables::kAimMax;
  if (!facing_positive) {
    const float a = angle - step;
    r.angle = a;
    if (a <= lo) {
      r.angle = lo;  // a < 0.61 always holds here -> clamp to -0.61
      r.clamped = true;
    } else if (a < hi) {
      r.yaw_delta = -step;
    } else {
      r.angle = hi;
      r.clamped = true;
    }
  } else {
    const float a = step + angle;
    r.angle = a;
    if (lo < a) {
      if (a < hi) {
        r.yaw_delta = step;
      } else {
        r.angle = hi;
        r.clamped = true;
      }
    } else {
      r.angle = lo;
      r.clamped = true;
    }
  }
  return r;
}

int cast_style(float angle) {
  return (static_cast<double>(std::fabs(angle)) <= tables::kCastStyleThreshold) ? 2 : 1;
}

float cast_power(int style, int char_type) {
  const int idx = style + char_type * 4;
  if (idx < 0 || idx >= static_cast<int>(tables::kCastPower.size())) return 0.0f;
  return tables::kCastPower[static_cast<std::size_t>(idx)];
}

// pre-checks.
CastCheck cast_precheck(const CastEquipment& eq) {
  if (eq.casting) return CastCheck::kAlreadyCasting;
  if (!eq.slot10) return CastCheck::kNoBait;
  if (!eq.slot11) return CastCheck::kNoFloat;
  if (!eq.slot12) return CastCheck::kNoHook;
  if (eq.rod_value < 1) return CastCheck::kRodBroken;
  if (eq.area_blocked) return CastCheck::kAreaBlocked;
  if (!eq.keep_net_free) return CastCheck::kKeepNetFull;
  return CastCheck::kOk;
}

}  // namespace fc::fishing
