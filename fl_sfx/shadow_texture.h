// The avatars' shadows on the terrain (phase X1): FLShadowTexture (FL_SFX\FLShadowTexture.cpp) and
// the FLTerrain code that renders into it and hands it to LeHMap.
//
// FLTerrain ctor: shadow size 0x400 (format check: render
//      target R5G6B5, else size 1 = off), (CreateTexture(size, size, 1, RENDERTARGET,
//      R5G6B5) + its surface + a D16 depth surface), TFACTOR colour.
// (MainGame update, every frame): the shadow grey from the clock t:
//      t < 6: 230 - t/6*20; 6..12: 210 - (t-6)/6*60; 12..18: (t-12)/6*60 + 150; 18..24:
//      (t-18)/6*20 + 210 (constants), ftol, as grey RGB.
// FLTerrain::Render: if the surface exists, then LeHMap.
// (the matrices, from the LAST frame's visible tile bounds):
//      D = sun direction (light 0 direction), y made negative, and if above -0.9
//      set to -0.9 and normalised; G = camera eye + camera dir * (-eye.y / dir.y) (the ground
//      point the camera looks at); light eye = G - 30 D; VIEW = LookAtLH(eye, G, (0, 1, 0))
//      n = max(x extent, z extent) of the visible tiles (LeHMap
//      none -> no shadow); h = (n + 4) / 2 (integer); PROJECTION =
//      OrthoOffCenterLH(-h, h, h, -h, 3, 70). LeHMap (camera view) x
//      light view x light projection x scale(0.5, -0.5, 1, 1) x translate(0.5, 0.5).
//      Then (LeHMap shadow texture); VIEW / PROJECTION back.
// render target = the shadow surface + its depth; Clear(TARGET, white); ZENABLE 0,
//      LIGHTING 0, no blend, TFACTOR = the grey, stage 0 colour SELECTARG1(TFACTOR), alpha
//      SELECTARG1(TEXTURE); every avatar's models (+4 / +8) and the
//      flagged objects of the list; then the back buffer, ZENABLE 1, LIGHTING 1,
//      CULLMODE CCW, colour MODULATE(TEXTURE, CURRENT), alpha SELECTARG1(TEXTURE), TFACTOR white.
// (LeHMap) while is set, around the tile draw: stage 1 = the shadow,
//      TEXCOORDINDEX CAMERASPACEPOSITION, TTF COUNT2, COLOROP MODULATE(TEXTURE,
//      CURRENT), ALPHAOP DISABLE, sampler 1 BORDER with border colour 0xFFFFFFFF; afterwards
//      texture 1 = NULL, COLOROP DISABLE (objects::Terrain::set_shadow).
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "engine/render/ffp_state.h"
#include "engine/render/texture.h"
#include "fl_objects/le3d_math.h"

struct ID3D11Device;

namespace fc::render {
class FfpDevice;
}
namespace fc::objects {
class FLCamera;
class Terrain;
}  // namespace fc::objects

namespace fc::sfx {

// the grey of the shadow at clock t (hours, 0..24).
std::uint32_t shadow_grey(float clock_hours);

// tile bounds: max(x extent, z extent) of the visible tiles, 0 when none.
int visible_extent(const objects::Terrain& terrain);

struct ShadowMatrices {
  render::Matrix view, proj, tex;  // light view, light projection, LeHMap
};
// (false when n <= 0).
bool shadow_matrices(const render::Matrix& camera_view, const objects::Vec3& eye, const objects::Vec3& dir,
                     objects::Vec3 sun_dir, int extent, ShadowMatrices& out);

class ShadowTexture {
 public:
  static constexpr int kSize = 0x400;
  static constexpr std::uint32_t kInitialGrey = 0x00E6E6E6;

  bool create(ID3D11Device* device, std::string& error);
  bool valid() const { return rt_.valid(); }

  void set_clock(float clock_hours) { grey_ = shadow_grey(clock_hours); }
  std::uint32_t grey() const { return grey_; }

  // renders the casters into the texture (VIEW / PROJECTION restored).
  // False (and no texture for the terrain) when there is nothing to project on.
  bool render(render::FfpDevice& dev, const objects::FLCamera& camera, const objects::Vec3& sun_dir,
              int extent, const std::function<void(render::FfpDevice&)>& draw_casters);

  const render::Texture* texture() const { return rt_.valid() ? &rt_ : nullptr; }
  const ShadowMatrices& matrices() const { return m_; }
  int renders() const { return renders_; }

 private:
  render::RenderTarget rt_;
  std::uint32_t grey_ = kInitialGrey;
  ShadowMatrices m_;
  int renders_ = 0;
};

}  // namespace fc::sfx
