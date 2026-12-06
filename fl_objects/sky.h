// LeSkyBox (Le3D\Terrain\LeSkyBox.cpp), part of the terrain object
// Phase R3.
//
// Geometry: four vertical quads around the camera, 10 units away, from 2 below
// to 3 above the eye: north (z = +10), east (x = +10), south (z = -10), west (x = -10), each a
// 4-vertex strip with u 0..1 left to right and v 0 (top) .. 1 (bottom), FVF XYZ|TEX1. A copy with
// a diffuse colour (FVF XYZ|DIFFUSE|TEX1, alpha = the cross-fade progress) draws the next sky
// over the current one during a transition.
// Draw: WORLD = translation to the eye (with row 3 = eye), ZENABLE off,
// LIGHTING off, the visible sides with the current SKY_0n.BMP, then the stars, then
// LIGHTING/ZENABLE back on and WORLD = identity.
// Stars: CONSTELLATION01..04.TXT (one per side, 30 lines x 120 digits); digit d
// (1..3) puts a star of brightness level d-1 at row r, column c of the side's wall 50 units away:
//   side 0: (c*0.83 - 50, 12 - 0.3r, 50)   side 1: (50, 12 - 0.3r, 50 - c*0.83)
//   side 2: (50 - c*0.83, 12 - 0.3r, -50)  side 3: (-50, 12 - 0.3r, c*0.83 - 50)
// drawn as point sprites (SKY_STAR_01_001.TGA) of 6.1, 7.0 and a twinkling 7..15 pixels
// (+-0.1 every 0.03 s). The star mode (set from the hour) selects
// the levels: 1 = all (00-03 h, 23 h), 2 = levels 1-2 (04 h, 22 h), 3 = level 2 (05 h, 21 h),
// 0 = none.
// Sky choice: SKY_01 05-06 h, SKY_02 07-19 h, SKY_03 20-21 h, SKY_04 otherwise.
// Transitions: at minute 0 (or 15) of hours 4, 6, 19 and 21 the next
// sky fades in, +2 alpha per second of game time from 0 (or 150) to 255.
#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/render/buffers.h"
#include "engine/render/texture.h"
#include "fl_objects/le3d_math.h"

namespace fc::render {
class FfpDevice;
}

namespace fc::objects {

class SkyBox {
 public:
  // with Misc.IGD: star texture + constellations, quads.
  bool create(ID3D11Device* device, const assets::Vfs& vfs, std::string& error);

  // the next set_clock() picks the sky by the hour.
  void request_reset() { reset_pending_ = true; }
  // star mode, transition start, first sky choice.
  bool set_clock(int hour, int minute, std::string& error);
  // star twinkle and cross-fade progress (dt in seconds).
  void update(float dt);
  void draw(render::FfpDevice& dev, const Vec3& eye) const;

  int sky_index() const { return sky_index_; }      // (1..4)
  int star_mode() const { return star_mode_; }
  bool fading() const { return fading_; }
  float fade_alpha() const { return fade_alpha_; }
  std::size_t star_count(int side, int level) const { return stars_[side][level].size(); }
  const std::vector<std::string>& warnings() const { return warnings_; }

 private:
  bool load_sky(bool next, std::string& error);
  void choose_sky(int hour, std::string& error);
  void write_fade_alpha();

  ID3D11Device* device_ = nullptr;
  const assets::Vfs* vfs_ = nullptr;
  render::Texture star_;
  std::array<std::array<std::vector<Vec3>, 3>, 4> stars_;  // per side, per level
  std::array<std::array<std::unique_ptr<render::VertexBuffer>, 3>, 4> star_vb_;
  render::VertexBuffer quads_;                   // (16 x XYZ|TEX1)
  struct FadeVertex {
    float x, y, z;
    std::uint32_t color;
    float u, v;
  };
  std::array<FadeVertex, 16> fade_{};
  std::array<std::unique_ptr<render::Texture>, 2> sky_;
  int current_ = 0;
  int sky_index_ = 0;
  int star_mode_ = 0;
  bool fading_ = false;
  float fade_alpha_ = 0;
  float fade_timer_ = 0;
  bool reset_pending_ = false;
  float twinkle_timer_ = 0;
  float twinkle_size_ = 7.0f;
  float twinkle_step_ = 0.1f;                    // (a global in the original)
  std::vector<std::string> warnings_;
};

}  // namespace fc::objects
