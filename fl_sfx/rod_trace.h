// The rod trail of the cast (phase X1): FLRodTrace (FL_SFX\FLRodTrace.cpp) inside
// FLPlayerRod, fed by the .ref file next to the animated FL rod (A6, docs/formats/ref.md).
//
// ctor / reset: count, first, 50 segments of 0x24
//      bytes: +0 life 0.8 (0x3F4CCCCD), +4 alpha (P0), +8 alpha (P1, never written:
//      0), P0, P1; fade rate 319.0 (0x439F6000) alpha units per second.
// case 1 (line mode 1, the cast): trace on (the .ref loaded)
//      and the FL rod's clip name equals one of the three .ref clips (_stricmp) ->
// count > 49 -> 49 (logged); frame = the rod's clip frame
//      ftol(frame) < start -> nothing. Every live segment: life -= dt, alpha -= ftol(dt * 319)
//      (not below 0), life < 0 -> first++. While frame <= end: accum += dt; with more than two
//      live segments a new one closer than 0.015 s to the last replaces it (count--), else
//      accum = 0; segment[count] = the two points (vertex `vertex` of group `submesh` of mesh
//      node `node`, the model-space vertex, times the model world), alpha =
//      ftol(min((frame - start) / (end - start), 1) * 255); count++ when both points exist.
// (FLBaseAvatar while line mode 1, from the
//      MainGame render after the HUD and the screen effects): with at least 2 live segments:
//      (sound 0xB once, when the cast flag is set and fewer than 5 are live: G4a's
//      sounds) WORLD = I, LIGHTING 0, blend SRCALPHA / INVSRCALPHA, stage 0 alpha = DIFFUSE,
//      CULLMODE NONE, no texture, FVF 0x42; per segment pair a 2-triangle strip
//      (P1[i], P0[i], P1[i+1], P0[i+1]) with colour alpha << 24 |; then CULLMODE CCW,
//      LIGHTING 1, no blend. The segment lives are set only by the reset (rod dtor), so
//      after 0.8 s of trail they all stay expired until the next rod, and the list (never shrunk)
//      is full after about two and a half casts: from then on no trail is drawn (kept, A-X1-12).
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>

#include "engine/assets/ref.h"
#include "fl_objects/le3d_math.h"

namespace fc::assets {
class Vfs;
}
namespace fc::render {
class FfpDevice;
class ModelInstance;
}  // namespace fc::render

namespace fc::sfx {

class RodTrace {
 public:
  static constexpr int kSegments = 50;
  static constexpr float kLife = 0.8f;            // 0x3F4CCCCD
  static constexpr float kFadeRate = 319.0f;
  static constexpr float kMinGap = 0.015f;
  static constexpr std::uint32_t kColor = 0xA5DAFF;

  struct Segment {
    float life = kLife;
    std::int32_t alpha0 = 0;      // (P0's vertex alpha)
    std::int32_t alpha1 = 0;      // (P1's vertex alpha: never written)
    objects::Vec3 p0, p1;
  };

  // the .ref of the FL rod model `rod_model_path` ("...\C01_FL001.i3d" ->
  // "...\C01_FL001.ref", loose file). False (trace off) when it does not load.
  bool load(const assets::Vfs& vfs, const std::string& rod_model_path);
  bool enabled() const { return enabled_; }
  void reset();

  // (call while the line mode is 1).
  void update(const render::ModelInstance& rod, float dt);
  void draw(render::FfpDevice& dev) const;

  int count() const { return count_; }
  int first() const { return first_; }
  int live() const { return count_ - first_; }
  const Segment& segment(int i) const { return seg_[static_cast<std::size_t>(i)]; }
  int clip_entry() const { return clip_entry_; }
  int updates() const { return updates_; }

  // the model-space position of vertex `vertex` of group id `group` of the mesh
  // node named `node` (the CPU copy: skinned nodes give the deformed vertex).
  static bool vertex_position(const render::ModelInstance& model, const std::string& node, std::uint32_t group,
                              std::uint32_t vertex, objects::Vec3& out);

 private:
  assets::RefFile ref_;
  bool enabled_ = false;
  std::array<Segment, kSegments> seg_{};
  int count_ = 0;
  int first_ = 0;
  float accum_ = 0;
  float frame_ = 0;
  int clip_entry_ = -1;
  int updates_ = 0;
  bool overflow_logged_ = false;
};

}  // namespace fc::sfx
