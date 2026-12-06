// TGA and BMP decoding to BGRA8 (the byte order of D3D's A8R8G8B8 / DXGI B8G8R8A8).
//
// The original decodes images with D3DX (statically linked into FishingChamp.exe, e.g.
// D3DXLoadSurfaceFromFileInMemory called). What ships (census in docs/formats/igd.md):
// TGA type 2 and type 10 (RLE) at 32 bpp with 8 alpha bits, bottom-up, and BMP 24 bpp bottom-up.
// The decoders below also cover the other common variants:
//   TGA  types 1/2/3 and RLE 9/10/11; 8 bpp (colour-mapped or grey), 15/16, 24, 32 bpp;
//        colour maps of 15/16/24/32 bits; any origin (bottom/top, left/right).
//   BMP  1/4/8 bpp with palette (uncompressed, RLE8, RLE4), 16 bpp (555 or bit fields),
//        24 bpp, 32 bpp (BI_RGB or bit fields); bottom-up and top-down; core/V3/V4/V5 headers.
// Alpha rules (D3DX-like, see docs/formats/igd.md "Image decoding"): a TGA has alpha when its
// descriptor declares attribute bits; a BMP has alpha only through an explicit alpha mask
// (32 bpp BI_RGB pixels get alpha 255, like D3DX's X8R8G8B8). Pixels without alpha get 255.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fc::assets {

enum class ImageFormat { Tga, Bmp };

struct Image {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> bgra;  // width * height * 4 bytes, B G R A, top row first

  // Facts about the source file (texture format choice, debugging).
  ImageFormat source_format = ImageFormat::Tga;
  int source_bpp = 0;          // bits per pixel as stored (8, 16, 24, 32, ...)
  bool source_alpha = false;   // the source carries an alpha channel
  bool source_rle = false;     // TGA types 9-11, BMP RLE8/RLE4
  bool source_top_down = false;

  std::uint8_t* pixel(int x, int y) { return &bgra[(static_cast<std::size_t>(y) * width + x) * 4]; }
  const std::uint8_t* pixel(int x, int y) const {
    return &bgra[(static_cast<std::size_t>(y) * width + x) * 4];
  }
  // 0xAARRGGBB of one pixel.
  std::uint32_t argb(int x, int y) const;
};

// Largest width or height accepted (guards against hostile headers).
inline constexpr int kMaxImageDimension = 16384;

// Decodes a BMP ("BM" signature) or, otherwise, a TGA. `name_hint` (a file name) is only used in
// error messages. Returns false and fills `error` on malformed or truncated data.
bool decode_image(std::span<const std::uint8_t> data, Image& out, std::string& error,
                  std::string_view name_hint = {});
bool decode_tga(std::span<const std::uint8_t> data, Image& out, std::string& error);
bool decode_bmp(std::span<const std::uint8_t> data, Image& out, std::string& error);

// D3DX colour-key semantics: every pixel whose A8R8G8B8 value equals `key_argb` becomes
// transparent black (0x00000000). The game passes 0xFFFF00FF (opaque magenta) to
// D3DXLoadSurfaceFromFileInMemory (push 0FFFF00FFh). Returns the pixels changed.
std::size_t apply_color_key(Image& image, std::uint32_t key_argb);

// FNV-1a 64-bit of the BGRA bytes (parity tests compare decoders with it).
std::uint64_t fnv1a64(std::span<const std::uint8_t> bytes);

}  // namespace fc::assets
