#include "fl_data/shop.h"

#include <format>

#include "engine/assets/vfs.h"
#include "fl_data/bytes.h"
#include "fl_data/item_manager.h"

namespace fc::data {

const char* shop_file_name(int zone) {
  switch (zone) {
    case 0: return "EORISHOP.FOB";
    case 1: return "SOMISHOP.FOB";
    case 2: return "KINYOSHOP.FOB";
    case 3: return "SENASHOP.FOB";
    case 7: return "AQUASHOP.FOB";
    default: return nullptr;  // zones 4 and 5 (and any other) load nothing and succeed
  }
}

bool read_shop_file(assets::IgdStream s, int zone, ShopFile& out, LoadLog& log) {
  out = ShopFile{};
  out.zone = zone;
  const char* file = shop_file_name(zone);
  out.file = file ? file : "";
  std::uint32_t magic = 0;
  s.read(&magic, 4);  // unchecked Read, like the original
  out.magic = magic;
  if (magic != kShopMagic) {  // IGDClose, return 0 (no log line)
    log.error("ORIG 0x00462D30", std::format("{}: magic {:08X}", out.file, magic));
    return false;
  }
  std::int32_t count = 0;
  s.read(&count, 4);
  out.count = count;
  // 15 Reads of 0x3C bytes = counts[15][15] (results unchecked).
  for (auto& row : out.counts) {
    std::array<std::uint8_t, 0x3C> raw{};
    s.read(raw.data(), 0x3C);
    for (int c = 0; c < kShopCategories; ++c) row[c] = le32(raw, c * 4);
  }
  std::array<std::uint8_t, 0x58> raw{};
  for (std::int32_t i = 0; i < count; ++i) {
    if (s.read(raw.data(), 0x58) == 0) {
      log.error("FLShop.cpp:0xE6", std::format("{}: record {} missing", out.file, i));
      return false;
    }
    const std::span<const std::uint8_t> r(raw);
    ShopRecord rec;
    rec.category = le32(r, 0x00);
    rec.map_index = le32(r, 0x04);
    rec.slot = le32(r, 0x08);
    rec.key = {r[0x0C], r[0x0D], r[0x0E]};
    rec.name = cstr(r, 0x0F, 0x4C - 0x0F);
    rec.d4c = le32(r, 0x4C);
    rec.item_key = le32(r, 0x50);
    rec.b54 = r[0x54];
    out.records.push_back(std::move(rec));
  }
  return true;
}

// (list allocation and placement).
ShopLists build_shop_lists(const ShopFile& file, int map_index) {
  ShopLists out;
  out.zone = file.zone;
  out.map_index = map_index;
  const bool aqua = file.zone == 7;
  // AQUA: the first 15 counts (row 0); other zones: the row of the current map.
  const int row = aqua ? 0 : map_index;
  for (int c = 0; c < kShopCategories; ++c) {
    const std::uint32_t n =
        (row >= 0 && row < kShopCategories) ? file.counts[row][c] : 0;  // [I] bounds: x64 hardening
    out.lists[c].assign(n, std::nullopt);
  }
  for (const auto& r : file.records) {
    if (static_cast<int>(r.map_index & 0xFF) != map_index && !aqua) continue;
    // list index = (byte)(category - 1); slot = low byte of +8.
    const std::uint8_t list = static_cast<std::uint8_t>((r.category & 0xFF) - 1);
    const std::uint32_t slot = r.slot & 0xFF;
    if (list >= kShopCategories || slot >= out.lists[list].size()) {
      ++out.dropped;
      continue;
    }
    // The original copies +0,+4,+8 (dwords), the name (strcpy)
    // stays 0 in the runtime entry.
    ShopRecord kept = r;
    kept.d4c = 0;
    out.lists[list][slot] = std::move(kept);
    ++out.placed;
  }
  return out;
}

bool load_shop(const assets::Vfs& vfs, int zone, int map_index, ShopFile& file, ShopLists& lists,
               LoadLog& log) {
  const char* name = shop_file_name(zone);
  if (name == nullptr) {  // returns 1 without loading anything
    file = ShopFile{};
    file.zone = zone;
    lists = ShopLists{};
    lists.zone = zone;
    lists.map_index = map_index;
    return true;
  }
  assets::IgdStream s;
  if (!open_ngr(vfs, name, s, log, "FLShop.cpp:0xAE")) {
    log.line(std::format("{} - File Open FAILED!", name));
    return false;
  }
  log.line(std::format("{} Load OK!.", name));  // printed right after Open
  if (!read_shop_file(std::move(s), zone, file, log)) return false;
  lists = build_shop_lists(file, map_index);
  return true;
}

}  // namespace fc::data
