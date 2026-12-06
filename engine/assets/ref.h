// .ref rod-trace files (Models\Item\FishingRod\*.ref, 52 files of 1348 bytes, next to the FL
// rod models). Phase A6. Byte spec: docs/formats/ref.md.
//
// FLPlayerRod::LoadTrace(path) (fopen "rb"; error lines 0x1D2 / 0x1DD / 0x1E9):
//   u32 2 else "fail"
//   0x218 bytes -> rod: 2 x RefPoint (0x10C each)
//   u32 3            else "fail"
//   0x324 bytes -> rod: 3 x RefClip (0x10C each)
// then (trace enabled). The .ref path is "%s%s.ref" next to the .i3d
// Use: FLPlayerRod finds the clip entry whose name equals the rod's current clip
// (_stricmp, -1 = none) and calls FLRodTrace::Update with that entry's
// frame window and the two points; each point is vertex `vertex` of sub-mesh `submesh` of the
// mesh node named `node` (the model-space position).
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>

namespace fc::assets {

inline constexpr std::uint32_t kRefPointCount = 2;  // the check
inline constexpr std::uint32_t kRefClipCount = 3;
inline constexpr std::size_t kRefRecordBytes = 0x10C;  // 4 + 4 + char[260]
inline constexpr std::size_t kRefFileBytes = 4 + 2 * kRefRecordBytes + 4 + 3 * kRefRecordBytes;

struct RefPoint {             // rod + i * 0x10C
  std::uint32_t submesh = 0;  // +0x000 compared with the sub-mesh id (u16 at sub-mesh)
  std::uint32_t vertex = 0;   // +0x004 vertex index in that sub-mesh (0x6B / 0x3B in the files)
  std::string node;           // +0x008 char[260] mesh node name, e.g. "FishingRod_L"
};

struct RefClip {              // rod + i * 0x10C
  std::uint32_t frame_start = 0;  // +0x000 first argument (e.g. 0x44 = 68)
  std::uint32_t frame_end = 0;    // +0x004 second argument (e.g. 0x4C = 76)
  std::string clip;               // +0x008 char[260] animation clip name, e.g. "PC001"
};

struct RefFile {
  std::array<RefPoint, kRefPointCount> points{};
  std::array<RefClip, kRefClipCount> clips{};
  std::size_t bytes_consumed = 0;
};

// False with a message (naming the client's check) when a count is not 2 / 3 or a read is short.
bool parse_ref(std::span<const std::uint8_t> bytes, RefFile& out, std::string& error);

}  // namespace fc::assets
