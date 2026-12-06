#include "fl_2dui/ui_renderer.h"

#include <algorithm>
#include <string>

namespace fc::ui {

Rect Rect::intersect(const Rect& o) const {
  Rect r{std::max(left, o.left), std::max(top, o.top), std::min(right, o.right), std::min(bottom, o.bottom)};
  if (r.right < r.left) r.right = r.left;
  if (r.bottom < r.top) r.bottom = r.top;
  return r;
}

UiRenderer::UiRenderer(render::FfpDevice& device) : device_(device), sprite_(device) {
  const std::uint8_t px[4] = {255, 255, 255, 255};
  render::TextureDesc d;
  d.width = d.height = 1;
  std::string err;
  white_.create(device_.d3d(), d, px, 4, err);
}

void UiRenderer::begin() {
  if (active_) return;
  sprite_.begin(render::Sprite2D::kAlphaBlend);
  active_ = true;
}

void UiRenderer::end() {
  if (!active_) return;
  sprite_.end();
  active_ = false;
}

void UiRenderer::flush() {
  if (active_) sprite_.flush();
}

void UiRenderer::draw(const render::Texture& tex, int x, int y, std::uint32_t argb, const Rect* src) {
  if (!tex.valid()) return;
  render::SpriteRect r;
  render::SpriteRect* rp = nullptr;
  if (src) {
    r = {src->left, src->top, src->right, src->bottom};
    rp = &r;
  }
  const render::SpriteVec3 pos{static_cast<float>(x), static_cast<float>(y), 0.0f};
  sprite_.draw(&tex, rp, nullptr, &pos, argb);
}

void UiRenderer::draw_clipped(const render::Texture& tex, int x, int y, const Rect& src, const Rect& clip,
                              std::uint32_t argb) {
  const Rect dst{x, y, x + src.width(), y + src.height()};
  const Rect vis = dst.intersect(clip);
  if (vis.empty()) return;
  const Rect s{src.left + (vis.left - dst.left), src.top + (vis.top - dst.top), src.left + (vis.right - dst.left),
               src.top + (vis.bottom - dst.top)};
  draw(tex, vis.left, vis.top, argb, &s);
}

void UiRenderer::fill(const Rect& r, std::uint32_t argb) {
  if (r.empty() || !white_.valid()) return;
  // A 1x1 texel stretched over the rectangle: the sprite transform scales the quad.
  render::Matrix m = render::Matrix::identity();
  m.m[0][0] = static_cast<float>(r.width());
  m.m[1][1] = static_cast<float>(r.height());
  m.m[3][0] = static_cast<float>(r.left);
  m.m[3][1] = static_cast<float>(r.top);
  sprite_.set_transform(m);
  sprite_.draw(&white_, nullptr, nullptr, nullptr, argb);
  sprite_.set_transform(render::Matrix::identity());
}

void UiRenderer::draw_transformed(const render::Texture& tex, const render::Matrix& m, std::uint32_t argb) {
  if (!tex.valid()) return;
  sprite_.set_transform(m);
  sprite_.draw(&tex, nullptr, nullptr, nullptr, argb);
  sprite_.set_transform(render::Matrix::identity());
}

}  // namespace fc::ui
