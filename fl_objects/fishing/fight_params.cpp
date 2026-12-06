#include "fl_objects/fishing/fight_params.h"

#include <algorithm>
#include <cmath>

#include "fl_data/item_manager.h"

namespace fc::fishing {

StrikeReplyData FishColumnStandIn::make(const data::FishRecord& fish, float size, float distance,
                                        int /*level*/) const {
  StrikeReplyData r;
  r.fish_id = fish.id;
  r.size = size;
  const double per_turn = static_cast<double>(distance) /
                          (static_cast<double>(turns_per_second) * target_seconds);
  const int p0 = std::clamp(static_cast<int>(std::ceil(per_turn)), 1, 30000);
  r.p0 = static_cast<std::uint16_t>(p0);
  r.p1 = 20;
  r.p2 = static_cast<std::uint16_t>(p0);
  r.p3 = 50;
  r.p4 = static_cast<std::int16_t>(std::clamp(static_cast<int>(10.0f * hp_seconds), 1, 30000));
  return r;
}

}  // namespace fc::fishing
