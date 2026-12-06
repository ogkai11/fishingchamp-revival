#include "fl_data/item_manager.h"

#include <format>

#include "engine/assets/vfs.h"
#include "fl_data/bytes.h"
#include "fl_data/fob_chunks.h"

namespace fc::data {

namespace {

using assets::IgdStream;
using fob::ChunkHeader;

constexpr const char* kSrc = "FLItemManager.cpp";

// A child chunk smaller than its own header would make the original loop forever (skip seeks
// backwards). Never happens in the shipped files; the port refuses it (x64 hardening).
bool child_ok(const ChunkHeader& c) { return c.size >= 6; }

// ---------------------------------------------------------------- CHARACTER.FOB
class CharacterReader {
 public:
  CharacterReader(IgdStream& s, CharacterTable& t, LoadLog& log) : s_(s), t_(t), log_(log) {}

  // header chunk A000 {A001 magic, A002 version}.
  bool header() {
    ChunkHeader h;
    if (!fob::read_header(s_, h)) return false;
    std::int32_t remaining = h.size - 6;
    if (h.id == 0xA000) {
      while (remaining != 0) {
        ChunkHeader c;
        if (!fob::peek_header(s_, c) || !child_ok(c)) return false;
        const bool ok = (c.id < 0xA001 || c.id > 0xA002) ? fob::skip_chunk(s_) : header();
        if (!ok) return false;
        remaining -= c.size;
      }
    } else if (h.id == 0xA001 || h.id == 0xA002) {
      std::uint32_t v = 0;
      if (s_.read(&v, 4) == 0) return false;
      const std::uint32_t want =
          h.id == 0xA001 ? FobKeys::kCharacterMagic1 : FobKeys::kCharacterMagic2;
      if (v != want) {
        log_.error("ORIG 0x00458FA0", std::format("CHARACTER.FOB magic {:04X} = {:08X}, want {:08X}",
                                                  h.id, v, want));
        return false;
      }
    }
    // Any other id: "return 1" with the body left unread (as the original).
    return true;
  }

  // characters: chunk 3000 {u16 count, 3100 records {3101..310A leaves}}.
  bool characters() {
    ChunkHeader h;
    if (!fob::read_header(s_, h)) return false;
    std::int32_t remaining = h.size - 6;
    switch (h.id) {
      case 0x3000: {
        const std::uint32_t pos0 = s_.tell();
        std::uint16_t n = 0;
        if (s_.read(&n, 2) == 0) return false;
        remaining += static_cast<std::int32_t>(pos0) - static_cast<std::int32_t>(s_.tell());
        t_.declared_count = n;
        t_.characters.assign(n, CharacterRecord{});  // new[count] (ctor)
        cur_ = 0;                                    // record cursor
        while (remaining != 0) {
          ChunkHeader c;
          if (!fob::peek_header(s_, c) || !child_ok(c)) return false;
          const bool ok = c.id == 0x3100 ? characters() : fob::skip_chunk(s_);
          if (!ok) return false;
          remaining -= c.size;
        }
        return true;
      }
      case 0x3100: {
        while (remaining != 0) {
          ChunkHeader c;
          if (!fob::peek_header(s_, c) || !child_ok(c)) return false;
          const bool ok = (c.id < 0x3101 || c.id > 0x310A) ? fob::skip_chunk(s_) : characters();
          if (!ok) return false;
          remaining -= c.size;
        }
        ++cur_;
        return true;
      }
      case 0x3101: {
        CharacterRecord* r = rec();
        std::uint16_t v = 0;
        if (r == nullptr || s_.read(&v, 2) == 0) return false;
        r->id = v;
        return true;
      }
      case 0x3102: return str(&CharacterRecord::code);
      case 0x3103: return str(&CharacterRecord::body);
      case 0x3104: return str(&CharacterRecord::head);
      case 0x3105: return str(&CharacterRecord::top);
      case 0x3106: return str(&CharacterRecord::bottom);
      case 0x3107: return str(&CharacterRecord::gloves);
      case 0x3108: return str(&CharacterRecord::shoes);
      case 0x3109: return str(&CharacterRecord::icon);
      case 0x310A: return str(&CharacterRecord::desc);
      default: return true;  // unknown id: body left unread (original)
    }
  }

  // parts: chunk 7000 {u16 count, 7700 records {7701..7704 leaves}}.
  bool parts() {
    ChunkHeader h;
    if (!fob::read_header(s_, h)) return false;
    std::int32_t remaining = h.size - 6;
    switch (h.id) {
      case 0x7000: {
        const std::uint32_t pos0 = s_.tell();
        std::uint16_t n = 0;
        if (s_.read(&n, 2) == 0) return false;
        remaining += static_cast<std::int32_t>(pos0) - static_cast<std::int32_t>(s_.tell());
        t_.declared_part_count = n;
        t_.parts.assign(n, CharacterPart{});
        cur_ = 0;
        while (remaining != 0) {
          ChunkHeader c;
          if (!fob::peek_header(s_, c) || !child_ok(c)) return false;
          const bool ok = c.id == 0x7700 ? parts() : fob::skip_chunk(s_);
          if (!ok) return false;
          remaining -= c.size;
        }
        return true;
      }
      case 0x7700: {
        while (remaining != 0) {
          ChunkHeader c;
          if (!fob::peek_header(s_, c) || !child_ok(c)) return false;
          const bool ok = (c.id < 0x7701 || c.id > 0x7704) ? fob::skip_chunk(s_) : parts();
          if (!ok) return false;
          remaining -= c.size;
        }
        ++cur_;
        return true;
      }
      case 0x7701: {
        CharacterPart* p = part();
        std::uint16_t v = 0;
        if (p == nullptr || s_.read(&v, 2) == 0) return false;
        p->id = v;
        return true;
      }
      case 0x7702: {
        CharacterPart* p = part();
        return p != nullptr && fob::read_string_leaf(s_, FobKeys::kCharacterString, p->name);
      }
      case 0x7703: {
        CharacterPart* p = part();
        std::uint32_t v = 0;
        if (p == nullptr || s_.read(&v, 4) == 0) return false;
        p->value_bits = fob::xor_dword(v, FobKeys::kCharacterDword);
        return true;
      }
      case 0x7704: {
        CharacterPart* p = part();
        return p != nullptr && fob::read_string_leaf(s_, FobKeys::kCharacterString, p->image);
      }
      default: return true;
    }
  }

 private:
  // The original writes record[cursor] without a bounds check; the port refuses instead.
  CharacterRecord* rec() {
    if (cur_ < t_.characters.size()) return &t_.characters[cur_];
    log_.error("ORIG 0x004590F0", std::format("CHARACTER.FOB record {} beyond count {}", cur_,
                                              t_.characters.size()));
    return nullptr;
  }
  CharacterPart* part() {
    if (cur_ < t_.parts.size()) return &t_.parts[cur_];
    log_.error("ORIG 0x00459830",
               std::format("CHARACTER.FOB part {} beyond count {}", cur_, t_.parts.size()));
    return nullptr;
  }
  bool str(std::string CharacterRecord::*field) {
    CharacterRecord* r = rec();
    return r != nullptr && fob::read_string_leaf(s_, FobKeys::kCharacterString, r->*field);
  }

  IgdStream& s_;
  CharacterTable& t_;
  LoadLog& log_;
  std::size_t cur_ = 0;
};

// ---------------------------------------------------------------- FISH.FOB
class FishReader {
 public:
  FishReader(IgdStream& s, FishTable& t, LoadLog& log) : s_(s), t_(t), log_(log) {}

  // header chunk B000 {B001 magic, B002 version}.
  bool header() {
    ChunkHeader h;
    if (!fob::read_header(s_, h)) return false;
    std::int32_t remaining = h.size - 6;
    if (h.id == 0xB000) {
      while (remaining != 0) {
        ChunkHeader c;
        if (!fob::peek_header(s_, c) || !child_ok(c)) return false;
        const bool ok = (c.id < 0xB001 || c.id > 0xB002) ? fob::skip_chunk(s_) : header();
        if (!ok) return false;
        remaining -= c.size;
      }
    } else if (h.id == 0xB001 || h.id == 0xB002) {
      std::uint32_t v = 0;
      if (s_.read(&v, 4) == 0) return false;
      const std::uint32_t want = h.id == 0xB001 ? FobKeys::kFishMagic1 : FobKeys::kFishMagic2;
      if (v != want) {
        log_.error("ORIG 0x00459BE0",
                   std::format("FISH.FOB magic {:04X} = {:08X}, want {:08X}", h.id, v, want));
        return false;
      }
    }
    return true;
  }

  // records: chunk 5000 {u16 count, 5100 records {5101..511E leaves}}.
  bool records() {
    ChunkHeader h;
    if (!fob::read_header(s_, h)) return false;
    std::int32_t remaining = h.size - 6;
    switch (h.id) {
      case 0x5000: {
        const std::uint32_t pos0 = s_.tell();
        std::uint16_t n = 0;
        if (s_.read(&n, 2) == 0) return false;
        remaining += static_cast<std::int32_t>(pos0) - static_cast<std::int32_t>(s_.tell());
        t_.declared_count = n;
        t_.records.assign(n, FishRecord{});
        cur_ = 0;
        while (remaining != 0) {
          ChunkHeader c;
          if (!fob::peek_header(s_, c) || !child_ok(c)) return false;
          const bool ok = c.id == 0x5100 ? records() : fob::skip_chunk(s_);
          if (!ok) return false;
          remaining -= c.size;
        }
        return true;
      }
      case 0x5100: {
        while (remaining != 0) {
          ChunkHeader c;
          if (!fob::peek_header(s_, c) || !child_ok(c)) return false;
          // The record loop accepts 5101..510D and 5110..511E (510E/510F are skipped).
          const bool leaf = (c.id >= 0x5101 && c.id <= 0x510D) || (c.id >= 0x5110 && c.id <= 0x511E);
          const bool ok = leaf ? records() : fob::skip_chunk(s_);
          if (!ok) return false;
          remaining -= c.size;
        }
        ++cur_;
        return true;
      }
      case 0x5101: return u16(&FishRecord::id);
      case 0x5102: {
        FishRecord* r = rec();
        std::uint16_t v = 0;
        if (r == nullptr || s_.read(&v, 2) == 0) return false;
        r->enabled = v;
        if (v != 0) ++t_.enabled_count;
        return true;
      }
      case 0x5103: return u16(&FishRecord::f5103);
      case 0x5104: return str(&FishRecord::name);
      case 0x5105: return dw(&FishRecord::f5105);
      case 0x5106: return dw(&FishRecord::f5106);
      case 0x5107: return dw(&FishRecord::f5107);
      case 0x5108: return dw(&FishRecord::f5108);
      case 0x5109: return dw(&FishRecord::f5109);
      case 0x510A: return dw(&FishRecord::f510a);
      case 0x510B: return dw(&FishRecord::f510b);
      case 0x510C: return u16(&FishRecord::f510c);
      case 0x510D: return u16(&FishRecord::f510d);
      case 0x5110: return dw(&FishRecord::f5110);
      case 0x5111: return u16(&FishRecord::f5111);
      case 0x5112: return u16(&FishRecord::f5112);
      case 0x5113: return dw(&FishRecord::f5113);
      case 0x5114: return dw(&FishRecord::f5114);
      case 0x5115: return str(&FishRecord::s5115);
      case 0x5116: return str(&FishRecord::s5116);
      case 0x5117: return dw(&FishRecord::f5117);
      case 0x5118: return dw(&FishRecord::f5118);
      case 0x5119: return dw(&FishRecord::f5119);
      case 0x511A: return str(&FishRecord::model_code);
      case 0x511B: return str(&FishRecord::image);
      case 0x511C: return str(&FishRecord::mesh);
      case 0x511D: return str(&FishRecord::texture);
      case 0x511E: return str(&FishRecord::s511e);
      default: return true;
    }
  }

 private:
  FishRecord* rec() {
    if (cur_ < t_.records.size()) return &t_.records[cur_];
    log_.error("ORIG 0x00459D70",
               std::format("FISH.FOB record {} beyond count {}", cur_, t_.records.size()));
    return nullptr;
  }
  bool u16(std::uint16_t FishRecord::*field) {
    FishRecord* r = rec();
    std::uint16_t v = 0;
    if (r == nullptr || s_.read(&v, 2) == 0) return false;
    r->*field = v;  // u16 values are not obfuscated
    return true;
  }
  bool dw(std::uint32_t FishRecord::*field) {
    FishRecord* r = rec();
    std::uint32_t v = 0;
    if (r == nullptr || s_.read(&v, 4) == 0) return false;
    r->*field = fob::xor_dword(v, FobKeys::kFishDword);
    return true;
  }
  bool str(std::string FishRecord::*field) {
    FishRecord* r = rec();
    return r != nullptr && fob::read_string_leaf(s_, FobKeys::kFishString, r->*field);
  }

  IgdStream& s_;
  FishTable& t_;
  LoadLog& log_;
  std::size_t cur_ = 0;
};

}  // namespace

const CharacterRecord* CharacterTable::find(std::uint16_t id) const {
  for (const auto& c : characters) {
    if (c.id == id) return &c;
  }
  return nullptr;
}

const FishRecord* FishTable::find(std::uint16_t id) const {
  if (id < records.size() && records[id].id == id) return &records[id];
  for (const auto& r : records) {
    if (r.id == id) return &r;
  }
  return nullptr;
}

int ItemTable::find_by_code(std::uint32_t code) const {
  for (std::size_t i = 0; i < records.size(); ++i) {
    if (records[i].code == code) return static_cast<int>(i);
  }
  return -1;
}

const ItemRecord* ItemTable::find_by_key(std::uint8_t k0, std::uint8_t k1, std::uint8_t k2) const {
  for (const auto& r : records) {
    if (r.key[0] == k0 && r.key[1] == k1 && r.key[2] == k2) return &r;
  }
  return nullptr;
}

// CHARACTER.FOB.
bool load_character_fob(IgdStream stream, CharacterTable& out, LoadLog& log) {
  out = CharacterTable{};
  CharacterReader rd(stream, out, log);
  if (!rd.header()) {
    log.error("ORIG 0x00458FA0", "CHARACTER.FOB header check failed");
    return false;
  }
  if (!rd.characters()) {
    log.error("ORIG 0x004590F0", "CHARACTER.FOB character records failed");
    return false;
  }
  if (!rd.parts()) {
    log.error("ORIG 0x00459830", "CHARACTER.FOB part records failed");
    return false;
  }
  log.line("CHARACTER DATA READ OK!!");
  return true;
}

// FISH.FOB.
bool load_fish_fob(IgdStream stream, FishTable& out, LoadLog& log) {
  out = FishTable{};
  FishReader rd(stream, out, log);
  if (!rd.header()) {
    log.error("ORIG 0x00459BE0", "FISH.FOB header check failed");
    return false;
  }
  out.enabled_count = 0;
  if (!rd.records()) {
    log.error("ORIG 0x00459D70", "FISH.FOB records failed");
    return false;
  }
  log.line("FISH DATA READ OK!!");
  return true;
}

// ITEM.FOB.
bool load_item_fob(IgdStream stream, ItemTable& out, LoadLog& log) {
  out = ItemTable{};
  std::uint32_t magic = 0;  // Read(4) unchecked
  stream.read(&magic, 4);
  out.magic = magic;
  if (magic != FobKeys::kItemMagic) {  // Close, return 0 (no log line)
    log.error("ORIG 0x0045B360", std::format("ITEM.FOB magic {:08X}", magic));
    return false;
  }
  std::int32_t count = 0;  // Read(4) unchecked
  stream.read(&count, 4);
  out.declared_count = count;
  // The original also allocates count x 8 bytes (filled elsewhere).
  out.records.reserve(count > 0 ? static_cast<std::size_t>(count) : 0);
  std::array<std::uint8_t, 0x2FC> raw{};
  for (std::int32_t i = 0; i < count; ++i) {
    // A Read that copies nothing ends the load; a short one keeps the previous record's tail
    // bytes in the buffer (the buffer is reused), exactly like the original stack buffer.
    if (stream.read(raw.data(), 0x2FC) == 0) {
      log.error(std::string(kSrc) + ":0xF5B", "ITEM.FOB - Read Item Data File FAILED!");
      log.line("ITEM.FOB - Read Item Data File FAILED!");  // "%s - Read ..."
      return false;
    }
    const std::span<const std::uint8_t> r(raw);
    ItemRecord it;
    it.index = i;
    it.key = {r[0], r[1], r[2]};
    it.code = le32(r, 0x04);
    it.name = cstr(r, 0x08, 0x40);
    it.kind = r[0x48];
    it.v4c = le32(r, 0x4C);
    it.v50 = le32(r, 0x50);
    it.v54 = le32(r, 0x54);
    it.v58 = le32(r, 0x58);
    it.v5c = le32s(r, 0x5C);
    it.w60 = le16(r, 0x60);
    it.w62 = le16(r, 0x62);
    it.v64 = le32(r, 0x64);
    it.b68 = r[0x68];
    it.v6c = le32(r, 0x6C);
    it.v70 = le32(r, 0x70);
    it.v74 = le32(r, 0x74);
    it.v78 = le32(r, 0x78);
    it.model = cstr(r, 0x7C, 0x20);
    it.s9c = cstr(r, 0x9C, 0x20);
    it.texture = cstr(r, 0xBC, 0x20);
    it.icon = cstr(r, 0xDC, 0x20);
    it.desc = cstr(r, 0xFC, 0x200);
    out.records.push_back(std::move(it));
  }
  return true;
}

// EFFECT.FOB.
bool load_effect_fob(IgdStream stream, EffectTable& out, LoadLog& log) {
  out = EffectTable{};
  std::uint32_t magic = 0;
  stream.read(&magic, 4);
  out.magic = magic;
  if (magic != FobKeys::kEffectMagic) {
    log.error(std::string(kSrc) + ":0x11F9", "EFFECT READ VERSION FAILED!");
    log.line("EFFECT READ VERSION FAILED!");
    return false;
  }
  std::int32_t count = 0;
  stream.read(&count, 4);
  out.declared_count = count;
  std::array<std::uint8_t, 0x4C> raw{};
  for (std::int32_t i = 0; i < count; ++i) {
    if (stream.read(raw.data(), 0x4C) == 0) {
      log.error(std::string(kSrc) + ":0x1207", "EFFECT.FOB - Read Bait Item Data File FAILED!");
      log.line("EFFECT.FOB - Read Bait Item Data File FAILED!");
      return false;
    }
    const std::span<const std::uint8_t> r(raw);
    EffectRecord e;
    e.a = le32(r, 0x00);
    e.group = le32(r, 0x04);
    e.name = cstr(r, 0x08, 30);
    e.file = cstr(r, 0x26, 30);
    e.w44 = le16(r, 0x44);
    e.w46 = le16(r, 0x46);
    e.w48 = le16(r, 0x48);
    e.disk_w4a = le16(r, 0x4A);
    out.records.push_back(std::move(e));
  }
  log.line("EFFECT DATA READ OK!!");
  return true;
}

// CORK.FOB.
bool load_cork_fob(IgdStream stream, CorkTable& out, LoadLog& log) {
  out = CorkTable{};
  std::uint32_t magic = 0;
  stream.read(&magic, 4);
  out.magic = magic;
  if (magic != FobKeys::kCorkMagic) {
    log.error(std::string(kSrc) + ":0x1243", "CORK.FOB - Read Cork Data File FAILED!");
    log.line("CORK.FOB - Read Cork Data File FAILED!");
    return false;
  }
  // One count variable is reused for all three lists and never reset: a Read that
  // copies nothing leaves the previous count in place (the original behaviour).
  std::int32_t count = 0;
  stream.read(&count, 4);
  std::array<std::uint8_t, 0x60> raw{};
  for (std::int32_t i = 0; i < count; ++i) {
    if (stream.read(raw.data(), 0x60) == 0) {
      log.error(std::string(kSrc) + ":0x1251", "CORK.FOB - Read Cork Item Data File FAILED!");
      log.line("CORK.FOB - Read Cork Item Data File FAILED!");
      return false;
    }
    std::array<std::uint32_t, 24> rec{};
    for (std::size_t k = 0; k < 24; ++k) rec[k] = le32(raw, k * 4);
    out.records.push_back(rec);
  }
  stream.read(&count, 4);
  for (std::int32_t i = 0; i < count; ++i) {
    std::array<std::uint8_t, 8> p{};
    if (stream.read(p.data(), 8) == 0) {
      log.error(std::string(kSrc) + ":0x126A", "CORK.FOB pair list truncated");
      log.line("CORK.FOB - Read Cork Item Data File FAILED!");
      return false;
    }
    out.pairs.push_back({le32(p, 0), le32(p, 4)});
  }
  // The original calls CIGDFile::Close here, before the third list. Close
  // is an empty function, so the reads below still work.
  stream.read(&count, 4);
  for (std::int32_t i = 0; i < count; ++i) {
    std::array<std::uint8_t, 4> p{};
    if (stream.read(p.data(), 4) == 0) {
      log.error(std::string(kSrc) + ":0x1280", "CORK.FOB single list truncated");
      log.line("CORK.FOB - Read Cork Item Data File FAILED!");
      return false;
    }
    out.singles.push_back(le32(p, 0));
  }
  log.line("CORK DATA READ OK!!");
  return true;
}

bool open_ngr(const assets::Vfs& vfs, const char* name, IgdStream& out, LoadLog& log,
              const char* where) {
  std::string error;
  if (vfs.open(assets::ArchiveId::NGR, name, out, error)) return true;
  log.error(where, std::format("{}: {}", name, error));
  return false;
}

// (FOB part).
bool load_item_manager(const assets::Vfs& vfs, ItemManager& out, LoadLog& log) {
  bool ok = true;
  IgdStream s;
  // an open failure is logged (PrintErrTag line 0xF5) and the load goes on.
  if (open_ngr(vfs, "CHARACTER.FOB", s, log, "FLItemManager.cpp:0xF5")) {
    ok = load_character_fob(std::move(s), out.characters, log) && ok;
  } else {
    ok = false;
  }
  if (open_ngr(vfs, "ITEM.FOB", s, log, "FLItemManager.cpp:0xF3F")) {
    ok = load_item_fob(std::move(s), out.items, log) && ok;
  } else {
    ok = false;
  }
  // The exe passes "HBFISH.FOB"+2 (string) = "FISH.FOB".
  if (open_ngr(vfs, "FISH.FOB", s, log, "FLItemManager.cpp:0x12D")) {
    ok = load_fish_fob(std::move(s), out.fish, log) && ok;
  } else {
    ok = false;
  }
  if (open_ngr(vfs, "EFFECT.FOB", s, log, "FLItemManager.cpp:0x11F0")) {
    ok = load_effect_fob(std::move(s), out.effects, log) && ok;
  } else {
    ok = false;
  }
  if (open_ngr(vfs, "CORK.FOB", s, log, "FLItemManager.cpp:0x123A")) {
    ok = load_cork_fob(std::move(s), out.cork, log) && ok;
  } else {
    ok = false;
  }
  return ok;
}

}  // namespace fc::data
