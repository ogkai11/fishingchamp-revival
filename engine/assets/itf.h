// .itf texture packs: terrain tile textures (Models\Map\TBase\*.itf) and animated water
// (Models\Map\TWater\Fwater_0N.itf).
//
// Layout (all shipped files): ff00 u32 0xABBAABBA, ff10 u32 0x20030430, then
//   ff20 container: pairs of ff21 (char[256] texture name) + ff22 (an embedded image file)
//   ff30 container: ff31 (u32 image count), then ff21 + ff22 pairs
// A TBase pack holds 14 images in ff20 and 4 in ff30 (32x32 TGA, 32 bpp). A TWater pack holds
// only ff30: 12 frames (64x64 BMP, 24 bpp).
//
// Two original loaders read the format, with the same chunk rules:
//   LeTile (LeTile.cpp; TBase): marker, version, then ONE chunk through
//     (the ff20 list, a fixed array of 14 textures, count) and
//     ONE chunk through the ff30 list, sized by ff31, count
//   LeWaterBase (TWater, called through LeWaterAni): marker, version
//     then ONE chunk through (ff30: ff31 count, each ff22 becomes one
//     animation frame texture).
// The meaning of the two lists for terrain drawing is in docs/formats/flm.md §4 LeHMap
// ff30 images are the 4 BASE variants of a ground type, ff20 images are the 14
// BLEND overlays (transition masks) of that type.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fc::assets {

inline constexpr std::uint32_t kItfMagic = 0xABBAABBAu;
inline constexpr std::uint32_t kItfVersion = 0x20030430u;
inline constexpr int kItfBlendCapacity = 14;

struct ItfTexture {
  std::string name;                // the latest ff21 name before this ff22 (cp949 bytes)
  std::vector<std::uint8_t> data;  // the embedded image file (TGA or BMP), decode with image.h
};

struct ItfFile {
  std::vector<ItfTexture> blend;   // ff20 list (TBase: 14 transition overlays). Empty for water.
  std::vector<ItfTexture> base;    // ff30 list (TBase: 4 base variants; TWater: animation frames)
  std::int32_t base_count = 0;     // ff31 value (declared size of the ff30 list)
};

enum class ItfKind {
  Tile,   // LeTile: two chunks (ff20 then ff30)
  Water,  // LeWaterBase: one chunk (ff30)
};

// Parses one .itf the way the given original loader does. False (with a message) on a bad
// marker/version, a short read, or more images than the original arrays hold.
bool parse_itf(std::span<const std::uint8_t> bytes, ItfKind kind, ItfFile& out, std::string& error);

}  // namespace fc::assets
