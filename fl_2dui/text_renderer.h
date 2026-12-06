// Text: GDI-rasterized glyphs in a texture atlas, drawn through the UI sprite.
//
// The original draws all UI text with ID3DXFont objects (MFontDx, MRenderDX9). MFontDx::Load
// reads name, face and up to 5 ints; its font-desc builder fills a
// D3DXFONT_DESC with Height = abs(height), Width, Weight, MipLevels = -1, Italic = bit0,
// CharSet (0 -> DEFAULT_CHARSET 1), OutputPrecision 0, Quality 0 (DEFAULT_QUALITY),
// PitchAndFamily 0, and calls D3DXCreateFontIndirect. D3DX rasterizes glyphs with
// GDI into a texture and draws them as sprites. The screenshot RE\step4_fresh.png shows aliased
// (1-bit) glyphs, so we rasterize with GDI NONANTIALIASED_QUALITY: each glyph pixel is either
// the text colour or untouched. Advances are the GDI ones (no kerning, like D3DX).
// FL2DUI also creates "Arial" height 15 weight 600 at startup
// MainGame uses Arial 12 (R02 §4).
//
// Strings arrive as cp949 (game data) or UTF-8 (ours) and are drawn as UTF-16.
#pragma once

#include <windows.h>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "engine/render/texture.h"
#include "fl_2dui/ui_renderer.h"

namespace fc::ui {

struct FontDesc {
  std::wstring face = L"Tahoma";
  int height = 13;     // D3DXFONT_DESC.Height (passed to GDI as lfHeight, > 0 = cell height)
  int width = 0;
  int weight = 0;      // 0 = FW_DONTCARE
  bool italic = false;
  int charset = 1;     // DEFAULT_CHARSET
  bool operator==(const FontDesc&) const = default;
};

class GdiFont {
 public:
  GdiFont() = default;
  ~GdiFont();
  GdiFont(const GdiFont&) = delete;
  GdiFont& operator=(const GdiFont&) = delete;

  bool create(ID3D11Device* device, const FontDesc& desc, std::string& error);
  const FontDesc& desc() const { return desc_; }

  // The font's line height as the edit box uses it (MFontDx desc height).
  int line_height() const { return desc_.height; }
  int ascent() const { return ascent_; }
  // Pixel width of a string (sum of GDI advances).
  int width(std::wstring_view text);
  int advance(wchar_t c);

  // Draws a single line with its top-left at (x, y), clipped to `clip` (screen space).
  void draw(UiRenderer& r, int x, int y, std::wstring_view text, std::uint32_t argb, const Rect& clip);

 private:
  struct Glyph {
    int u = 0, v = 0, w = 0, h = 0;  // atlas rectangle (w = 0: no ink, e.g. space)
    int ox = 0, oy = 0;              // ink offset from the pen's top-left
    int advance = 0;
  };
  const Glyph& glyph(wchar_t c);
  void upload(ID3D11DeviceContext* ctx);

  FontDesc desc_;
  HDC dc_ = nullptr;
  HFONT font_ = nullptr;
  HGDIOBJ old_font_ = nullptr;
  HBITMAP cell_ = nullptr;
  HGDIOBJ old_bitmap_ = nullptr;
  std::uint32_t* cell_bits_ = nullptr;
  int cell_w_ = 0, cell_h_ = 0, pad_ = 0;
  int ascent_ = 0;
  std::unordered_map<wchar_t, Glyph> glyphs_;
  static constexpr int kAtlas = 1024;
  std::vector<std::uint8_t> atlas_;  // BGRA: white, alpha = ink
  render::Texture texture_;
  int pen_x_ = 1, pen_y_ = 1, row_h_ = 0;
  bool dirty_ = false;
};

// Fonts by description, shared by every control.
class FontCache {
 public:
  explicit FontCache(ID3D11Device* device) : device_(device) {}
  GdiFont* get(const FontDesc& desc);

 private:
  ID3D11Device* device_;
  std::vector<std::unique_ptr<GdiFont>> fonts_;
};

// Word wrap for the multi-line edit box: greedy, breaking after spaces; a word wider than the
// box is broken between characters. Each line keeps its trailing space(s) (they count for the
// alignment offset, as the measured line string does in the original). '\n' forces a break;
// a CR (GAMEINMESSAGE tokens end with one) stays in the text: it has a GDI advance that counts
// for centring (RE\step4_fresh.png shows the last line shifted by it) but draws no ink.
std::vector<std::wstring> wrap_text(GdiFont& font, std::wstring_view text, int max_width);

std::wstring cp949_to_wide(std::string_view cp949);
std::wstring utf8_to_wide(std::string_view utf8);

}  // namespace fc::ui
