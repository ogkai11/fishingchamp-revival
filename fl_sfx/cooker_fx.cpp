#include "fl_sfx/cooker_fx.h"

#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "fl_sfx/particle_data.h"

namespace fc::sfx {

void CookerFx::init(const ParticleData& data) {
  data_ = &data;
  for (std::size_t i = 0; i < systems_.size(); ++i) {
    ParticleSystem& s = systems_[i];
    s.load(data.cooker(static_cast<int>(i)));
    s.create();
    const Vec3 p = s.position();
    s.set_position({p.x, kSystemY[i], p.z});
  }
}

void CookerFx::update(float dt) {
  if (!data_) return;
  for (ParticleSystem& s : systems_) s.update(dt, rnd_);
}

void CookerFx::draw(render::FfpDevice& dev, const render::Matrix& cooker_world) {
  if (!data_) return;
  dev.set_transform(render::d3d9::ts::WORLD, cooker_world);
  for (int i = 0; i < kDrawn; ++i) {
    if (draw_points(dev, systems_[static_cast<std::size_t>(i)], data_->cooker_texture(i), PointStyle::kCooker,
                    scratch_)) {
      ++draws_;
    }
  }
}

}  // namespace fc::sfx
