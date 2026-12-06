// .itc tile sets (Models\Map\TSet\<name>.itc): the list of tile-texture files a map uses.
//
// LeTileSet (D:\LeDevelop\LibSource\Le3D\Terrain\LeTileSet.cpp):
//   ee00 u32 0xBAABBAAB ("Invalid ITC file")
//   ee10 u32 0x20030506 ("Invalid ITC version")
//   one chunk, read: ee20 = container walked by size; its ee30 children are
//   char[256] names, any other child is skipped. A top-level ee30 is read directly.
// Name k is texture set k of the map: LeHMap loads Models\Map\TBase\<name>.itf for each
// name in list order (the tile record's ITF indices point into this list, see flm.h).
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fc::assets {

inline constexpr std::uint32_t kItcMagic = 0xBAABBAABu;
inline constexpr std::uint32_t kItcVersion = 0x20030506u;

struct ItcFile {
  std::vector<std::string> names;  // cp949 bytes as stored (ASCII in every shipped file)
};

// Parses one .itc. False (with a message naming the original check) on a bad marker, version
// or a short read.
bool parse_itc(std::span<const std::uint8_t> bytes, ItcFile& out, std::string& error);

}  // namespace fc::assets
