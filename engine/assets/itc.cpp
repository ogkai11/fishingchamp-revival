#include "engine/assets/itc.h"

#include <format>

#include "engine/assets/chunk_file.h"

namespace fc::assets {
namespace {

std::string c_string(const char* buf, std::size_t cap) {
  std::size_t n = 0;
  while (n < cap && buf[n] != '\0') ++n;
  return std::string(buf, n);
}

// (recursive): ee20 container (walked by size, ee30 children recursed, others
// skipped), ee30 name, anything else skipped with.
bool read_set_chunk(ChunkFile& f, ItcFile& out, int depth) {
  ChunkHeader h;
  if (!f.header(h)) return false;
  if (h.tag == 0xEE20) {
    std::int64_t remaining = static_cast<std::int64_t>(static_cast<std::int32_t>(h.size)) - 6;
    while (remaining != 0) {
      const ChunkHeader child = f.peek_header();
      // Guard (not in the original): a zero/short size or EOF would loop forever there.
      if (f.at_end() || child.size < 6 || static_cast<std::int64_t>(child.size) > remaining) {
        return false;
      }
      if (child.tag == 0xEE30 && depth < 8) {
        if (!read_set_chunk(f, out, depth + 1)) return false;
      } else {
        f.skip_chunk();
      }
      remaining -= child.size;
    }
    return true;
  }
  if (h.tag == 0xEE30) {
    // fread(name, 256); a short read is ignored by the caller (returns 1).
    char name[0x100] = {};
    if (f.read(name, sizeof(name))) out.names.push_back(c_string(name, sizeof(name)));
    return true;
  }
  f.skip_chunk();  // the original reads ANOTHER header here and skips that chunk
  return true;
}

}  // namespace

bool parse_itc(std::span<const std::uint8_t> bytes, ItcFile& out, std::string& error) {
  out = ItcFile{};
  ChunkFile f(bytes);
  ChunkHeader h;
  std::uint32_t v = 0;
  if (!f.header(h) || !f.value(v)) {
    error = "ITC: short read (marker)";
    return false;
  }
  if (v != kItcMagic) {
    error = std::format("Invalid ITC file (marker 0x{:08X})", v);  // LeTileSet.cpp line 0xAD
    return false;
  }
  if (!f.header(h) || !f.value(v)) {
    error = "ITC: short read (version)";
    return false;
  }
  if (v != kItcVersion) {
    error = std::format("Invalid ITC version (0x{:08X})", v);  // LeTileSet.cpp line 0xD8
    return false;
  }
  if (!read_set_chunk(f, out, 0)) {
    error = "ITC: bad tile set chunk";
    return false;
  }
  return true;
}

}  // namespace fc::assets
