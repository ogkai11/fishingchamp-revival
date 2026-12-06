// The aquarium fish manager: a headless port of FLAquaFishMng
// (FL_OBJECTS\Aquarium\FLAquaFishMng.cpp, AddFish, frame
// wall check). It lives in the aquarium proc; the fish list
// is (head) / (tail) / (count).
//
// One frame (dt in seconds):
//   1. for every fish: world AABB of the model box under scale * pose -> fish +8
//      and the model's bound object (the original also does mouse picking here; not ported).
//   2. for every fish:
//        dead fish: animation clip 1 and the belly-up float, nothing else;
//        m = motion; motion_m(dt * 3, commit 0) (look-ahead into)
//        switch wall_check(fish)
//          0 clear -> if the floor reaction
//          1 near a wall -> (flee)
//          2 too high -> (motion 9)
//          3 too low -> (motion 10) unless m == 3 (a sinking fish)
//        if motion_m'(dt, commit 1) == 0 -> (draw the next motion)
//        model transform = pose
#pragma once

#include <memory>
#include <vector>

#include "fl_objects/aqua/aqua_fish.h"

namespace fc::aqua {

class AquaFishMng {
 public:
  // AddFish (model load replaced by the spec's box; A-L1-06).
  AquaFish& add_fish(const AquaFish::Spec& spec, const AquaEnv& env);
  // empties the list.
  void clear() { fish_.clear(); }
  // (end): numbers the fish, index.
  void number_fish();

  // (the model animation advance dt * 30 is not ported).
  void update(float dt, const AquaEnv& env);

  // 1 = within the model radius of a wall plane (look-ahead position),
  // 2 = box top above the fish's y max, 3 = box bottom below its y min, 0 = clear.
  static int wall_check(const AquaFish& fish, const AquaEnv& env);

  std::size_t size() const { return fish_.size(); }
  AquaFish& fish(std::size_t i) { return *fish_[i]; }
  const AquaFish& fish(std::size_t i) const { return *fish_[i]; }

  // Frame counters for tests (not in the original).
  struct Stats {
    long long frames = 0;
    long long wall_hits = 0, too_high = 0, too_low = 0, floor_hits = 0, motions_finished = 0;
  };
  const Stats& stats() const { return stats_; }

 private:
  std::vector<std::unique_ptr<AquaFish>> fish_;
  Stats stats_;
};

}  // namespace fc::aqua
