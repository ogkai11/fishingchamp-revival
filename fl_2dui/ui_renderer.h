// UiRenderer: how the MRender UI library draws, on top of the R1 FfpDevice.
//
// MRenderDX9 draws every UI image with an ID3DXSprite (the same D3DX code as
// the exe's loading screen): Begin(D3DXSPRITE_ALPHABLEND), Draw(texture, src, NULL,
// &pos, colour) at integer positions, End. Images are drawn at native size (A5 report §6) with
// straight alpha (SRCALPHA / INVSRCALPHA), so a 1:1 draw reproduces the source pixels exactly
// (render.blit_exact). Colour fills (XYZ|DIFFUSE fan, no texture, alpha
// blend) are drawn here as a sprite of a 1x1 white texture modulated by the colour: the same
// pixels. Text uses the GDI glyph atlas (text_renderer.h) through the same sprite.
#pragma once

#include <cstdint>
#include <memory>

#include "engine/render/ffp_device.h"
#include "engine/render/sprite2d.h"
#include "engine/render/texture.h"

namespace fc::ui {

struct Rect {
  int left = 0, top = 0, right = 0, bottom = 0;  // right/bottom exclusive
  int width() const { return right - left; }
  int height() const { return bottom - top; }
  bool contains(int x, int y) const { return x >= left && x < right && y >= top && y < bottom; }
  bool empty() const { return right <= left || bottom <= top; }
  Rect intersect(const Rect& o) const;
};

class UiRenderer {
 public:
  explicit UiRenderer(render::FfpDevice& device);
  render::FfpDevice& device() { return device_; }
  ID3D11Device* d3d() const { return device_.d3d(); }
  ID3D11DeviceContext* context() const { return device_.context(); }

  void begin();  // Sprite Begin(D3DXSPRITE_ALPHABLEND)
  void end();    // Sprite End (restores the device state)
  bool active() const { return active_; }

  // Draws (src rect of) a texture with its top-left at (x, y), modulated by argb.
  void draw(const render::Texture& tex, int x, int y, std::uint32_t argb = 0xFFFFFFFF, const Rect* src = nullptr);
  // Draws the part of the texture at (x, y) that falls inside `clip` (screen space).
  void draw_clipped(const render::Texture& tex, int x, int y, const Rect& src, const Rect& clip, std::uint32_t argb);
  // Alpha-blended colour rectangle.
  void fill(const Rect& r, std::uint32_t argb);
  // The whole texture through a sprite transform (row-vector matrix, D3DX convention): the
  // in-game minimap's rotated position marker.
  void draw_transformed(const render::Texture& tex, const render::Matrix& m, std::uint32_t argb = 0xFFFFFFFF);
  void flush();

 private:
  render::FfpDevice& device_;
  render::Sprite2D sprite_;
  render::Texture white_;
  bool active_ = false;
};

}  // namespace fc::ui
