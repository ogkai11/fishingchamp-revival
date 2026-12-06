// Sprite2D: pixel-exact 2D drawing with the behaviour of ID3DXSprite (D3DX9, linked statically
// into the original exe and into MRenderDX9.dll).
//
// Evidence: the exe draws its loading screen through an ID3DXSprite
// Begin, Draw(texture, NULL, NULL, &pos, 0xFFFFFFFF), End and the MRender UI
// uses the same D3DX code. Begin records this state:
//   world = view = identity; projection = orthographic with a half-pixel shift
//     m00 = 2/W, m11 = -2/H, m30 = -(2*X+1)/W - 1, m31 = (2*Y+1)/H + 1  (X,Y,W,H = viewport);
//   lighting off, fog off, cull none, solid, Gouraud, colour writes RGBA;
//   stage 0: colour and alpha = TEXTURE * DIFFUSE; stage 1 disabled; TEXCOORDINDEX 0;
//   sampler 0: CLAMP, min/mag/mip from device caps (LINEAR here), no LOD bias;
//   with D3DXSPRITE_ALPHABLEND: alpha test GREATER 0, blend SRCALPHA / INVSRCALPHA, BLENDOP ADD.
// Draw emits one quad (XYZ|DIFFUSE|TEX1, 24 bytes) per sprite: corners at position - center
// + (0..w, 0..h), texture coordinates = source rectangle / texture size.
//
// The projection puts a sprite corner given at pixel x on D3D9 coordinate x - 0.5, i.e. on a
// pixel edge, and FfpDevice's half-pixel rule maps that onto the D3D11 pixel edge: a w x h
// sprite at an integer position covers exactly w x h pixels, each sampled at its texel centre.
#pragma once

#include <cstdint>
#include <vector>

#include "engine/render/ffp_device.h"

namespace fc::render {

struct SpriteRect {  // RECT: left, top, right (exclusive), bottom (exclusive)
  int left = 0, top = 0, right = 0, bottom = 0;
};
struct SpriteVec3 {
  float x = 0, y = 0, z = 0;
};

class Sprite2D {
 public:
  // D3DXSPRITE_* flags.
  enum : std::uint32_t {
    kDoNotSaveState = 0x01,
    kDoNotModifyRenderState = 0x02,
    kObjectSpace = 0x04,
    kAlphaBlend = 0x10,
  };

  explicit Sprite2D(FfpDevice& device) : device_(device) {}

  // ID3DXSprite::Begin. Saves the device state (restored by end()) unless kDoNotSaveState.
  void begin(std::uint32_t flags);
  // ID3DXSprite::SetTransform: applied to every following sprite's corners.
  void set_transform(const Matrix& m) { transform_ = m; }
  // ID3DXSprite::Draw. src = nullptr: whole texture; center/position = nullptr: (0,0,0).
  // color: D3DCOLOR modulating the texture (0xFFFFFFFF = unchanged).
  void draw(const Texture* texture, const SpriteRect* src, const SpriteVec3* center,
            const SpriteVec3* position, std::uint32_t color);
  // ID3DXSprite::Flush: draws the batched sprites.
  void flush();
  // ID3DXSprite::End: flush and restore the saved state.
  void end();

  // The orthographic projection D3DXSprite::Begin builds for a viewport.
  static Matrix projection_for(const Viewport& vp);

 private:
  struct Vertex {  // FVF 0x142 XYZ|DIFFUSE|TEX1
    float x, y, z;
    std::uint32_t color;
    float u, v;
  };
  void apply_state();

  FfpDevice& device_;
  std::uint32_t flags_ = 0;
  bool active_ = false;
  FfpState saved_;
  Viewport saved_viewport_;
  const Texture* saved_texture_ = nullptr;
  std::uint32_t saved_fvf_ = 0;
  const VertexLayout* saved_decl_ = nullptr;
  Matrix transform_;
  const Texture* batch_texture_ = nullptr;
  std::vector<Vertex> batch_;
};

}  // namespace fc::render
