// TGA/BMP decoder tests on small hand-built files, one per variant (the shipped files only use
// TGA 2/10 at 32 bpp and BMP 24 bpp; tests/assets covers those on the real archives).
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

#include "engine/assets/image.h"

using fc::assets::Image;
using Bytes = std::vector<std::uint8_t>;

namespace {

void u16(Bytes& b, unsigned v) {
  b.push_back(static_cast<std::uint8_t>(v));
  b.push_back(static_cast<std::uint8_t>(v >> 8));
}
void u32(Bytes& b, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
void bytes(Bytes& b, std::initializer_list<int> v) {
  for (int x : v) b.push_back(static_cast<std::uint8_t>(x));
}

Bytes tga_header(int type, int w, int h, int bpp, int desc, int cmap_type = 0, int cmap_first = 0,
                 int cmap_len = 0, int cmap_bits = 0, int id_len = 0) {
  Bytes b;
  bytes(b, {id_len, cmap_type, type});
  u16(b, static_cast<unsigned>(cmap_first));
  u16(b, static_cast<unsigned>(cmap_len));
  b.push_back(static_cast<std::uint8_t>(cmap_bits));
  u16(b, 0);
  u16(b, 0);
  u16(b, static_cast<unsigned>(w));
  u16(b, static_cast<unsigned>(h));
  bytes(b, {bpp, desc});
  return b;
}

Image decode_ok(const Bytes& b) {
  Image img;
  std::string error;
  const bool ok = fc::assets::decode_image(b, img, error);
  INFO(error);
  REQUIRE(ok);
  REQUIRE(img.bgra.size() == static_cast<size_t>(img.width) * img.height * 4);
  return img;
}

std::string decode_err(const Bytes& b) {
  Image img;
  std::string error;
  REQUIRE_FALSE(fc::assets::decode_image(b, img, error));
  REQUIRE_FALSE(error.empty());
  return error;
}

// BMP with a 40-byte BITMAPINFOHEADER. `extra` goes between the header and the pixels
// (bit field masks, palette).
Bytes bmp(int w, int h, int bpp, std::uint32_t compression, const Bytes& extra, const Bytes& pixels,
          std::uint32_t colors_used = 0) {
  Bytes b;
  const std::uint32_t off = 14 + 40 + static_cast<std::uint32_t>(extra.size());
  bytes(b, {'B', 'M'});
  u32(b, off + static_cast<std::uint32_t>(pixels.size()));
  u32(b, 0);
  u32(b, off);
  u32(b, 40);
  u32(b, static_cast<std::uint32_t>(w));
  u32(b, static_cast<std::uint32_t>(h));
  u16(b, 1);
  u16(b, static_cast<unsigned>(bpp));
  u32(b, compression);
  u32(b, static_cast<std::uint32_t>(pixels.size()));
  u32(b, 2835);
  u32(b, 2835);
  u32(b, colors_used);
  u32(b, 0);
  b.insert(b.end(), extra.begin(), extra.end());
  b.insert(b.end(), pixels.begin(), pixels.end());
  return b;
}

}  // namespace

TEST_CASE("unit.image.tga_type2_32bpp_bottom_up", "[unit]") {
  // 2x2, origin bottom-left (desc 0x08 = 8 alpha bits): first stored row is the BOTTOM row.
  Bytes b = tga_header(2, 2, 2, 32, 0x08);
  bytes(b, {1, 2, 3, 4, 5, 6, 7, 8,          // bottom row: (0,1) (1,1)
            9, 10, 11, 12, 13, 14, 15, 16});  // top row: (0,0) (1,0)
  Image img = decode_ok(b);
  REQUIRE(img.width == 2);
  REQUIRE(img.height == 2);
  REQUIRE(img.argb(0, 0) == 0x0C0B0A09u);
  REQUIRE(img.argb(1, 0) == 0x100F0E0Du);
  REQUIRE(img.argb(0, 1) == 0x04030201u);
  REQUIRE(img.argb(1, 1) == 0x08070605u);
  REQUIRE(img.source_alpha);
  REQUIRE(img.source_bpp == 32);
  REQUIRE_FALSE(img.source_rle);
  REQUIRE_FALSE(img.source_top_down);
}

TEST_CASE("unit.image.tga_origins_and_id", "[unit]") {
  // Top-left origin (0x20) and right-to-left (0x10), 24 bpp, a 3-byte image id to skip.
  Bytes b = tga_header(2, 2, 1, 24, 0x30, 0, 0, 0, 0, 3);
  bytes(b, {'x', 'y', 'z'});
  bytes(b, {10, 20, 30, 40, 50, 60});
  Image img = decode_ok(b);
  REQUIRE(img.argb(1, 0) == 0xFF1E140Au);  // first stored pixel lands on the right
  REQUIRE(img.argb(0, 0) == 0xFF3C3228u);
  REQUIRE_FALSE(img.source_alpha);
  REQUIRE(img.source_top_down);

  // 32 bpp without declared alpha bits: alpha is ignored (D3DX X8R8G8B8 semantics).
  Bytes c = tga_header(2, 1, 1, 32, 0x20);
  bytes(c, {1, 2, 3, 0});
  REQUIRE(decode_ok(c).argb(0, 0) == 0xFF030201u);
}

TEST_CASE("unit.image.tga_16bpp", "[unit]") {
  // 0x7C00 = pure red, alpha bit clear; 0x83E0 = green with alpha bit set.
  Bytes with_alpha = tga_header(2, 2, 1, 16, 0x21);
  u16(with_alpha, 0x7C00);
  u16(with_alpha, 0x83E0);
  Image a = decode_ok(with_alpha);
  REQUIRE(a.argb(0, 0) == 0x00FF0000u);
  REQUIRE(a.argb(1, 0) == 0xFF00FF00u);
  REQUIRE(a.source_alpha);

  Bytes no_alpha = tga_header(2, 2, 1, 16, 0x20);
  u16(no_alpha, 0x7C00);
  u16(no_alpha, 0x0010);  // blue 16/31 -> 132
  Image n = decode_ok(no_alpha);
  REQUIRE(n.argb(0, 0) == 0xFFFF0000u);
  REQUIRE(n.argb(1, 0) == 0xFF000084u);
  REQUIRE_FALSE(n.source_alpha);
}

TEST_CASE("unit.image.tga_grey_and_colour_mapped", "[unit]") {
  Bytes grey = tga_header(3, 2, 1, 8, 0x20);
  bytes(grey, {0x00, 0x80});
  Image g = decode_ok(grey);
  REQUIRE(g.argb(0, 0) == 0xFF000000u);
  REQUIRE(g.argb(1, 0) == 0xFF808080u);

  // Colour map of 2 entries (24-bit) starting at index 5.
  Bytes cm = tga_header(1, 3, 1, 8, 0x20, 1, 5, 2, 24);
  bytes(cm, {0, 0, 255, 255, 0, 0});  // [5] = red, [6] = blue (BGR order)
  bytes(cm, {5, 6, 5});
  Image c = decode_ok(cm);
  REQUIRE(c.argb(0, 0) == 0xFFFF0000u);
  REQUIRE(c.argb(1, 0) == 0xFF0000FFu);
  REQUIRE(c.argb(2, 0) == 0xFFFF0000u);

  Bytes bad = tga_header(1, 1, 1, 8, 0x20, 1, 5, 2, 24);
  bytes(bad, {0, 0, 255, 255, 0, 0});
  bytes(bad, {9});  // index outside the map
  decode_err(bad);
}

TEST_CASE("unit.image.tga_rle", "[unit]") {
  // Type 10, 3x2, 32 bpp. Packets: run of 4 (crosses the scanline), then 2 raw pixels.
  Bytes b = tga_header(10, 3, 2, 32, 0x28);
  bytes(b, {0x83, 1, 2, 3, 255});
  bytes(b, {0x01, 9, 9, 9, 128, 7, 7, 7, 64});
  Image img = decode_ok(b);
  REQUIRE(img.source_rle);
  REQUIRE(img.argb(0, 0) == 0xFF030201u);
  REQUIRE(img.argb(2, 0) == 0xFF030201u);
  REQUIRE(img.argb(0, 1) == 0xFF030201u);
  REQUIRE(img.argb(1, 1) == 0x80090909u);
  REQUIRE(img.argb(2, 1) == 0x40070707u);

  // Type 11 (RLE grey) and type 9 (RLE colour-mapped).
  Bytes g = tga_header(11, 4, 1, 8, 0x20);
  bytes(g, {0x83, 0x40});
  REQUIRE(decode_ok(g).argb(3, 0) == 0xFF404040u);
  Bytes m = tga_header(9, 2, 1, 8, 0x20, 1, 0, 1, 32);
  bytes(m, {1, 2, 3, 4});
  bytes(m, {0x81, 0});
  REQUIRE(decode_ok(m).argb(1, 0) == 0xFF030201u);  // map alpha unused: no attribute bits

  // Truncated RLE data.
  Bytes t = tga_header(10, 4, 1, 32, 0x28);
  bytes(t, {0x03, 1, 2, 3, 4});
  REQUIRE(decode_err(t).find("truncated") != std::string::npos);
}

TEST_CASE("unit.image.tga_rejects", "[unit]") {
  decode_err(Bytes{0, 0, 2});
  decode_err(tga_header(4, 1, 1, 32, 0));   // unknown type
  decode_err(tga_header(2, 0, 1, 32, 0));   // zero width
  decode_err(tga_header(2, 1, 1, 12, 0));   // invalid depth
  Bytes shortpix = tga_header(2, 2, 2, 32, 8);
  bytes(shortpix, {1, 2, 3, 4});
  decode_err(shortpix);
}

TEST_CASE("unit.image.bmp_24bpp_padding_and_orientation", "[unit]") {
  // 3x2: rows are 9 bytes + 3 padding. Bottom-up: first row stored = bottom row.
  Bytes px;
  bytes(px, {1, 2, 3, 4, 5, 6, 7, 8, 9, 0, 0, 0});
  bytes(px, {11, 12, 13, 14, 15, 16, 17, 18, 19, 0, 0, 0});
  Image up = decode_ok(bmp(3, 2, 24, 0, {}, px));
  REQUIRE(up.argb(0, 1) == 0xFF030201u);
  REQUIRE(up.argb(2, 1) == 0xFF090807u);
  REQUIRE(up.argb(0, 0) == 0xFF0D0C0Bu);
  REQUIRE(up.source_format == fc::assets::ImageFormat::Bmp);
  REQUIRE_FALSE(up.source_alpha);

  Image down = decode_ok(bmp(3, -2, 24, 0, {}, px));
  REQUIRE(down.source_top_down);
  REQUIRE(down.height == 2);
  REQUIRE(down.argb(0, 0) == 0xFF030201u);
  REQUIRE(down.argb(2, 1) == 0xFF131211u);

  Bytes truncated = px;
  truncated.resize(px.size() - 1);
  decode_err(bmp(3, 2, 24, 0, {}, truncated));
}

TEST_CASE("unit.image.bmp_32bpp", "[unit]") {
  // BI_RGB: the 4th byte is ignored, alpha = 255.
  Bytes px;
  bytes(px, {1, 2, 3, 0, 4, 5, 6, 77});
  Image rgb = decode_ok(bmp(2, 1, 32, 0, {}, px));
  REQUIRE(rgb.argb(0, 0) == 0xFF030201u);
  REQUIRE(rgb.argb(1, 0) == 0xFF060504u);
  REQUIRE_FALSE(rgb.source_alpha);

  // BI_ALPHABITFIELDS (6) with an explicit alpha mask: alpha is used.
  Bytes masks;
  u32(masks, 0x00FF0000);
  u32(masks, 0x0000FF00);
  u32(masks, 0x000000FF);
  u32(masks, 0xFF000000);
  Image a = decode_ok(bmp(2, 1, 32, 6, masks, px));
  REQUIRE(a.argb(1, 0) == 0x4D060504u);
  REQUIRE(a.source_alpha);
}

TEST_CASE("unit.image.bmp_16bpp", "[unit]") {
  Bytes px;
  u16(px, 0x7C00);  // 555 red
  u16(px, 0x001F);  // 555 blue
  Image d = decode_ok(bmp(2, 1, 16, 0, {}, px));
  REQUIRE(d.argb(0, 0) == 0xFFFF0000u);
  REQUIRE(d.argb(1, 0) == 0xFF0000FFu);

  Bytes masks;  // 565
  u32(masks, 0xF800);
  u32(masks, 0x07E0);
  u32(masks, 0x001F);
  Bytes px2;
  u16(px2, 0x07E0);  // pure green
  u16(px2, 0x0400);  // green 32/63 -> 130
  Image f = decode_ok(bmp(2, 1, 16, 3, masks, px2));
  REQUIRE(f.argb(0, 0) == 0xFF00FF00u);
  REQUIRE(f.argb(1, 0) == 0xFF008200u);
}

TEST_CASE("unit.image.bmp_palette", "[unit]") {
  Bytes pal;
  bytes(pal, {0, 0, 0, 0, 255, 255, 255, 0, 0, 0, 255, 0});  // black, white, red
  // 8 bpp, 3x1 (+1 padding byte).
  Image p8 = decode_ok(bmp(3, 1, 8, 0, pal, Bytes{2, 1, 0, 0}, 3));
  REQUIRE(p8.argb(0, 0) == 0xFFFF0000u);
  REQUIRE(p8.argb(1, 0) == 0xFFFFFFFFu);
  REQUIRE(p8.argb(2, 0) == 0xFF000000u);
  // 4 bpp: high nibble first.
  Image p4 = decode_ok(bmp(3, 1, 4, 0, pal, Bytes{0x21, 0x00, 0, 0}, 3));
  REQUIRE(p4.argb(0, 0) == 0xFFFF0000u);
  REQUIRE(p4.argb(1, 0) == 0xFFFFFFFFu);
  REQUIRE(p4.argb(2, 0) == 0xFF000000u);
  // 1 bpp: MSB first.
  Image p1 = decode_ok(bmp(3, 1, 1, 0, pal, Bytes{0xA0, 0, 0, 0}, 2));
  REQUIRE(p1.argb(0, 0) == 0xFFFFFFFFu);
  REQUIRE(p1.argb(1, 0) == 0xFF000000u);
  REQUIRE(p1.argb(2, 0) == 0xFFFFFFFFu);
}

TEST_CASE("unit.image.bmp_rle", "[unit]") {
  Bytes pal;
  bytes(pal, {0, 0, 0, 0, 255, 255, 255, 0, 0, 0, 255, 0});
  // RLE8 4x2: bottom row = run of 2 x idx2, absolute (1,1,2); EOL; top row: delta(+1,0),
  // run 1 x idx1; end of bitmap.
  Bytes rle8;
  bytes(rle8, {2, 2});              // 2 x index 2
  bytes(rle8, {0, 3, 1, 1, 2, 0});  // absolute 3 pixels: 1 1 2 (padded to 4 bytes); x=4 is clipped
  bytes(rle8, {0, 0});           // end of line
  bytes(rle8, {0, 2, 1, 0});     // delta right 1
  bytes(rle8, {1, 1});           // 1 x index 1
  bytes(rle8, {0, 1});           // end of bitmap
  Image r8 = decode_ok(bmp(4, 2, 8, 1, pal, rle8, 3));
  REQUIRE(r8.source_rle);
  REQUIRE(r8.argb(0, 1) == 0xFFFF0000u);
  REQUIRE(r8.argb(1, 1) == 0xFFFF0000u);
  REQUIRE(r8.argb(2, 1) == 0xFFFFFFFFu);
  REQUIRE(r8.argb(3, 1) == 0xFFFFFFFFu);
  REQUIRE(r8.argb(0, 0) == 0xFF000000u);  // skipped by the delta: index 0
  REQUIRE(r8.argb(1, 0) == 0xFFFFFFFFu);

  // RLE4 3x1: run of 3 alternating nibbles 2,1,2.
  Image r4 = decode_ok(bmp(3, 1, 4, 2, pal, Bytes{3, 0x21, 0, 1}, 3));
  REQUIRE(r4.argb(0, 0) == 0xFFFF0000u);
  REQUIRE(r4.argb(1, 0) == 0xFFFFFFFFu);
  REQUIRE(r4.argb(2, 0) == 0xFFFF0000u);

  decode_err(bmp(4, -2, 8, 1, pal, Bytes{0, 1}, 3));  // RLE must be bottom-up
}

TEST_CASE("unit.image.bmp_core_header_and_rejects", "[unit]") {
  // BITMAPCOREHEADER (12 bytes), 8 bpp, 3-byte palette entries.
  Bytes b;
  bytes(b, {'B', 'M'});
  u32(b, 0);
  u32(b, 0);
  u32(b, 14 + 12 + 6);
  u32(b, 12);
  u16(b, 1);
  u16(b, 1);
  u16(b, 1);
  u16(b, 8);
  bytes(b, {10, 20, 30, 40, 50, 60});  // 2 palette entries (BGR)
  bytes(b, {1, 0, 0, 0});
  REQUIRE(decode_ok(b).argb(0, 0) == 0xFF3C3228u);

  decode_err(Bytes{'B', 'M', 0, 0});
  decode_err(bmp(1, 1, 24, 4, {}, Bytes{0, 0, 0, 0}));  // JPEG-in-BMP: unsupported
  decode_err(bmp(1, 1, 7, 0, {}, Bytes{0, 0, 0, 0}));
}

TEST_CASE("unit.image.color_key", "[unit]") {
  Bytes px;
  bytes(px, {255, 0, 255, 0, 254, 0, 255, 0});  // magenta, almost-magenta
  Image img = decode_ok(bmp(2, 1, 32, 0, {}, px));
  REQUIRE(fc::assets::apply_color_key(img, 0xFFFF00FFu) == 1);
  REQUIRE(img.argb(0, 0) == 0x00000000u);
  REQUIRE(img.argb(1, 0) == 0xFFFF00FEu);
}

TEST_CASE("unit.image.fnv1a64", "[unit]") {
  const Bytes empty;
  REQUIRE(fc::assets::fnv1a64(empty) == 0xcbf29ce484222325ull);
  const Bytes a{'a'};
  REQUIRE(fc::assets::fnv1a64(a) == 0xaf63dc4c8601ec8cull);
}
