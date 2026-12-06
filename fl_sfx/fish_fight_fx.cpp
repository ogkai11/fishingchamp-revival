#include "fl_sfx/fish_fight_fx.h"

#include <algorithm>
#include <format>

#include <nlohmann/json.hpp>

#include "engine/core/log.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "fl_objects/scene_texture.h"
#include "fl_sfx/particle_data.h"

namespace fc::sfx {

using namespace render::d3d9;

namespace {

constexpr const char* kFishCpp = "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_OBJECTS\\FLFish.cpp";
constexpr float kRandScale = 3.0518509e-05f;

}  // namespace

int fight_ptc_index(int fish_id, int activity) {
  if (fish_id == 0x43) return 10;
  if ((fish_id >= 0x28 && fish_id <= 0x3F) || fish_id == 0x55 || fish_id == 0x4C) return 11;
  if (fish_id == 0x44) return 12;
  if (fish_id == 0x5E) return 13;
  return activity - 1;
}

float fight_alarm_period(int size_group, float r) {
  static constexpr float kBase[5] = {5.0f, 6.0f, 7.0f, 7.1f, 7.2f};
  if (size_group < 1 || size_group > 5) return -1.0f;                // unchanged
  return ((r + r) - 1.0f) + kBase[size_group - 1];
}

float fight_wave_size(int size_group) {
  switch (size_group) {
    case 1: return 0.62f;  // 0x3F1EB852
    case 2: return 0.75f;  // 0x3F400000
    case 3:
    case 4:
    case 5: return 1.0f;   // 0x3F800000
    default: return 0.0f;
  }
}

bool FishFightFx::create(ID3D11Device* device, const assets::Vfs& vfs, const ParticleData* data) {
  data_ = data;
  bool ok = true;
  // FGTWAVE000..009.TGA (format in FLFish).
  for (int i = 0; i < objects::kWaveFrames; ++i) {
    const std::string name = std::format("FGTWAVE{:03d}.TGA", i);
    std::string err;
    wave_ok_[static_cast<std::size_t>(i)] = device && objects::load_archive_texture(
        device, vfs, assets::ArchiveId::Effect, name, objects::TexLoad::OneLevel, wave_tex_[static_cast<std::size_t>(i)], err);
    if (device && !wave_ok_[static_cast<std::size_t>(i)]) {
      log::linef("{} - Load Texture FAILED! {}", name, err);
      ok = false;
    }
  }
  return ok;
}

void FishFightFx::set_fish(int fish_id, int size_group, int size_rank) {
  fish_id_ = fish_id;
  group_ = size_group;
  rank_ = size_rank;
}

void FishFightFx::start(int index) {
  index_ = ParticleData::clamp_fight(index);
  ps_.set_elapsed(0);
  if (data_) ps_.load(data_->fight(index_));
  if (!ps_.create()) {
    active_ = false;
    log::linef("{}(0x25F): ERROR: Initialize Fighting Particle FAILED!", kFishCpp);
    return;
  }
  active_ = true;
}

void FishFightFx::force(int index, int size_group) {
  if (size_group > 0) group_ = size_group;
  forced_ = true;
  spawn_ring_ = true;
  start(index);
}

void FishFightFx::stop() {
  active_ = false;
  forced_ = false;
  cur_ = prev_ = 0;
  alarm_on_ = false;
  ring_t_ = 0;
  spawn_ring_ = false;
  waves_.clear();
}

void FishFightFx::update(float dt, const objects::Vec3& fish, std::uint32_t wall_time) {
  // ---- (state 0)
  if (!alarm_on_) {  // arm the alarm
    alarm_period_ = period_;
    alarm_t_ = 0;
    alarm_on_ = true;
  }
  alarm_t_ += dt;
  if (alarm_period_ <= alarm_t_) {  // LeCAlarm::Alarm (re-armed with the current, A-X1-03)
    alarm_t_ = 0;
    rnd_.srand(wall_time);
    const int r = rnd_.rand();
    prev_ = cur_;
    cur_ = std::clamp((r % 2 != 0 ? -2 : 0) + rank_, 0, 10);
    rnd_.rand();  // the two sway draws (rand() % 40 - 20, x and z)
    rnd_.rand();
    if (!active_) {
      spawn_ring_ = false;
      const float p = fight_alarm_period(group_, static_cast<float>(rnd_.rand()) * kRandScale);
      if (p >= 0.0f) period_ = p;
      if (cur_ != 0 && cur_ != prev_) {
        spawn_ring_ = true;
        start(fight_ptc_index(fish_id_, cur_));
      }
    }
    alarm_period_ = period_;
  }
  if (active_) {
    pos_ = {fish.x, kFishY, fish.z};
    if (spawn_ring_) {
      objects::CkWave w;
      w.begin(fight_wave_size(group_));
      w.place(fish.x, fish.z);
      waves_.push_back(w);
      spawn_ring_ = false;
    }
    if (kWaveInterval < ring_t_) {
      spawn_ring_ = true;
      ring_t_ = 0;
    }
    ring_t_ = dt + ring_t_;
    ps_.set_position({pos_.x, pos_.y, pos_.z});
    ps_.update(dt, rnd_);
    if (ps_.count() < 1) {
      active_ = false;
    }
  }
  for (auto it = waves_.begin(); it != waves_.end();) {
    if (!it->tick(dt)) {
      it = waves_.erase(it);
    } else {
      ++it;
    }
  }
}

void FishFightFx::draw_ring(render::FfpDevice& dev, const objects::CkWave& w) const {
  if (!w.visible()) return;
  dev.set_transform(ts::WORLD, render::Matrix{});
  dev.set_render_state(rs::LIGHTING, 0);
  dev.set_render_state(rs::ALPHABLENDENABLE, 1);
  dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
  dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::MODULATE);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  dev.set_texture_stage_state(0, tss::ALPHAARG2, ta::DIFFUSE);
  dev.set_fvf(fvf::XYZ | fvf::TEX1);
  const auto f = static_cast<std::size_t>(std::clamp(w.frame, 0, objects::kWaveFrames - 1));
  dev.set_texture(0, wave_ok_[f] ? &wave_tex_[f] : nullptr);
  dev.draw_primitive_up(pt::TRIANGLESTRIP, 2, w.quad.data(), sizeof(objects::CkWave::Vertex));
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
}

// (states, fill + draw). The particles are in world
// space: FLFightPtc keeps the caller's WORLD = identity.
void FishFightFx::draw_system(render::FfpDevice& dev, const ParticleSystem& ps, int record) const {
  if (!data_) return;
  dev.set_transform(ts::WORLD, render::Matrix{});
  const render::Texture* tex = record >= 0 ? data_->fight_texture(record) : data_->fight_texture_named(ps.def().texture);
  if (!draw_points(dev, ps, tex, PointStyle::kFight, scratch_)) {
    log::line("Particle Number Zero");  // line 0x2F
  }
}

void FishFightFx::draw(render::FfpDevice& dev) const {
  for (const objects::CkWave& w : waves_) draw_ring(dev, w);  // the rings ...
  if (active_) draw_system(dev, ps_, index_);                 // ... then the sparks
}

void FishFightFx::draw_external(render::FfpDevice& dev, const FightSource& src) const {
  for (const objects::CkWave* w : src.rings) {
    if (w) draw_ring(dev, *w);
  }
  for (const FightParticles& p : src.systems) {
    if (p.system && p.system->count() > 0) draw_system(dev, *p.system, p.record);
  }
}

nlohmann::json FishFightFx::json() const {
  return {{"active", active_},  {"index", index_},       {"activity", cur_},
          {"rank", rank_},      {"group", group_},       {"fish", fish_id_},
          {"particles", live_particles()}, {"rings", rings()}, {"pos", {pos_.x, pos_.y, pos_.z}}};
}

}  // namespace fc::sfx
