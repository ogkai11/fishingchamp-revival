#include "fl_2dui/text_renderer.h"

#include <algorithm>
#include <cstring>
#include <format>

#include "engine/core/text.h"

namespace fc::ui {

std::wstring cp949_to_wide(std::string_view cp949) { return text::utf8_to_wide(text::cp949_to_utf8(cp949)); }
std::wstring utf8_to_wide(std::string_view utf8) { return text::utf8_to_wide(utf8); }

GdiFont::~GdiFont() {
  if (dc_) {
    if (old_font_) SelectObject(dc_, old_font_);
    if (old_bitmap_) SelectObject(dc_, old_bitmap_);
    DeleteDC(dc_);
  }
  if (font_) DeleteObject(font_);
  if (cell_) DeleteObject(cell_);
}

bool GdiFont::create(ID3D11Device* device, const FontDesc& desc, std::string& error) {
  desc_ = desc;
  dc_ = CreateCompatibleDC(nullptr);
  if (!dc_) {
    error = "CreateCompatibleDC failed";
    return false;
  }
  // D3DXCreateFontIndirect -> CreateFontW with the desc fields; quality: aliased (see header).
  font_ = CreateFontW(desc.height, desc.width, 0, 0, desc.weight, desc.italic ? TRUE : FALSE, FALSE, FALSE,
                      static_cast<DWORD>(desc.charset), OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                      NONANTIALIASED_QUALITY, DEFAULT_PITCH | FF_DONTCARE, desc.face.c_str());
  if (!font_) {
    error = "CreateFontW failed for " + text::wide_to_utf8(desc.face);
    return false;
  }
  old_font_ = SelectObject(dc_, font_);
  TEXTMETRICW tm{};
  GetTextMetricsW(dc_, &tm);
  ascent_ = tm.tmAscent;
  pad_ = std::max<int>(tm.tmHeight, desc.height);
  cell_w_ = tm.tmMaxCharWidth + 4 * pad_;
  cell_h_ = tm.tmHeight + 2 * pad_;
  BITMAPINFO bi{};
  bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
  bi.bmiHeader.biWidth = cell_w_;
  bi.bmiHeader.biHeight = -cell_h_;  // top-down
  bi.bmiHeader.biPlanes = 1;
  bi.bmiHeader.biBitCount = 32;
  bi.bmiHeader.biCompression = BI_RGB;
  void* bits = nullptr;
  cell_ = CreateDIBSection(dc_, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
  if (!cell_) {
    error = "CreateDIBSection failed";
    return false;
  }
  cell_bits_ = static_cast<std::uint32_t*>(bits);
  old_bitmap_ = SelectObject(dc_, cell_);
  SetTextColor(dc_, RGB(255, 255, 255));
  SetBkMode(dc_, TRANSPARENT);
  SetTextAlign(dc_, TA_TOP | TA_LEFT | TA_NOUPDATECP);
  atlas_.assign(static_cast<std::size_t>(kAtlas) * kAtlas * 4, 0);
  for (std::size_t i = 0; i < atlas_.size(); i += 4) atlas_[i] = atlas_[i + 1] = atlas_[i + 2] = 255;
  render::TextureDesc td;
  td.width = td.height = kAtlas;
  if (!texture_.create(device, td, atlas_.data(), kAtlas * 4, error)) return false;
  return true;
}

const GdiFont::Glyph& GdiFont::glyph(wchar_t c) {
  auto it = glyphs_.find(c);
  if (it != glyphs_.end()) return it->second;
  Glyph g;
  SIZE sz{};
  GetTextExtentPoint32W(dc_, &c, 1, &sz);
  g.advance = sz.cx;
  std::memset(cell_bits_, 0, static_cast<std::size_t>(cell_w_) * cell_h_ * 4);
  TextOutW(dc_, pad_, pad_, &c, 1);
  GdiFlush();
  int x0 = cell_w_, y0 = cell_h_, x1 = -1, y1 = -1;
  for (int y = 0; y < cell_h_; ++y) {
    for (int x = 0; x < cell_w_; ++x) {
      if (cell_bits_[y * cell_w_ + x] & 0x00FFFFFF) {
        x0 = std::min(x0, x);
        y0 = std::min(y0, y);
        x1 = std::max(x1, x);
        y1 = std::max(y1, y);
      }
    }
  }
  if (x1 >= 0) {
    g.w = x1 - x0 + 1;
    g.h = y1 - y0 + 1;
    g.ox = x0 - pad_;
    g.oy = y0 - pad_;
    if (pen_x_ + g.w + 1 > kAtlas) {
      pen_x_ = 1;
      pen_y_ += row_h_ + 1;
      row_h_ = 0;
    }
    if (pen_y_ + g.h + 1 <= kAtlas) {
      g.u = pen_x_;
      g.v = pen_y_;
      for (int y = 0; y < g.h; ++y) {
        for (int x = 0; x < g.w; ++x) {
          const bool ink = (cell_bits_[(y0 + y) * cell_w_ + (x0 + x)] & 0x00FFFFFF) != 0;
          atlas_[(static_cast<std::size_t>(g.v + y) * kAtlas + (g.u + x)) * 4 + 3] = ink ? 255 : 0;
        }
      }
      pen_x_ += g.w + 1;
      row_h_ = std::max(row_h_, g.h);
      dirty_ = true;
    } else {
      g.w = g.h = 0;  // atlas full: the glyph is skipped (never happens with the game's text)
    }
  }
  return glyphs_.emplace(c, g).first->second;
}

int GdiFont::advance(wchar_t c) { return glyph(c).advance; }

int GdiFont::width(std::wstring_view text) {
  int w = 0;
  for (wchar_t c : text) {
    w += glyph(c).advance;  // CR and LF count: the original measures the raw string
  }
  return w;
}

void GdiFont::upload(ID3D11DeviceContext* ctx) {
  if (!dirty_) return;
  texture_.update(ctx, atlas_.data(), kAtlas * 4);
  dirty_ = false;
}

void GdiFont::draw(UiRenderer& r, int x, int y, std::wstring_view text, std::uint32_t argb, const Rect& clip) {
  for (wchar_t c : text) glyph(c);  // rasterize first, then one upload
  if (dirty_) {
    r.flush();
    upload(r.context());
  }
  int pen = x;
  for (wchar_t c : text) {
    const Glyph& g = glyph(c);
    if (g.w > 0 && c != L'\r' && c != L'\n') {  // CR / LF take their advance, draw nothing
      const Rect src{g.u, g.v, g.u + g.w, g.v + g.h};
      r.draw_clipped(texture_, pen + g.ox, y + g.oy, src, clip, argb);
    }
    pen += g.advance;
  }
}

GdiFont* FontCache::get(const FontDesc& desc) {
  for (auto& f : fonts_) {
    if (f->desc() == desc) return f.get();
  }
  auto f = std::make_unique<GdiFont>();
  std::string err;
  if (!f->create(device_, desc, err)) return nullptr;
  fonts_.push_back(std::move(f));
  return fonts_.back().get();
}

std::vector<std::wstring> wrap_text(GdiFont& font, std::wstring_view text, int max_width) {
  // L1c: MEditBox breaks a line at the character that no longer fits, not at a word: the
  // original's box 0x4D reads "Fish greater than  30  Cm can not be p" / "ut in this aquarium"
  // (oracle/oracle_aquarium_exhibit.png); the disconnect box of step4_fresh.png breaks before
  // "server." because its "s" does not fit either.
  std::vector<std::wstring> lines;
  std::wstring line;
  int line_w = 0;
  for (const wchar_t c : text) {
    if (c == L'\n') {
      lines.push_back(line);
      line.clear();
      line_w = 0;
      continue;
    }
    const int a = font.advance(c);
    if (line_w + a > max_width && !line.empty()) {
      lines.push_back(line);
      line.clear();
      line_w = 0;
    }
    line.push_back(c);
    line_w += a;
  }
  if (!line.empty() || lines.empty()) lines.push_back(line);
  return lines;
}

}  // namespace fc::ui
