#include "engine/assets/i2e.h"

#include <cstring>
#include <format>

#include "engine/assets/chunk_file.h"

namespace fc::assets {

// FLSpriteEffect::Load.
bool parse_i2e(std::span<const std::uint8_t> bytes, I2eFile& out, std::string& error) {
  out = I2eFile{};
  ChunkFile f(bytes);
  std::uint32_t magic = 0;
  if (!f.value(magic) || magic != kI2eMagic) {
    error = std::format("I2E: magic 0x{:08X}, expected 0x{:08X}", magic, kI2eMagic);
    return false;
  }
  bool ok = f.read(out.texture_raw.data(), out.texture_raw.size());
  ok = ok && f.value(out.frame_width) && f.value(out.frame_height) &&
       f.value(out.texture_width) && f.value(out.texture_height) && f.value(out.frame_count) &&
       f.value(out.columns) && f.value(out.rows);
  if (!ok) {
    error = std::format("I2E: short header ({} bytes)", bytes.size());
    return false;
  }
  // The client allocates frame_count * 100 bytes without a check; refuse what cannot fit.
  const std::size_t left = bytes.size() - static_cast<std::size_t>(f.tell());
  if (out.frame_count < 0 ||
      static_cast<std::size_t>(out.frame_count) > left / kI2eFrameBytes) {
    error = std::format("I2E: frame count {} does not fit the {} bytes left", out.frame_count,
                        left);
    return false;
  }
  out.frames.resize(static_cast<std::size_t>(out.frame_count));
  for (auto& fr : out.frames) {  // Read(100) per frame
    for (auto& c : fr.corners) ok = ok && f.value(c.x) && f.value(c.y) && f.value(c.z);
    ok = ok && f.value(fr.duration_ms) && f.value(fr.unused_34) && f.value(fr.unused_38);
    for (auto& u : fr.u) ok = ok && f.value(u);
    for (auto& v : fr.v) ok = ok && f.value(v);
    ok = ok && f.value(fr.unused_5c) && f.value(fr.alpha);
  }
  ok = ok && f.value(out.screen_space) && f.value(out.loop);
  if (!ok) {
    error = std::format("I2E: short read at offset {} of {}", f.tell(), bytes.size());
    return false;
  }
  const auto* p = reinterpret_cast<const char*>(out.texture_raw.data());
  out.texture.assign(p, strnlen(p, out.texture_raw.size()));
  out.bytes_consumed = static_cast<std::size_t>(f.tell());
  return true;
}

}  // namespace fc::assets
