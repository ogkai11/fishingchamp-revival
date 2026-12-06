#include "fl_data/cash_shop.h"

#include <format>

#include "engine/assets/vfs.h"
#include "fl_data/bytes.h"
#include "fl_data/item_manager.h"

namespace fc::data {

const char* cash_shop_file_name(int zone) {
  switch (zone) {
    case 0: return "EORICASHSHOP.FOB";
    case 1: return "SOMICASHSHOP.FOB";
    case 2: return "KINYOCASHSHOP.FOB";
    case 3: return "SENACASHSHOP.FOB";
    default: return nullptr;
  }
}

// (after the Open).
bool read_cash_shop(assets::IgdStream s, int zone, CashShop& out, LoadLog& log) {
  out = CashShop{};
  out.zone = zone;
  const char* file = cash_shop_file_name(zone);
  out.file = file ? file : "";
  std::uint32_t magic = 0;
  s.read(&magic, 4);
  out.magic = magic;
  if (magic != kCashShopMagic) {  // IGDClose, return 0 (no log line)
    log.error("ORIG 0x004555A0", std::format("{}: magic {:08X}", out.file, magic));
    return false;
  }
  std::int32_t count = 0;
  s.read(&count, 4);
  out.count = count;
  out.slots.assign(kCashShopSlots, std::nullopt);  // the 0x130B0-byte grid is zeroed first
  std::array<std::uint8_t, 0x68> raw{};
  for (std::int32_t i = 0; i < count; ++i) {
    if (s.read(raw.data(), 0x68) == 0) {
      log.error("FLCashShop.cpp:0x49", std::format("{}: record {} missing", out.file, i));
      log.line("Read Cash Shop Data Fail");  // [I: the only failure text in the file]
      return false;
    }
    const std::span<const std::uint8_t> r(raw);
    CashShopRecord rec;
    rec.tab = le32(r, 0x00);
    rec.row = le32(r, 0x04);
    rec.column = le32(r, 0x08);
    rec.key = {r[0x0C], r[0x0D], r[0x0E]};
    rec.v10 = le32(r, 0x10);
    rec.v14 = le32(r, 0x14);
    rec.v18 = le32(r, 0x18);
    rec.v1c = le32(r, 0x1C);
    rec.v20 = le32(r, 0x20);
    rec.b24 = r[0x24];
    rec.text25 = cstr(r, 0x25, 0x68 - 0x25);
    rec.disk_name28 = cstr(r, 0x28, 0x68 - 0x28);
    const int idx = rec.slot_index();
    if (idx < kCashShopSlots) {
      out.slots[idx] = rec;
    } else {
      ++out.out_of_grid;  // x64 hardening: the original writes past its 750-slot buffer
    }
    out.records.push_back(std::move(rec));
  }
  return true;
}

bool load_cash_shop(const assets::Vfs& vfs, int zone, CashShop& out, LoadLog& log) {
  const char* name = cash_shop_file_name(zone);
  if (name == nullptr) {  // other zones do nothing and return 1
    out = CashShop{};
    out.zone = zone;
    return true;
  }
  assets::IgdStream s;
  if (!open_ngr(vfs, name, s, log, "FLCashShop.cpp:0x31")) {
    log.line(std::format("{} - File Open FAILED!", name));
    return false;
  }
  log.line(std::format("{} Load OK!.", name));  // right after Open (original Log.txt)
  return read_cash_shop(std::move(s), zone, out, log);
}

}  // namespace fc::data
