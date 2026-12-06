// FLStreetLamp's night effects that R3 left out (phase X1): the moths flying round the lamps and
// the lamp light projected on the avatars. R3 has the glow quads and the ground light
//
// Moths (FL_SFX\FLStreetLamp.cpp):
//   init: srand(time); 10 frequency triples
//        (rand() % 100 - 50) * 0.01 + (5.0, 5.615, 6.6); a 50-vertex (800-byte) FVF 0x42 buffer.
//   (render, after the avatars, while the lamps are on): t = MainGame
//        (0 while the lamps are off).
//   WORLD = I, LIGHTING 0, point sprites of size 0.04 (0x3D23D70A, scale C = 1),
//        no texture. For each lamp record flagged this frame (+0 = seen by a visible tile) whose
//        position (+4) is within 1600 squared units of the eye: k = rand() % 4 + 6
//        moths, moth j at position + (sin(t f.x), sin(t f.y), sin(t f.z)) * 0.5 of
//        triple j, colour 0x002E2E2E. Each lamp fills its own 10-vertex block of a zeroed
//        50-vertex buffer, but the draw is DrawPrimitive(POINTLIST, 0, sum of k) from the start:
//        the unused tail of every block is drawn as black points at the origin (kept). More than
//        5 such lamps would overrun the original's stack buffer; we stop at 5 (A-X1-05).
//        The blend state is left as the avatar pass left it (off).
// Lamp light on the avatars:
//   avatar loop: while the lamps are on (LeHMap) and the tile under the avatar
//        (floor(z) * width + floor(x)) has a lamp (tile -> lamp record
//        second position): stage 1 = LIGHTMAP texture of the hour
//        TEXCOORDINDEX = CAMERASPACEPOSITION, TTF = COUNT4 |
//        PROJECTED, COLOROP MODULATE(TEXTURE, CURRENT), ALPHAOP DISABLE, sampler 1 CLAMP, and
//        LIGHTING 0 while the avatar draws; after it texture 1 = NULL, LIGHTING 1.
//   inverse(view) x inverse(L) x P x scale(0.5, -0.5, 1, 1) x translate(0.5, 0.5),
//        L = rows (1,0,0), (0,0,1), (0,-1,0), lamp (a camera looking down), P = the projection
//        (-0.85, -0.85, 1.02, w = z, -0.1).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "engine/core/msvc_rand.h"
#include "engine/render/ffp_state.h"
#include "engine/render/texture.h"
#include "fl_objects/le3d_math.h"
#include "fl_sfx/particle_draw.h"

struct ID3D11Device;

namespace fc::assets {
class Vfs;
struct FlmMap;
}  // namespace fc::assets
namespace fc::objects {
class Terrain;
}

namespace fc::sfx {

// the projected texture matrix of a lamp at `lamp` for the camera `view`.
render::Matrix lamp_texture_matrix(const render::Matrix& view, const objects::Vec3& lamp);

class StreetLampFx {
 public:
  static constexpr int kTriples = 10;
  static constexpr int kBlock = 10;                   // vertices per lamp block (0xA0 bytes)
  static constexpr int kBufferVerts = 50;             // 800 bytes
  static constexpr float kMothSize = 0.04f;           // 0x3D23D70A
  static constexpr float kRangeSq = 1600.0f;
  static constexpr std::uint32_t kMothColor = 0x002E2E2E;

  // (LIGHTMAP000..008.TGA) + (the triples; srand(wall_time)).
  bool create(ID3D11Device* device, const assets::Vfs& vfs, const assets::FlmMap* map, std::uint32_t wall_time);

  // (moth clock).
  void update(float dt, bool lamps_on) { moth_t_ = lamps_on ? moth_t_ + dt : 0.0f; }
  // (call after the avatars, while the lamps are on).
  void draw_moths(render::FfpDevice& dev, const objects::Terrain& terrain, const objects::Vec3& eye);

  // avatar loop: the lamp of the tile under `pos` (second position), if any.
  std::optional<objects::Vec3> lamp_for(const objects::Vec3& pos) const;
  // Sets the stage-1 lamp light for an avatar at `pos` (true when set); end_avatar() undoes it.
  bool begin_avatar(render::FfpDevice& dev, const render::Matrix& view, const objects::Vec3& pos,
                    int lightmap_index, bool lamps_on);
  void end_avatar(render::FfpDevice& dev);

  int moths_drawn() const { return moths_drawn_; }
  int lamps_with_moths() const { return lamps_with_moths_; }
  int lit_avatars() const { return lit_avatars_; }
  void reset_frame_stats() { moths_drawn_ = lamps_with_moths_ = lit_avatars_ = 0; }
  float moth_clock() const { return moth_t_; }

 private:
  const assets::FlmMap* map_ = nullptr;
  std::array<objects::Vec3, kTriples> freq_{};
  std::array<render::Texture, 9> lightmaps_;
  std::array<bool, 9> lightmap_ok_{};
  MsvcRand rnd_;
  float moth_t_ = 0;
  std::vector<PointVertex> buf_;
  int moths_drawn_ = 0, lamps_with_moths_ = 0, lit_avatars_ = 0;
};

}  // namespace fc::sfx
