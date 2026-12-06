#include "fl_objects/aqua/aqua_fish_mng.h"

namespace fc::aqua {

// new FLAquaFish, load "%s\AquaFishes\%s" (here: the spec's box),
// radius/scale/behaviour/id/dead, then append to the list (critical section + count).
AquaFish& AquaFishMng::add_fish(const AquaFish::Spec& spec, const AquaEnv& env) {
  auto f = std::make_unique<AquaFish>();
  f->setup(spec, env);
  fish_.push_back(std::move(f));
  return *fish_.back();
}

void AquaFishMng::number_fish() {
  std::int32_t i = 0;
  for (auto& f : fish_) f->f30 = i++;
}

int AquaFishMng::wall_check(const AquaFish& fish, const AquaEnv& env) {
  const AquaTank& tank = *env.tank;
  const float neg_r = -fish.model.radius;
  const Vec3 p = fish.preview.translation();
  for (const Plane& pl : tank.wall_planes()) {
    if (pl.distance(p) >= neg_r) return 1;  // not below -r
  }
  if (fish.y_max < fish.aabb.max.y) return 2;
  if (!(fish.y_min <= fish.aabb.min.y)) return 3;
  return 0;
}

void AquaFishMng::update(float dt, const AquaEnv& env) {
  ++stats_.frames;
  // Loop 1: model boxes (scale * pose, copies it to fish +8).
  for (auto& fp : fish_) {
    AquaFish& f = *fp;
    const Aabb box = transformed_aabb(f.model.local_box, mul(f.scale_matrix, f.pose));
    f.model.world_box = box;
    f.aabb = box;
  }
  // Loop 2: motions.
  for (auto& fp : fish_) {
    AquaFish& f = *fp;
    if (f.dead != 0) {
      f.play_anim(1);
      f.float_dead(env);
      continue;          // the model transform is not updated for a dead fish
    }
    const int m = f.motion;
    f.run_motion(m, dt * 3.0f, false, env);
    switch (wall_check(f, env)) {
      case 0:
        if (f.after_clear_check(env) == 3) {
          ++stats_.floor_hits;
          f.on_floor(env);
        }
        break;
      case 1:
        ++stats_.wall_hits;
        f.on_wall(env);
        break;
      case 2:
        ++stats_.too_high;
        f.on_too_high();
        break;
      case 3:
        if (m != 3) {
          ++stats_.too_low;
          f.on_too_low();
        }
        break;
      default:
        break;
    }
    if (f.run_motion(f.motion, dt, true, env) == 0) {
      ++stats_.motions_finished;
      f.choose_next_motion(env);
    }
    f.model.transform = f.pose;
  }
}

}  // namespace fc::aqua
