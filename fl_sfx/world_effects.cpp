#include "fl_sfx/world_effects.h"

#include <algorithm>
#include <charconv>
#include <sstream>

#include <nlohmann/json.hpp>

#include "engine/assets/flm.h"
#include "engine/core/log.h"
#include "engine/render/ffp_device.h"
#include "engine/render/model.h"
#include "fl_objects/base_avatar.h"
#include "fl_objects/camera.h"
#include "fl_objects/sun_light.h"
#include "fl_objects/world_scene.h"
#include "fl_sfx/cooker_fx.h"
#include "fl_sfx/fish_fight_fx.h"
#include "fl_sfx/particle_data.h"
#include "fl_sfx/rod_trace.h"
#include "fl_sfx/shadow_texture.h"
#include "fl_sfx/snow.h"
#include "fl_sfx/sprite_effect.h"
#include "fl_sfx/street_lamp_fx.h"

namespace fc::sfx {

namespace ob = fc::objects;

ob::Vec3 avatar_effect_anchor(const ob::BaseAvatar* body, const render::Matrix& world) {
  float node_y = world.m[3][1];
  if (body && body->body()) {
    const int id = body->dummy(ob::BaseAvatar::kDumHair);
    if (id >= 0) {
      const render::Matrix n = render::to_matrix(body->body()->node_matrix(static_cast<std::uint32_t>(id))) * world;
      node_y = n.m[3][1];
    }
  }
  return {world.m[3][0], world.m[3][1] + node_y, world.m[3][2]};
}

struct WorldEffects::Impl {
  Env env;
  ParticleData data;
  CookerFx cooker;
  StreetLampFx lamps;
  ShadowTexture shadow;
  bool shadow_on = true;
  bool cooker_on = true;  // debug: `fx cookerfx on|off`
  FishFightFx fight;
  std::function<FightSource()> fight_source;  // the G4c seam
  int external_particles = 0;                 // drawn from the source last frame
  Snow snow;
  RodTrace trace;
  std::string rod_path;
  WorldSpriteEffects sprites;
  std::vector<std::string> warnings;

  Frame f;  // the last frame's inputs
  const ob::FLCamera* camera = nullptr;
  std::function<void(render::FfpDevice&)> casters;
  int lightmap = -1;
  // per-frame counters (probe)
  int cooker_draws = 0, sprite_draws = 0, shadow_renders = 0, trace_draws = 0, fight_draws = 0, snow_draws = 0;
};

WorldEffects::WorldEffects() : d_(std::make_unique<Impl>()) {}
WorldEffects::~WorldEffects() = default;

const std::vector<std::string>& WorldEffects::warnings() const { return d_->warnings; }

bool WorldEffects::create(const Env& env) {
  Impl& d = *d_;
  d.env = env;
  if (!env.vfs) return false;
  bool ok = d.data.load(env.device, *env.vfs);  // FLParticleData
  for (const auto& w : d.data.warnings()) d.warnings.push_back(w);
  d.cooker.init(d.data);
  if (!d.lamps.create(env.device, *env.vfs, env.map, env.wall_time)) {
    d.warnings.push_back("missing street-lamp light map");
    ok = false;
  }
  if (!d.fight.create(env.device, *env.vfs, &d.data)) {
    d.warnings.push_back("missing FGTWAVE texture");
    ok = false;
  }
  if (env.device) {
    std::string err;
    if (!d.shadow.create(env.device, err)) d.warnings.push_back("shadow texture: " + err);
  }
  d.sprites.init(env.device, env.vfs, env.effects);
  return ok;
}

void WorldEffects::set_rod_model(const std::string& rod_model_path) {
  Impl& d = *d_;
  if (rod_model_path == d.rod_path) return;
  d.rod_path = rod_model_path;
  if (rod_model_path.empty() || !d.env.vfs) {
    d.trace = RodTrace{};
    return;
  }
  d.trace.load(*d.env.vfs, rod_model_path);
}

void WorldEffects::set_fight_source(std::function<FightSource()> source) { d_->fight_source = std::move(source); }

void WorldEffects::fish_hooked(int fish_id, int group, int rank) { d_->fight.set_fish(fish_id, group, rank); }

void WorldEffects::update(const Frame& f) {
  Impl& d = *d_;
  d.f = f;
  d.lightmap = f.lamps_on ? objects::lamp_lightmap_index(f.clock) : -1;
  d.shadow.set_clock(f.clock);
  d.cooker.update(f.dt);
  d.lamps.update(f.dt, f.lamps_on);
  if (f.fish_id >= 0) d.fight.set_fish(f.fish_id, f.fish_group, f.fish_rank);
  // FLFish (seated), while the fish is hooked (A-X1-03); with the G4c source
  // only the debug `fx fight` record runs here.
  if (f.seated && ((f.fish_hooked && !d.fight_source) || d.fight.forced())) {
    d.fight.update(f.dt, f.fish, f.wall_time);
  } else if (d.fight.active() || d.fight.rings() > 0) {
    d.fight.stop();
  }
  d.snow.update(f.dt, f.avatar.x, f.avatar.z);
  if (f.seated && f.line_mode == 1 && f.rod_fl) d.trace.update(*f.rod_fl, f.dt);  // case 1
  d.sprites.update(f.dt, f.anchor);
}

void WorldEffects::install(ob::WorldScene& world, const ob::FLCamera& camera,
                           std::function<void(render::FfpDevice&)> casters) {
  Impl& d = *d_;
  d.camera = &camera;
  d.casters = std::move(casters);
  d.lamps.reset_frame_stats();
  world.before_terrain = [this, &world](render::FfpDevice& dev) {
    Impl& i = *d_;
    // when the shadow surface exists, from the last frame's tiles.
    ob::Terrain& t = world.terrain_mut();
    if (i.shadow_on && i.shadow.valid() &&
        i.shadow.render(dev, *i.camera, world.sun().direction(), visible_extent(t), i.casters)) {
      t.set_shadow(i.shadow.texture(), i.shadow.matrices().tex);
      ++i.shadow_renders;
    } else {
      t.set_shadow(nullptr, render::Matrix{});
    }
  };
  world.after_avatars = [this, &world](render::FfpDevice& dev) {
    Impl& i = *d_;
    if (world.lamps_on()) i.lamps.draw_moths(dev, world.terrain(), i.camera->eye());
  };
  world.draw_cooker = [this](render::FfpDevice& dev, const render::Matrix& m) {
    if (!d_->cooker_on) return;
    d_->cooker.draw(dev, m);
    ++d_->cooker_draws;
  };
  world.sorted_extra = [this](std::vector<ob::WorldScene::SortedExtra>& out) {
    Impl& i = *d_;
    std::vector<WorldSpriteEffects::Sorted> s;
    i.sprites.sorted(i.camera->eye(), s);
    const render::Matrix view = i.camera->view();
    for (const auto& e : s) {
      const int idx = e.index;
      out.push_back({e.dist_sq, [this, idx, view](render::FfpDevice& dev) {
                       d_->sprites.draw_one(dev, idx, view);
                       ++d_->sprite_draws;
                     }});
    }
  };
}

void WorldEffects::uninstall(ob::WorldScene& world) {
  world.before_terrain = nullptr;
  world.after_avatars = nullptr;
  world.draw_cooker = nullptr;
  world.sorted_extra = nullptr;
  d_->casters = nullptr;
}

bool WorldEffects::begin_avatar(render::FfpDevice& dev, const ob::Vec3& pos) {
  Impl& d = *d_;
  if (!d.camera) return false;
  return d.lamps.begin_avatar(dev, d.camera->view(), pos, d.lightmap, d.f.lamps_on);
}

void WorldEffects::end_avatar(render::FfpDevice& dev) { d_->lamps.end_avatar(dev); }

void WorldEffects::draw_late(render::FfpDevice& dev) {
  Impl& d = *d_;
  if (!d.f.seated) return;
  if (d.fight_source) {
    const FightSource src = d.fight_source();
    d.fight.draw_external(dev, src);
    d.external_particles = 0;
    for (const auto& p : src.systems) d.external_particles += p.system ? p.system->count() : 0;
    if (!src.systems.empty() || !src.rings.empty()) ++d.fight_draws;
  }
  d.fight.draw(dev);
  if (d.fight.active() || d.fight.rings() > 0) ++d.fight_draws;
}

void WorldEffects::draw_overlay(render::FfpDevice& dev) {
  Impl& d = *d_;
  if (d.snow.on()) {
    d.snow.draw(dev);
    ++d.snow_draws;
  }
  if (d.f.seated && d.f.line_mode == 1 && d.trace.live() >= 2) {
    d.trace.draw(dev);
    ++d.trace_draws;
  }
}

bool WorldEffects::play_effect(int row, std::int32_t owner) {
  std::string why;
  const auto r = d_->sprites.play(row, owner, &why);
  if (r == WorldSpriteEffects::PlayResult::kStarted) {
    log::linef("Effect {} on {}", row, owner);
    return true;
  }
  if (r != WorldSpriteEffects::PlayResult::kScreenSpace) log::linef("Effect {} not played: {}", row, why);
  return false;
}

void WorldEffects::level_up(std::int32_t owner) {
  play_effect(8, owner);
  play_effect(9, owner);
}

void WorldEffects::weather(int type, int value) {
  Impl& d = *d_;
  if (type < 4 || type > 6) return;  // 7 = fog (R3 / G6)
  if (value == 1) {
    if (d.env.vfs) d.snow.start(d.env.device, *d.env.vfs);
  } else {
    d.snow.stop();
  }
}

bool WorldEffects::act(std::string_view args, std::string& error) {
  Impl& d = *d_;
  std::vector<std::string> w;
  std::istringstream in{std::string(args)};
  for (std::string s; in >> s;) w.push_back(s);
  auto num = [](const std::string& s, int& v) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
  };
  if (w.empty()) {
    error = "fx: missing verb";
    return false;
  }
  if (w[0] == "effect" && w.size() >= 3) {  // fx effect <row> <owner>
    int row = 0, owner = 0;
    if (!num(w[1], row) || !num(w[2], owner)) {
      error = "fx effect <row> <owner id>";
      return false;
    }
    if (!play_effect(row, owner)) {
      error = "effect row " + w[1] + " did not start (screen-space or failed)";
      return false;
    }
    return true;
  }
  if (w[0] == "levelup" && w.size() >= 2) {
    int owner = 0;
    if (!num(w[1], owner)) {
      error = "fx levelup <owner id>";
      return false;
    }
    level_up(owner);
    return true;
  }
  if (w[0] == "fight") {  // fx fight <index 0..13> [group 1..5] | fx fight off
    if (w.size() >= 2 && w[1] == "off") {
      d.fight.stop();
      return true;
    }
    int idx = 0, group = 3;
    if (w.size() < 2 || !num(w[1], idx) || (w.size() > 2 && !num(w[2], group))) {
      error = "fx fight <index> [group] | fx fight off";
      return false;
    }
    d.fight.force(idx, group);
    return true;
  }
  if (w[0] == "snow" && w.size() >= 2) {
    weather(4, w[1] == "on" ? 1 : 0);
    if (w[1] == "on" && !d.snow.on()) {
      error = "snow did not start";
      return false;
    }
    return true;
  }
  if (w[0] == "dump") {  // the probe into the log
    log::line("fx: " + json().dump());
    return true;
  }
  if (w[0] == "cookerfx" && w.size() >= 2) {
    d.cooker_on = w[1] == "on";
    return true;
  }
  if (w[0] == "shadow" && w.size() >= 2) {
    d.shadow_on = w[1] == "on";
    return true;
  }
  error = "fx: unknown command '" + std::string(args) + "'";
  return false;
}

nlohmann::json WorldEffects::json() const {
  const Impl& d = *d_;
  nlohmann::json cook_pos = nlohmann::json::array();
  if (d.cooker.ready()) {
    for (const auto& p : d.cooker.system(0).particles()) {
      cook_pos.push_back({p.position.x, p.position.y, p.position.z});
      if (cook_pos.size() >= 4) break;
    }
  }
  return {{"cooker", {{"draws", d.cooker_draws}, {"live", {d.cooker.live(0), d.cooker.live(1), d.cooker.live(2)}},
                      {"sample", cook_pos}}},
          {"lamps", {{"moths", d.lamps.moths_drawn()}, {"lamps_with_moths", d.lamps.lamps_with_moths()},
                     {"lit_avatars", d.lamps.lit_avatars()}, {"lightmap", d.lightmap}}},
          {"shadow", {{"on", d.shadow_on && d.shadow.valid()}, {"renders", d.shadow_renders},
                      {"grey", d.shadow.grey() & 0xFF}}},
          {"fight", [&d] {
             nlohmann::json j = d.fight.json();
             j["source"] = d.fight_source ? "g4c" : "x1";
             j["external_particles"] = d.external_particles;
             j["draws"] = d.fight_draws;
             return j;
           }()},
          {"snow", {{"on", d.snow.on()}, {"live", d.snow.live()}, {"draws", d.snow_draws}}},
          {"trace", [&d] {
             nlohmann::json t = {{"enabled", d.trace.enabled()}, {"live", d.trace.live()}, {"count", d.trace.count()},
                                 {"clip", d.trace.clip_entry()}, {"updates", d.trace.updates()}, {"draws", d.trace_draws}};
             if (d.trace.count() > 0) {
               const RodTrace::Segment& s = d.trace.segment(d.trace.count() - 1);
               t["last"] = {{"p0", {s.p0.x, s.p0.y, s.p0.z}}, {"p1", {s.p1.x, s.p1.y, s.p1.z}}, {"alpha", s.alpha0},
                            {"life", s.life}};
             }
             return t;
           }()},
          {"sprites", d.sprites.json()},
          {"sprite_draws", d.sprite_draws},
          {"warnings", d.warnings}};
}

}  // namespace fc::sfx
