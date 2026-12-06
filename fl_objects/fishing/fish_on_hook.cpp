#include "fl_objects/fishing/fish_on_hook.h"

#include "fl_objects/fishing/fishing_tables.h"

namespace fc::fishing {

// FLFish size classes (thresholds).
void FishOnHook::set_raw_size(float s) {
  using namespace tables;
  raw_size = s;
  if (kSize15 <= s) {
    if (kSize50 <= s) {
      if (kSize100 <= s) {
        size_group = (kSize300 <= s) ? 5 : 4;
      } else {
        size_group = 3;
      }
    } else {
      size_group = 2;
    }
  } else {
    size_group = 1;
  }
  if (s < kSize20) size_rank = 1;
  else if (s < kSize40) size_rank = 2;
  else if (s < kSize50) size_rank = 3;
  else if (s < kSize60) size_rank = 4;
  else if (s < kSize75) size_rank = 5;
  else if (s < kSize90) size_rank = 6;
  else if (s < kSize110) size_rank = 7;
  else if (s < kSize130) size_rank = 8;
  else if (s < kSize150) size_rank = 9;
  else size_rank = 10;
  if (s < kSize50) size_grade = 1;
  else if (s < kSize200) size_grade = 2;
  else size_grade = 3;
}

}  // namespace fc::fishing
