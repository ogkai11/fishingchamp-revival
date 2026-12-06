// FLShop (FL_DATA\FLShop.cpp): the NPC shop stock files <ZONE>SHOP.FOB.
//
// picks the file by zone: 0 EORI, 1 SOMI, 2 KINYO, 3 SENA, 7 AQUA (4 and 5 load
// nothing). reads it:
//   u32 magic 0x20040706, u32 count,
//   u32 counts[15][15]   (row = map index, column = category 1..15; copied to the FLShop object
//                         for zone 0/1/2/3/7)
//   count x 0x58-byte records.
// It keeps only the records of ONE map: record +4 must equal, the map index of the
// current channel row (the value LoadMap receives), except for AQUA
// which keeps every record. Kept records go to list[category-1][slot], each list sized from the
// counts row of that map (AQUA: row 0). R01 §2.5 called record +4 "shop level"; the code shows it
// is the map index (docs/assumptions.md).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "engine/assets/igd_stream.h"
#include "fl_data/load_log.h"

namespace fc::assets {
class Vfs;
}

namespace fc::data {

inline constexpr std::uint32_t kShopMagic = 0x20040706;
inline constexpr int kShopCategories = 15;

// One 0x58-byte disk record; the runtime list entry has the same layout.
struct ShopRecord {
  std::uint32_t category = 0;           // low byte 1..15 picks the list
  std::uint32_t map_index = 0;          // low byte compared with the current map index
  std::uint32_t slot = 0;               // low byte = index in the list
  std::array<std::uint8_t, 3> key{};    // ITEM.FOB key bytes (ItemRecord::key)
  std::string name;                     // C string (61 bytes room), e.g. "Purple 1\n"
  std::uint32_t d4c = 0;                // (not copied by the loader)
  std::uint32_t item_key = 0;           // the key as an integer = ItemRecord::code
  std::uint8_t b54 = 0;                 // flag (meaning OPEN)
};

struct ShopFile {
  int zone = 0;                         // 0 EORI, 1 SOMI, 2 KINYO, 3 SENA, 7 AQUA
  std::string file;                     // "EORISHOP.FOB"
  std::uint32_t magic = 0;
  std::int32_t count = 0;
  std::array<std::array<std::uint32_t, kShopCategories>, kShopCategories> counts{};
  std::vector<ShopRecord> records;      // every record in file order (the original keeps only
                                        // the ones of its map; tools and checks need them all)
};

// What FLShop keeps after for one map: 15 lists (category 1..15), each sized from the
// counts table; a slot nobody fills stays empty (nullopt, the original's zeroed entry).
struct ShopLists {
  int zone = 0;
  int map_index = 0;
  std::array<std::vector<std::optional<ShopRecord>>, kShopCategories> lists;
  int placed = 0;    // records stored
  int dropped = 0;   // records whose category/slot fall outside their list (the original would
                     // write out of bounds; 0 for the shipped files)
};

// File name for a zone, or nullptr for zones without a shop file.
const char* shop_file_name(int zone);

// Reads a whole shop file (header, counts, every record).
bool read_shop_file(assets::IgdStream stream, int zone, ShopFile& out, LoadLog& log);

// list building for one map index (zone 7: map ignored, counts row 0).
ShopLists build_shop_lists(const ShopFile& file, int map_index);

// open <zone>SHOP.FOB in NGR.IGD, read it, build the lists.
// Logs "<FILE> Load OK!." like the original. Returns false on open/magic/read failures.
bool load_shop(const assets::Vfs& vfs, int zone, int map_index, ShopFile& file, ShopLists& lists,
               LoadLog& log);

}  // namespace fc::data
