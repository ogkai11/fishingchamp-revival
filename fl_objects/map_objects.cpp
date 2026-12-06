#include "fl_objects/map_objects.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "engine/assets/i3d.h"
#include "engine/core/log.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"

namespace fc::objects {
namespace {

using namespace render::d3d9;
namespace fa = fc::assets;

constexpr const char* kLoadMapCpp =
    "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_MAIN\\Procedure\\LoadMap.cpp";
constexpr float kDrawDistanceSq = 7000.0f;

std::string lower_ascii(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}

bool box_in_frustum(const render::Bounds& b, const std::array<Plane, 6>& f) {
  for (const Plane& p : f) {
    const Vec3 c{p.a >= 0 ? b.max[0] : b.min[0], p.b >= 0 ? b.max[1] : b.min[1], p.c >= 0 ? b.max[2] : b.min[2]};
    if (p.distance(c) < 0) return false;
  }
  return true;
}

// slab test of the ray o + t d against the box; tnear out.
bool ray_box(const float mn[3], const float mx[3], const Vec3& o, const Vec3& d, float& tnear) {
  float tmin = -3.4028235e+38f, tmax = 3.4028235e+38f;
  const float of[3] = {o.x, o.y, o.z}, df[3] = {d.x, d.y, d.z};
  for (int i = 0; i < 3; ++i) {
    if (df[i] == 0.0f) {
      if (of[i] < mn[i] || mx[i] < of[i]) return false;
    } else {
      float t1 = (mn[i] - of[i]) / df[i], t2 = (mx[i] - of[i]) / df[i];
      if (t2 < t1) std::swap(t1, t2);
      if (tmin < t1) tmin = t1;
      if (t2 < tmax) tmax = t2;
      if (tmax < tmin) return false;
      if (tmax < 0.0f) return false;
    }
  }
  tnear = tmin;
  return true;
}

}  // namespace

bool MapObjects::create(ID3D11Device* device, render::TextureCache& cache, const fa::Vfs& vfs,
                        const fa::FlmMap& map, std::string& error) {
  objects_.clear();
  models_.clear();
  cookers_.clear();
  cache.set_color_key_mode(false);  // at the start of the list
  for (const fa::FlmObject& o : map.objects) {
    MapObject mo;
    mo.index = o.index;
    mo.flags = o.flags;
    mo.anim_npc = o.role == fa::FlmObjectRole::AnimNpc;
    mo.model = o.model;
    mo.position = {o.matrix[12], o.matrix[13], o.matrix[14]};
    const std::string key = lower_ascii(o.model);
    std::shared_ptr<render::ModelResource> res;
    if (auto it = models_.find(key); it != models_.end()) {
      res = it->second;  // _stricmp hit -> copy of the loaded model
    } else {
      cache.set_color_key_mode(o.b14d != 0);
      const std::string rel = std::string(fa::kMapObjectDir) + o.subdir + o.model;
      std::vector<std::uint8_t> bytes;
      std::string e;
      auto model = std::make_shared<fa::i3d::Model>();
      if (!vfs.read_loose(rel, bytes, e) || !fa::i3d::parse_i3d(bytes, *model, e)) {
        fc::log::linef("{}({}): ERROR: {} - Load Object FAILED in ReadObjectList()", kLoadMapCpp, 0x245, rel);
        warnings_.push_back("missing model " + rel + ": " + e);
        ++missing_models_;
        models_[key] = nullptr;
      } else {
        res = std::make_shared<render::ModelResource>();
        if (!res->create(device, cache, model, rel, e)) {
          error = e;
          return false;
        }
        for (const std::string& w : res->warnings()) warnings_.push_back(w);
        models_[key] = res;
      }
    }
    if (res) {
      mo.inst = std::make_unique<render::ModelInstance>();
      std::string e;
      if (!mo.inst->create(device, res, e)) {
        error = e;
        return false;
      }
      render::Matrix w;
      for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) w.m[r][c] = o.matrix[static_cast<std::size_t>(r * 4 + c)];
      mo.inst->set_world(w);
      if (mo.inst->has_animation_set()) {
        // ASSUMPTION A-R3-07: a map model with clips shows the start frame of its first clip
        // until something plays a clip (the loader's initial pose was not traced).
        mo.inst->set_animation_index(0, false);
        mo.inst->advance(0);
      }
      mo.inst->bounds(mo.bounds);
      if (!mo.bounds.empty()) {
        float d2 = 0;
        float c[3];
        for (int i = 0; i < 3; ++i) {
          c[i] = (mo.bounds.min[i] + mo.bounds.max[i]) * 0.5f;
          const float h = (mo.bounds.max[i] - mo.bounds.min[i]) * 0.5f;
          d2 += h * h;
        }
        mo.centre = {c[0], c[1], c[2]};
        mo.radius = std::sqrt(d2);
      } else {
        mo.centre = mo.position;
      }
      if (mo.anim_npc) mo.inst->set_animation_index(-1, false);  // no clip until picks one
    }
    if (o.role == fa::FlmObjectRole::Cooker) cookers_.push_back(static_cast<int>(objects_.size()));
    objects_.push_back(std::move(mo));
  }
  return true;
}

int MapObjects::instance_count() const {
  int n = 0;
  for (const MapObject& o : objects_) n += o.inst != nullptr;
  return n;
}

// (state < 1 branch)
void MapObjects::update(MsvcRand& rng) {
  static constexpr const char* kIdle[3] = {"IA001", "IA002", "IA003"};  // 0xB80/0xBA0
  for (int i : anim_visible_) {
    MapObject& o = objects_[static_cast<std::size_t>(i)];
    if (!o.inst || o.inst->playing()) continue;
    const int clips = static_cast<int>(o.inst->animation_model()->clips.size());
    if (clips <= 0) continue;
    const int r = rng.rand() % clips;
    if (o.inst->set_animation(kIdle[r == 1 ? 1 : r == 2 ? 2 : 0], false)) ++o.clip_starts;
  }
}

int MapObjects::fade_test(const MapObject& o, const Vec3& eye, const Vec3& avatar) const {
  const Vec3 d = avatar - eye;
  // squared distance from the centre to the line, -1 when above the radius value.
  const Vec3 ec = o.centre - eye;
  const float t = dot(d, ec) / dot(d, d);
  const Vec3 closest = eye + d * t;
  float dist_sq = length_sq(o.centre - closest);
  if (o.radius < dist_sq) dist_sq = -1.0f;
  if (dist_sq < 0.0f) return 0;
  float tnear = 0;
  if (!ray_box(o.bounds.min, o.bounds.max, eye, d, tnear)) return 0;
  const Vec3 hit = eye + d * tnear;
  const float hit_sq = length_sq(eye - hit);
  if (length_sq(eye - avatar) < hit_sq) return 0;
  return dist_sq <= o.radius * 0.2f ? 5 : 3;
}

void MapObjects::draw(render::FfpDevice& dev, const std::array<Plane, 6>& frustum, const Vec3& eye,
                      const Vec3& avatar, float dt, bool cull, std::vector<FadedObject>& faded) {
  drawn_ = 0;
  queued_groups_ = 0;
  queue_.clear();
  anim_visible_.clear();
  for (MapObject& o : objects_) {
    o.visible = false;
    o.fade = 0;
  }
  for (std::size_t i = 0; i < objects_.size(); ++i) {
    MapObject& o = objects_[i];
    if (!o.inst) continue;
    if (cull) {
      if (!box_in_frustum(o.bounds, frustum)) continue;
      if (kDrawDistanceSq < length_sq(o.centre - eye)) continue;
    }
    o.visible = true;
    if (o.anim_npc) {
      o.inst->advance(dt * 30.0f);
      if (o.inst->clip()) o.frames_played += dt * 30.0f;
      anim_visible_.push_back(static_cast<int>(i));
    }
    if ((o.flags & fa::flm_flag::kTall) != 0) {
      const int f = fade_test(o, eye, avatar);
      if (f > 0 && f < 7) {
        o.fade = f;
        faded.push_back({&o, length_sq(eye - o.position), f});
        ++drawn_;
        continue;
      }
    }
    // one queue item per group of every mesh node.
    const auto slots = static_cast<int>(o.inst->meshes().size());
    for (int s = 0; s < slots; ++s) {
      const int groups = o.inst->group_count(s);
      for (int g = 0; g < groups; ++g) {
        const auto& slot = o.inst->meshes()[static_cast<std::size_t>(s)];
        const render::ManagedTexture* tex = slot.res->group_texture(slot.mesh, g);
        queue_.push_back({tex ? tex->serial : 0u, &o, s, g});
      }
    }
    ++drawn_;
  }
  // sort by the texture (item +8); draw.
  std::stable_sort(queue_.begin(), queue_.end(), [](const QueueItem& a, const QueueItem& b) { return a.key < b.key; });
  for (const QueueItem& q : queue_) q.object->inst->draw_group(dev, q.slot, q.group);
  queued_groups_ = static_cast<int>(queue_.size());
}

void MapObjects::draw_faded(render::FfpDevice& dev, const FadedObject& f) {
  dev.set_render_state(rs::ALPHABLENDENABLE, 1);
  dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
  dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::MODULATE);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TFACTOR);
  dev.set_texture_stage_state(0, tss::ALPHAARG2, ta::TEXTURE);
  const std::uint32_t a = f.fade == 3 ? 0x7Fu : f.fade == 5 ? 0x33u : 0u;
  dev.set_render_state(rs::TEXTUREFACTOR, (a << 24) | 0xFFFFFFu);
  f.object->inst->draw(dev, 0x32);  // texture manager during the draw
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::DISABLE);
}

}  // namespace fc::objects
