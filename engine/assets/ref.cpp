#include "engine/assets/ref.h"

#include <cstring>
#include <format>

#include "engine/assets/chunk_file.h"

namespace fc::assets {
namespace {

bool name260(ChunkFile& f, std::string& out) {
  char raw[kRefRecordBytes - 8];
  if (!f.read(raw, sizeof raw)) return false;
  out.assign(raw, strnlen(raw, sizeof raw));
  return true;
}

}  // namespace

// FLPlayerRod::LoadTrace.
bool parse_ref(std::span<const std::uint8_t> bytes, RefFile& out, std::string& error) {
  out = RefFile{};
  ChunkFile f(bytes);
  std::uint32_t n = 0;
  if (!f.value(n) || n != kRefPointCount) {  // error line 0x1DD
    error = std::format("REF: point count {} (expected {})", n, kRefPointCount);
    return false;
  }
  for (auto& p : out.points) {  // fread(0x218)
    if (!(f.value(p.submesh) && f.value(p.vertex) && name260(f, p.node))) {
      error = "REF: short point block";
      return false;
    }
  }
  if (!f.value(n) || n != kRefClipCount) {  // error line 0x1E9
    error = std::format("REF: clip count {} (expected {})", n, kRefClipCount);
    return false;
  }
  for (auto& c : out.clips) {  // fread(0x324)
    if (!(f.value(c.frame_start) && f.value(c.frame_end) && name260(f, c.clip))) {
      error = "REF: short clip block";
      return false;
    }
  }
  out.bytes_consumed = static_cast<std::size_t>(f.tell());
  return true;
}

}  // namespace fc::assets
