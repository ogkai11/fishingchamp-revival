// .I2E sprite-animation effects (Effect.IGD, 61 files; named by EFFECT.FOB and loaded by
// FLSpriteEffect). Phase A6. Byte spec: docs/formats/i2e.md.
//
// FLSpriteEffect::Load(CIGDFile*, name) (FL_SFX\FLSpriteEffect.cpp, error lines
// 0x56 / 0x65), fields in read order:
//   u32 magic 0x22230001 (else "close + log + fail")
//   char[256] texture name (_strupr, loaded from Effect.IGD)
//   7 x u32 -> (frame count) (columns) (rows)
//   frame count x 100-byte frame record (copied verbatim into an array)
//   u32 -> (screen-space quad), u32 -> (loop)
// Playback: FLSpriteEffect::Update (frame time = record ms), vertex build
// UVs from the atlas grid, draw (alpha = record).
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fc::assets {

inline constexpr std::uint32_t kI2eMagic = 0x22230001u;
inline constexpr std::size_t kI2eFrameBytes = 100;

struct I2eVec3 {
  float x = 0, y = 0, z = 0;
};

// 100 bytes, read with one fread into a stack copy and stored field by field.
struct I2eFrame {
  std::array<I2eVec3, 4> corners{};  // +0x00 quad corners: TL, TR, BL, BR (world units; the
                                     //   screen-space path uses x/y of corners 0/1/2/3 too)
  std::int32_t duration_ms = 0;      // +0x30 frame time; Update uses it * 0.001 s
  float unused_34 = 0;               // +0x34 copied, never read by FLSpriteEffect (A-A6-03)
  float unused_38 = 0;               // +0x38 copied, never read (A-A6-03)
  std::array<float, 4> u{};          // +0x3C per-corner u (used when the effect's grid mode)
  std::array<float, 4> v{};          // +0x4C per-corner v
  std::int32_t unused_5c = 0;        // +0x5C copied, never read (A-A6-03)
  std::int32_t alpha = 0;            // +0x60 TFACTOR alpha (alpha << 24 | 0xFFFFFF)
};

struct I2eFile {
  std::string texture;               // as stored (the client upper-cases it before the lookup)
  std::array<std::uint8_t, 256> texture_raw{};
  std::int32_t frame_width = 0;      // +0xA4 copied, unused by the client (values match the
  std::int32_t frame_height = 0;     // +0xA8   frame cell in pixels; names are inferred, A-A6-03)
  std::int32_t texture_width = 0;    // +0xAC
  std::int32_t texture_height = 0;   // +0xB0
  std::int32_t frame_count = 0;      // +0xB4
  std::int32_t columns = 0;          // +0xBC atlas grid (u = (i % columns) / columns)
  std::int32_t rows = 0;             // +0xC0
  std::vector<I2eFrame> frames;
  std::int32_t screen_space = 0;     // +0x1BC: != 0 -> pre-transformed screen quad (FVF 0x104)
  std::int32_t loop = 0;             // +0x1C0: 0 -> Update returns 0 after the last frame
  std::size_t bytes_consumed = 0;
};

// False with a message on a wrong magic (the client's error 0x65), a negative or absurd frame
// count, or a short read.
bool parse_i2e(std::span<const std::uint8_t> bytes, I2eFile& out, std::string& error);

}  // namespace fc::assets
