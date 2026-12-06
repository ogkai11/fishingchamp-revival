// The cork mini window's 3D view (FLCorkWindow, avatar; phase G4b, joining G4a's cast):
// the cork seen from close by, drawn into a small viewport under GameInUI's FlCCorkWindowFrame.
//
// Original (FishingChamp.exe, docs/fight.md "Cork mini window"):
//   ctor clear rect = (X+2, Y+10), viewport
//                     (X+2, Y+10, 77, 161, 0..1), visible = 0; (X, Y) = the frame position
//                     64 (default (0x2E0, 0x70))
//   init camera (fov 0x3F490FDB = pi/4, near 0.1, far 10, aspect
//                     0x4004DD2F = 2.076 -> m00 = cot(fov/2) * 2.076); the sprite (a 2D
//                     object) = CORKMINIWINDOW.TGA (Interface.IGD) at (X+1, Y+9),
//                     78 x 162
//   show, sprite, UI 0x2082130 2 / 1 (the caller's)
//   rects the two rects again from (X, Y) + the sprite position
//   start (run by every update) map water's current frame
//                     texture (on the water body), = (cork x, -0.2,
//                     cork z), the sprite's start
//   update (avatar every frame) when visible: start; colour
//                     in game state 6 or 6.99 < t < 19.51, else 0xFF000000 |
//                     ftol(ambient * 255) per channel (MainGame SUN.INF ambient,
//                     the backdrop quad: local (-0.5, 0.7, -0.9), (-0.5, 0.1,
//                     -0.9), (0.5, 0.7, -0.9), (0.5, 0.1, -0.9) turned by the cast world
//                     moved to the cork, y = cork y + 0.6 / - 0.8,
//                     uv (0, 0) (0, 1) (0.4, 0) (0.4, 1), diffuse = the colour; the water plane
//                     (G4c, A-G4C-01): local (-+0.27, cork y -0.2 - cork y, -+0.2) turned
//                     moved to the cork = a 0.54 x 0.4 horizontal quad at the water
//                     line around the cork, uv (0, 1) (0, 0) (0.4, 1) (0.4, 0)
//   render (MainGame after the tension HUD and the effects,
//                     before the minimap and the UI) when visible: Clear(rect, TARGET | ZBUFFER,
//                     0, 1.0); target = (cork x, h * 0.7 - 0.2, cork z) with h = the cork model
//                     (half its height); W = RotX(-40 deg) x (with the
//                     target as translation); eye = target + W.row2 * 1.0;
//                     view = LookAtLH(eye, target, (0, 1, 0)); SetViewport
//                     VIEW, the cork model (4); the backdrop
//                     WORLD = I, LIGHTING 0, ALPHABLEND SRCALPHA / INVSRCALPHA, ALPHAOP MODULATE
//                     (TEXTURE, DIFFUSE), FVF 0x142, TRIANGLESTRIP x 2, then LIGHTING 1, no
//                     blend); the water plane (on the window itself: its 3D
//                     branch, the same states, FVF 0x142, the water
//                     frame, TRIANGLESTRIP x 2; depth-tested, so it hides the part of the
//                     cork below the water line); the chemilight (not ported, A-G4A-06); the
//                     sprite (pre-transformed); viewport, VIEW and PROJ
//                     restored.
#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "engine/render/ffp_state.h"
#include "engine/render/texture.h"
#include "fl_objects/le3d_math.h"
#include "fl_objects/sun_light.h"

struct ID3D11Device;

namespace fc::assets {
class Vfs;
}
namespace fc::render {
class FfpDevice;
class ModelInstance;
}  // namespace fc::render

namespace fc::objects {

inline constexpr int kCorkFrameX = 0x2E0, kCorkFrameY = 0x70;
inline constexpr float kCorkWindowFov = 0.7853982f;           // 0x3F490FDB
inline constexpr float kCorkWindowAspect = 2.076f;            // 0x4004DD2F (m00 = cot * aspect)
inline constexpr float kCorkWindowNear = 0.1f, kCorkWindowFar = 10.0f;
inline constexpr float kCorkWindowTilt = -40.0f;

// the view of the cork window. `cast_world` = avatar, `cork` = the cork
// model's position, `half_height` = the cork model. Pure (unit-tested).
struct CorkWindowCamera {
  Vec3 eye, target;
  render::Matrix view;
};
CorkWindowCamera cork_window_camera(const render::Matrix& cast_world, const Vec3& cork, float half_height);
// with the constants above.
render::Matrix cork_window_projection();
// the backdrop colour.
std::uint32_t cork_window_colour(float game_hour, bool aquarium, const Rgb& ambient);

class CorkWindow {
 public:
  struct Vertex {  // FVF 0x142 (XYZ | DIFFUSE | TEX1), stride 0x18
    float x, y, z;
    std::uint32_t diffuse;
    float u, v;
  };
  struct SpriteVertex {  // FVF 0x104 (XYZRHW | TEX1), the quad
    float x, y, z, rhw, u, v;
  };

  // Failures are logged by the caller; returns false when the sprite
  // texture is missing (the 3D view still works).
  bool create(ID3D11Device* device, const assets::Vfs& vfs, std::string& error);
  // the frame position (64).
  void set_frame_pos(int x, int y);
  // the UI broadcast 0x2082130 is the caller's.
  void set_visible(bool on) { visible_ = on; }
  bool visible() const { return visible_; }

  struct Input {
    const render::ModelInstance* cork = nullptr;  // FLBaseAvatar
    render::Matrix cast_world;                    // FLMyAvatar
    float game_hour = 12.0f;
    bool aquarium = false;                        // FLApp
    Rgb ambient;                                  // MainGame (SUN.INF ambient)
    const render::Texture* water = nullptr;       // on the map water
  };
  // (+ start).
  void update(const Input& in);
  void draw(render::FfpDevice& dev) const;

  // ---- probes / tests
  const render::Viewport& viewport() const { return viewport_; }
  const CorkWindowCamera& camera() const { return cam_; }
  std::uint32_t colour() const { return colour_; }
  const std::array<Vertex, 4>& backdrop() const { return back_; }
  const std::array<Vertex, 4>& water_plane() const { return plane_; }
  const std::array<SpriteVertex, 4>& sprite() const { return sprite_; }
  bool sprite_ok() const { return sprite_tex_.valid(); }
  bool has_cork() const { return cork_ != nullptr; }

 private:
  bool visible_ = false;
  int frame_x_ = kCorkFrameX, frame_y_ = kCorkFrameY;
  render::Viewport viewport_;
  render::Matrix proj_;
  render::Texture sprite_tex_;              // CORKMINIWINDOW.TGA
  std::array<SpriteVertex, 4> sprite_{};
  // per update
  const render::ModelInstance* cork_ = nullptr;
  const render::Texture* water_ = nullptr;
  Vec3 cork_pos_;                           // (y = -0.2)
  std::uint32_t colour_ = 0xFFFFFFFFu;
  std::array<Vertex, 4> back_{};
  std::array<Vertex, 4> plane_{};           // (the quad)
  CorkWindowCamera cam_;
  const render::ModelInstance* height_of_ = nullptr;
  float half_height_ = 0.0f;                // cork model
};

// the water plane, a 0.54 x 0.4 quad at the water line (-0.2) around
// the cork, turned by the cast world's rotation (A-G4C-01). Pure (unit-tested).
std::array<CorkWindow::Vertex, 4> cork_window_water_plane(const render::Matrix& cast_world, const Vec3& cork,
                                                         std::uint32_t colour);

}  // namespace fc::objects
