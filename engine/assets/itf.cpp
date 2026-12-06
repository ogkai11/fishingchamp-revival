#include "engine/assets/itf.h"

#include <format>

#include "engine/assets/chunk_file.h"

namespace fc::assets {
namespace {

constexpr int kMaxDepth = 8;  // guard against hostile nesting (the original recurses freely)

struct ItfReader {
  ChunkFile& f;
  ItfKind kind;
  ItfFile& out;
  std::string& error;
  std::string current_name;   // (LeTile) / (water): the last ff21 name
  bool base_allocated = false;  // exists (ff31 seen)

  // fread(name, 256) into the global "current name".
  bool read_name() {
    char buf[0x100] = {};
    if (!f.read(buf, sizeof(buf))) {
      error = "ITF: short texture name (ff21)";
      return false;
    }
    std::size_t n = 0;
    while (n < sizeof(buf) && buf[n] != '\0') ++n;
    current_name.assign(buf, n);
    return true;
  }

  // fread the image file, create a texture.
  bool read_image(const ChunkHeader& h, bool to_base) {
    const std::int64_t n = static_cast<std::int64_t>(static_cast<std::int32_t>(h.size)) - 6;
    if (n < 0) {
      error = "ITF: bad image chunk size";
      return false;
    }
    ItfTexture t;
    t.name = current_name;
    if (!f.bytes(t.data, static_cast<std::size_t>(n))) {
      error = "ITF: short image data (ff22)";
      return false;
    }
    if (kind == ItfKind::Tile) {
      if (!to_base) {
        // is new[14]; a 15th image would write past it.
        if (static_cast<int>(out.blend.size()) >= kItfBlendCapacity) {
          error = "ITF: more than 14 images in the ff20 list";
          return false;
        }
      } else if (!base_allocated || static_cast<std::int64_t>(out.base.size()) >= out.base_count) {
        // is new[ff31 count]; an image before ff31 or past the count
        // would crash or overflow the original.
        error = "ITF: ff30 image outside the ff31 count";
        return false;
      }
    }
    (to_base ? out.base : out.blend).push_back(std::move(t));
    return true;
  }

  // (LeTile, first chunk): ff20 list container / ff21 / ff22 (list 0) / skip.
  bool tile_first(int depth) {
    ChunkHeader h;
    if (!f.header(h)) {
      error = "ITF: short chunk header";
      return false;
    }
    if (h.tag == 0xFF20) {
      std::int64_t remaining = static_cast<std::int64_t>(static_cast<std::int32_t>(h.size)) - 6;
      while (remaining != 0) {
        const ChunkHeader c = f.peek_header();
        if (f.at_end() || c.size < 6 || static_cast<std::int64_t>(c.size) > remaining ||
            depth >= kMaxDepth) {
          error = "ITF: bad ff20 container";
          return false;
        }
        if (c.tag == 0xFF21 || c.tag == 0xFF22) {
          if (!tile_first(depth + 1)) return false;
        } else {
          f.skip_chunk();
        }
        remaining -= c.size;
      }
      return true;
    }
    if (h.tag == 0xFF21) return read_name();
    if (h.tag == 0xFF22) return read_image(h, false);
    f.skip_chunk();  // as the original: reads ANOTHER header and skips that chunk
    return true;
  }

  // (LeTile, second chunk) and (LeWaterBase, only chunk):
  // ff21 name / ff22 image (list 1) / ff30 container (ff21, ff22, ff31 recursed) / ff31 count.
  bool list_chunk(int depth) {
    ChunkHeader h;
    if (!f.header(h)) {
      error = "ITF: short chunk header";
      return false;
    }
    switch (h.tag) {
      case 0xFF21:
        return read_name();
      case 0xFF22:
        return read_image(h, true);
      case 0xFF30: {
        std::int64_t remaining = static_cast<std::int64_t>(static_cast<std::int32_t>(h.size)) - 6;
        while (remaining != 0) {
          const ChunkHeader c = f.peek_header();
          if (f.at_end() || c.size < 6 || static_cast<std::int64_t>(c.size) > remaining ||
              depth >= kMaxDepth) {
            error = "ITF: bad ff30 container";
            return false;
          }
          if (c.tag == 0xFF21 || c.tag == 0xFF22 || c.tag == 0xFF31) {
            if (!list_chunk(depth + 1)) return false;
          } else {
            f.skip_chunk();
          }
          remaining -= c.size;
        }
        return true;
      }
      case 0xFF31:
        // (LeTile: count, new[count]) / (water)
        if (!f.value(out.base_count)) {
          error = "ITF: short ff31 count";
          return false;
        }
        if (out.base_count < 0 || out.base_count > 4096) {
          error = std::format("ITF: bad ff31 count {}", out.base_count);
          return false;
        }
        base_allocated = true;
        return true;
      default:
        f.skip_chunk();  // as the original: reads ANOTHER header and skips that chunk
        return true;
    }
  }
};

}  // namespace

bool parse_itf(std::span<const std::uint8_t> bytes, ItfKind kind, ItfFile& out, std::string& error) {
  out = ItfFile{};
  ChunkFile f(bytes);
  ChunkHeader h;
  std::uint32_t v = 0;
  if (!f.header(h) || !f.value(v)) {
    error = "ITF: short read (marker)";
    return false;
  }
  if (v != kItfMagic) {
    error = std::format("Invalid ITF file (marker 0x{:08X})", v);
    return false;
  }
  if (!f.header(h) || !f.value(v)) {
    error = "ITF: short read (version)";
    return false;
  }
  if (v != kItfVersion) {
    error = std::format("Invalid ITF version (0x{:08X})", v);
    return false;
  }
  ItfReader r{f, kind, out, error};
  if (kind == ItfKind::Tile) {
    return r.tile_first(0) && r.list_chunk(0);
  }
  return r.list_chunk(0);
}

}  // namespace fc::assets
