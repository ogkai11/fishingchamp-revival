// The fish-on-the-hook data block of the avatar (FLMyAvatar, getter
// accessors, R02 §5.6).
#pragma once

#include <cstdint>

namespace fc::fishing {

struct FishOnHook {
  std::int32_t fish_id = -1;
  std::int32_t category = 0;     // FISH (0 normal, 1 boss)
  std::int32_t flag28 = 0;       // (1 for the boss fish 94, 0 after StrikeFishReply)
  std::int32_t size_group = 1;   // 1..5: < 15, < 50, < 100, < 300, else
  std::int32_t size_grade = 1;   // 1..3: < 50, < 200, else
  std::int32_t size_rank = 1;    // 1..10 (20/40/50/60/75/90/110/130/150 steps)
  float distance0 = 0.0f;        // fight distance at the bite
  float distance = 0.0f;         // remaining fight distance
  float raw_size = 0.0f;         // BiteFishNotify size

  // store the bite size and derive the three size classes.
  void set_raw_size(float size);
  // distance0 = distance = value.
  void set_distance(float value) {
    distance0 = value;
    distance = value;
  }
};

}  // namespace fc::fishing
