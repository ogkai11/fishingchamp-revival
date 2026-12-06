#include "fl_objects/fish_model.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <format>

#include "engine/core/log.h"
#include "fl_data/item_manager.h"
#include "fl_objects/avatar_model_mng.h"

namespace fc::objects {
namespace {

bool iequals(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
  }
  return true;
}

render::Matrix to_render(const aqua::Mat4& a) {
  render::Matrix r;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) r.m[i][j] = a.m[static_cast<std::size_t>(i * 4 + j)];
  return r;
}

}  // namespace

float fish_model_scale(int fish_id, float size, bool main_game) {
  // FLApp and fish 0x44 -> size * 0.04; otherwise size * 0.01.
  if (main_game && fish_id == kFishScale44) return size * kFishModelScale44;
  return size * kFishModelScale;
}

const char* fish_hold_clip(int group, int fish_id) {
  switch (group) {
    case 1: return "001";
    case 2:
    case 3: return "002";
    case 4:
    case 5: return fish_id == kFishSpecialClip ? "004" : "003";
    default: return nullptr;
  }
}

aqua::Mat4 fish_hold_matrix(const FishHold& h, bool* bad_group) {
  if (bad_group) *bad_group = false;
  aqua::Mat4 m = aqua::Mat4::identity();
  // z*z + y*y + x*x in that order.
  const float d = 1.0f * h.dir.z + 0.0f * h.dir.y + 0.0f * h.dir.x;
  const float a = std::acos(d);                    // _CIacos
  const float s = 1.0f * h.dir.x - 0.0f * h.dir.z;  // [+10]
  aqua::Vec3 pos;                                  // [+14..1C], zero
  auto yaw = [&](float pos_angle, float neg_angle) {
    if (s > 0.0f) m.rotate_about_own_axis(1, pos_angle);
    else if (s != 0.0f) m.rotate_about_own_axis(1, neg_angle);
  };
  switch (h.group) {
    case 1:
      yaw(a, -a);
      m.rotate_about_own_axis(2, kFishHoldRoll1);
      pos = h.pos;
      pos.y = pos.y + h.lift;
      break;
    case 2:
    case 3: {
      yaw(a, -a);
      m.rotate_about_own_axis(0, kFishHoldHalfPi);
      // u = (0, -(dummy.z * scale), 0); - u.
      const aqua::Vec3 u{0.0f, -(h.dummy.z * h.scale), 0.0f};
      pos = aqua::sub(h.pos, u);
      break;
    }
    case 4: {
      yaw(a + kFishHoldHalfPi, kFishHoldHalfPi - a);
      m.rotate_about_own_axis(2, kFishHoldHalfPi);
      const aqua::Vec3 back = aqua::scale(aqua::neg(aqua::normalize(h.dir)), kFishHoldDist4);
      pos = aqua::add(h.pos, back);
      pos.y = pos.y + h.lift;
      break;
    }
    case 5: {
      yaw(a + kFishHoldHalfPi, kFishHoldHalfPi - a);
      const aqua::Vec3 back = aqua::scale(aqua::neg(aqua::normalize(h.dir)), kFishHoldDist5);
      pos = aqua::add(h.pos, back);
      break;
    }
    default:
      if (bad_group) *bad_group = true;  // FLFish.cpp(0x34C): ERROR
      break;
  }
  m.set_translation(pos);
  const aqua::Mat4 sc = aqua::Mat4::scaling(h.scale, h.scale, h.scale);
  return aqua::mul(sc, m);                                         // S x M
}

bool FishModel::load(AvatarModelMng& models, ID3D11Device* device, const data::FishRecord* rec, int fish_id,
                     float size, int group, bool main_game) {
  unload();
  fish_id_ = fish_id;
  hold_.group = group;
  updates_ = 0;
  // the folder, + FISH when (always 1 here).
  std::string path = kFishModelDir;
  if (rec) path += rec->mesh;
  std::string err;
  auto res = rec ? models.load_resource(path, err) : nullptr;
  auto inst = std::make_unique<render::ModelInstance>();
  if (!res || !inst->create(device, res, err)) {
    log::linef("FLFish.cpp(0x15B): ERROR: {} - Load Fish FAILED! {}", path, err);
    return false;
  }
  model_ = std::move(inst);
  // the first node named "dummy01" (_stricmp) -> id.
  dummy_node_ = 0;
  for (const auto& n : model_->model().nodes) {
    if (iequals(n.name, "dummy01")) {
      dummy_node_ = static_cast<int>(n.id);
      break;
    }
  }
  hold_.scale = fish_model_scale(fish_id, size, main_game);
  if (const char* clip = fish_hold_clip(group, fish_id)) {
    if (!model_->set_animation(clip, true)) log::linef("FLFish: {} has no clip \"{}\"", path, clip);
  }
  // the current clip's (looping), set_animation(..., true) above.
  if (group == 1) {
    hold_.lift = kFishLiftGroup1;
  } else if (group == 4 || group == 5) {
    // the model box (bound object) through Scale
    // (max.x - min.x) * 0.3. The box is the min/max of the mesh vertices (as A-L1-06).
    bool any = false;
    float lo = 0.0f, hi = 0.0f;
    for (const auto& mesh : model_->model().meshes) {
      for (const auto& g : mesh.groups) {
        for (std::size_t i = 0; i + 2 < g.positions.size(); i += 3) {
          const float x = g.positions[i] * hold_.scale;
          if (!any) lo = hi = x, any = true;
          lo = std::min(lo, x), hi = std::max(hi, x);
        }
      }
    }
    hold_.lift = (hi - lo) * kFishLiftBoxFactor;
  }
  log::linef("FLFish lifted (0x437A50): {} fish {} group {} scale {:.3f} clip {} dummy01 node {}", path, fish_id,
             group, hold_.scale, fish_hold_clip(group, fish_id) ? fish_hold_clip(group, fish_id) : "-", dummy_node_);
  return true;
}

void FishModel::unload() {
  model_.reset();
  play_once_ = false;
}

void FishModel::set_play_once(bool on) {
  play_once_ = on;
  if (on && model_) model_->set_animation("005", false);
}

bool FishModel::update(float dt) {
  if (!model_) return false;
  model_->advance(dt * assets::i3d::kFramesPerSecond);
  // Groups 2/3: the node model-space translation (id * 0x44).
  if (hold_.group == 2 || hold_.group == 3) {
    const render::Matrix nm = render::to_matrix(model_->node_matrix(static_cast<std::uint32_t>(dummy_node_)));
    hold_.dummy = {nm.m[3][0], nm.m[3][1], nm.m[3][2]};
  }
  bool bad = false;
  world_ = to_render(fish_hold_matrix(hold_, &bad));
  if (bad) log::linef("FLFish.cpp(0x34C): ERROR: {}", hold_.group);
  model_->set_world(world_);  // on model
  ++updates_;
  if (play_once_ && !model_->playing()) {
    unload();
    return false;
  }
  return true;
}

void FishModel::draw(render::FfpDevice& dev) const {
  if (!model_) return;
  model_->draw(dev);
  ++draws_;
}

}  // namespace fc::objects
