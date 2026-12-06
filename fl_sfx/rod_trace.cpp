#include "fl_sfx/rod_trace.h"

#include <algorithm>
#include <cctype>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/log.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "engine/render/model.h"
#include "fl_sfx/particle_draw.h"

namespace fc::sfx {

using namespace render::d3d9;
namespace ob = fc::objects;

namespace {

constexpr const char* kTraceCpp = "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_SFX\\FLRodTrace.cpp";

bool iequals(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
  }
  return true;
}

std::int32_t ftol(float v) { return static_cast<std::int32_t>(v); }

}  // namespace

bool RodTrace::load(const assets::Vfs& vfs, const std::string& rod_model_path) {
  enabled_ = false;
  reset();
  std::string path = rod_model_path;
  const auto dot = path.find_last_of('.');
  if (dot == std::string::npos) return false;
  path = path.substr(0, dot) + ".ref";  // "%s%s.ref"
  std::vector<std::uint8_t> bytes;
  std::string err;
  if (!vfs.read_loose(path, bytes, err) || !assets::parse_ref(bytes, ref_, err)) {
    log::linef("D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_OBJECTS\\FLPlayerRod.cpp(0x1D2): {} {}", path, err);
    return false;
  }
  enabled_ = true;
  return true;
}

void RodTrace::reset() {
  overflow_logged_ = false;
  count_ = 0;
  first_ = 0;
  for (Segment& s : seg_) {
    s.life = kLife;
    s.alpha0 = 0;
    s.alpha1 = 0;
  }
}

bool RodTrace::vertex_position(const render::ModelInstance& model, const std::string& node, std::uint32_t group,
                               std::uint32_t vertex, ob::Vec3& out) {
  for (const auto& slot : model.meshes()) {
    const auto& mesh = slot.res->model().meshes[static_cast<std::size_t>(slot.mesh)];
    if (!iequals(node, mesh.name)) continue;
    for (std::size_t gi = 0; gi < mesh.groups.size(); ++gi) {
      const auto& g = mesh.groups[gi];
      if (g.id != group) continue;
      if (slot.skinned && gi < slot.skinned_vertices.size()) {
        const auto& v = slot.skinned_vertices[gi];
        if (vertex >= v.size()) return false;
        out = {v[vertex].x, v[vertex].y, v[vertex].z};
        return true;
      }
      if (vertex >= g.vertex_count()) return false;
      out = {g.positions[vertex * 3], g.positions[vertex * 3 + 1], g.positions[vertex * 3 + 2]};
      return true;
    }
  }
  return false;
}

void RodTrace::update(const render::ModelInstance& rod, float dt) {
  if (!enabled_) return;
  // the current clip name against the three .ref clips.
  const auto* clip = rod.clip();
  clip_entry_ = -1;
  if (!clip) return;
  for (int i = 0; i < static_cast<int>(assets::kRefClipCount); ++i) {
    if (iequals(clip->name, ref_.clips[static_cast<std::size_t>(i)].clip)) {
      clip_entry_ = i;
      break;
    }
  }
  if (clip_entry_ < 0) return;
  ++updates_;
  const auto& c = ref_.clips[static_cast<std::size_t>(clip_entry_)];
  const float start = static_cast<float>(c.frame_start), end = static_cast<float>(c.frame_end);
  if (count_ > kSegments - 1) {
    count_ = kSegments - 1;
    // a plain Print of the source line (no error tag), every frame in the original;
    // logged once per rod here (A-X1-12).
    if (!overflow_logged_) log::linef("{}(0x31) rod trace full ({} segments)", kTraceCpp, kSegments - 1);
    overflow_logged_ = true;
  }
  frame_ = rod.clip_time().frame;
  if (static_cast<float>(ftol(frame_)) < start) return;
  for (int i = first_; i < count_; ++i) {
    Segment& s = seg_[static_cast<std::size_t>(i)];
    s.life = s.life - dt;
    s.alpha0 = s.alpha0 - ftol(dt * kFadeRate);
    if (s.alpha0 < 0) s.alpha0 = 0;
    if (s.life < 0.0f) ++first_;
  }
  if (!(frame_ <= end)) return;
  accum_ = dt + accum_;
  if (first_ + 2 < count_) {
    if (accum_ < kMinGap) {
      --count_;
    } else {
      accum_ = 0;
    }
  }
  bool ok = true;
  Segment& s = seg_[static_cast<std::size_t>(count_)];
  for (int k = 0; k < 2; ++k) {
    const auto& p = ref_.points[static_cast<std::size_t>(k)];
    ob::Vec3 v;
    if (!vertex_position(rod, p.node, p.submesh, p.vertex, v)) {
      log::linef("{}(0x6F): ERROR: Rod trace point not found ({} {} {})", kTraceCpp, p.node, p.submesh, p.vertex);
      ok = false;
      continue;
    }
    const ob::Vec3 w = ob::transform_coord(v, rod.world());
    (k == 0 ? s.p0 : s.p1) = w;
  }
  float t = (frame_ - start) / (end - start);
  if (!(t <= 1.0f)) t = 1.0f;
  s.alpha0 = ftol(t * 255.0f);
  if (ok) ++count_;
}

void RodTrace::draw(render::FfpDevice& dev) const {
  if (count_ - first_ < 2) return;
  dev.set_transform(ts::WORLD, render::Matrix{});
  dev.set_render_state(rs::LIGHTING, 0);
  dev.set_render_state(rs::ALPHABLENDENABLE, 1);
  dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
  dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::DIFFUSE);
  dev.set_render_state(rs::CULLMODE, cull::NONE);
  dev.set_texture(0, nullptr);
  dev.set_fvf(fvf::XYZ | fvf::DIFFUSE);
  auto col = [](std::int32_t a) { return (static_cast<std::uint32_t>(a) << 24) | kColor; };
  for (int i = first_ + 1; i < count_; ++i) {
    const Segment& a = seg_[static_cast<std::size_t>(i - 1)];
    const Segment& b = seg_[static_cast<std::size_t>(i)];
    const PointVertex v[4] = {{a.p1.x, a.p1.y, a.p1.z, col(a.alpha1)},
                              {a.p0.x, a.p0.y, a.p0.z, col(a.alpha0)},
                              {b.p1.x, b.p1.y, b.p1.z, col(b.alpha1)},
                              {b.p0.x, b.p0.y, b.p0.z, col(b.alpha0)}};
    dev.draw_primitive_up(pt::TRIANGLESTRIP, 2, v, sizeof(PointVertex));
  }
  dev.set_render_state(rs::CULLMODE, cull::CCW);
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
}

}  // namespace fc::sfx
