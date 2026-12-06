// Drawing a LeParticleSys (phase X1): the particles A6's headless core simulates, as D3D9 point
// sprites with the render states of the original's three draw functions.
//
// LeParticleSys fill + DrawPrimitive(POINTLIST, 0, count): one XYZ|DIFFUSE vertex
// (FVF 0x42, 16 bytes) per live particle, position = particle, colour = particle.
// The states around it (render functions of the subclasses; all set POINTSPRITEENABLE and
// POINTSCALEENABLE, POINTSIZE_MIN 0, POINTSCALE A = B = 0, C = 1):
//   kFight (FLFightPtc) LIGHTING 0, ZWRITE 0, ALPHABLEND ONE/ONE,
//           stage 0 alpha = DIFFUSE; restore: LIGHTING 1, ZWRITE 1, no blend, alpha = TEXTURE
//   kCooker (cooker) the same without the stage-0 alpha states
//   kSnow (FLSnow) WORLD = identity, then as kFight; restore also
//           sets SRCBLEND SRCALPHA / DESTBLEND INVSRCALPHA
// The emulation expands each point to a camera-facing quad of the D3D9 point size
// (docs/ffp_states.md: POINTSIZE, POINTSCALE).
#pragma once

#include <cstdint>
#include <vector>

#include "fl_sfx/core/particle_system.h"

namespace fc::render {
class FfpDevice;
class Texture;
}  // namespace fc::render

namespace fc::sfx {

struct PointVertex {  // FVF 0x42
  float x, y, z;
  std::uint32_t color;
};
static_assert(sizeof(PointVertex) == 16);

enum class PointStyle { kFight, kCooker, kSnow };

// Sets the states of `style`, draws the live particles of `ps` with `texture` (null: the stage
// reads white, A-R1-02) and restores the states the original restores. `scratch` is reused.
// Returns false (nothing drawn) when the system has no live particle (the original logs
// "Particle Number Zero", line 0x2F, line 0x20).
bool draw_points(render::FfpDevice& dev, const ParticleSystem& ps, const render::Texture* texture,
                 PointStyle style, std::vector<PointVertex>& scratch);

}  // namespace fc::sfx
