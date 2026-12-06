// FLCashShop (FL_DATA\FLCashShop.cpp): the cash-shop pages <ZONE>CASHSHOP.FOB.
//
// maps zone 0..3 to EORI / SOMI / KINYO / SENA CASHSHOP.FOB ("HBSENACASHSHOP.FOB"+2
// for SENA); reads u32 magic 0x20047128, u32 count, count x 0x68-byte records,
// and places each record into a fixed grid of 750 slots (0x68 bytes each, 0x130B0 bytes per zone):
//     slot = ((row + tab * 30) * 5 + column) (tab = byte)
// so the grid is 5 tabs x 30 rows x 5 columns [I: names by the formula]. Per slot it copies:
// the key bytes, the dwords, the byte and the C string that starts
// In every shipped record is the single byte 0x14 followed by NUL, so the visible
// item name stored is NOT loaded (proven from the original code).
// The startup log prints "<FILE> Load OK!." for each of the 4 files (original Log.txt).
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

inline constexpr std::uint32_t kCashShopMagic = 0x20047128;
inline constexpr int kCashShopTabs = 5;
inline constexpr int kCashShopRows = 30;
inline constexpr int kCashShopColumns = 5;
inline constexpr int kCashShopSlots = 750;  // 0x2EE, the grid the loader clears

struct CashShopRecord {
  // Disk fields that only pick the slot (not copied into it).
  std::uint32_t tab = 0;                // (low byte used)
  std::uint32_t row = 0;                // (low byte used)
  std::uint32_t column = 0;             // (low byte used)
  // Copied into the slot (same offsets in the runtime slot).
  std::array<std::uint8_t, 3> key{};    // ITEM.FOB key bytes
  std::uint32_t v10 = 0;                // (7 or 30: rental days? OPEN)
  std::uint32_t v14 = 0;
  std::uint32_t v18 = 0;                // price-like (R01 §2.6 [I])
  std::uint32_t v1c = 0;                // price-like (R01 §2.6 [I])
  std::uint32_t v20 = 0;                // the key as an integer
  std::uint8_t b24 = 0;
  std::string text25;                   // C string ("\x14" in every shipped record)
  // Disk only, never loaded by the original: the item name (cp949).
  std::string disk_name28;

  int slot_index() const {
    return static_cast<int>(((row & 0xFF) + (tab & 0xFF) * 30) * 5 + (column & 0xFF));
  }
};

struct CashShop {
  int zone = 0;
  std::string file;
  std::uint32_t magic = 0;
  std::int32_t count = 0;
  std::vector<CashShopRecord> records;                // file order
  std::vector<std::optional<CashShopRecord>> slots;   // 750 grid slots; later records overwrite
  int out_of_grid = 0;  // records whose slot index is >= 750 (the original overruns its buffer)
};

const char* cash_shop_file_name(int zone);  // nullptr for other zones

bool read_cash_shop(assets::IgdStream stream, int zone, CashShop& out, LoadLog& log);

// for one zone (0..3).
bool load_cash_shop(const assets::Vfs& vfs, int zone, CashShop& out, LoadLog& log);

}  // namespace fc::data
