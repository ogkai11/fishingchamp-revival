#include "engine/assets/ptc.h"

#include <cstring>
#include <format>

#include "engine/assets/chunk_file.h"

namespace fc::assets {
namespace {

bool read_vec3(ChunkFile& f, PtcVec3& v) {
  return f.value(v.x) && f.value(v.y) && f.value(v.z);
}

std::string c_string(const std::array<std::uint8_t, kPtcNameBytes>& raw) {
  const auto* p = reinterpret_cast<const char*>(raw.data());
  return std::string(p, strnlen(p, raw.size()));
}

}  // namespace

// LeParticleSys::Load (IGD) / (file) /: one fread
// per field in this order. kLegacy skips the 0x18-byte bounds read (A-A6-01).
bool parse_ptc(std::span<const std::uint8_t> bytes, PtcDef& out, std::string& error) {
  out = PtcDef{};
  // Pick the layout: the colour count sits at 0x74 (kExe) or 0x5C (kLegacy).
  auto count_at = [&](std::size_t off, std::int32_t& n) {
    if (bytes.size() < off + 4) return false;
    std::memcpy(&n, bytes.data() + off, 4);
    return n >= 0 && n <= kPtcMaxColors;
  };
  std::int32_t n = 0;
  if (count_at(0x74, n) && bytes.size() == ptc_file_size(PtcLayout::kExe, n)) {
    out.layout = PtcLayout::kExe;
  } else if (count_at(0x5C, n) && bytes.size() == ptc_file_size(PtcLayout::kLegacy, n)) {
    out.layout = PtcLayout::kLegacy;
  } else {
    error = std::format("PTC: {} bytes fit neither layout (124/100 + 3*colours + 256)",
                        bytes.size());
    return false;
  }

  ChunkFile f(bytes);
  bool ok = f.value(out.type);
  if (out.layout == PtcLayout::kExe) {
    ok = ok && read_vec3(f, out.bounds_min) && read_vec3(f, out.bounds_max);  // 0x18 B
  }
  ok = ok && f.value(out.count)
       && f.value(out.spread_deg)
       && f.value(out.gravity) && f.value(out.life_min) && f.value(out.life_range)
       && f.value(out.speed_min) && f.value(out.speed_range)
       && f.value(out.point_size) && f.value(out.duration)               // 0x40
       && f.value(out.unused_48)
       && read_vec3(f, out.base_velocity)                                // (0xC)
       && f.value(out.wobble) && f.value(out.wobble_freq_min)
       && f.value(out.wobble_freq_range)
       && f.value(out.wobble_amp_min) && f.value(out.wobble_amp_range)   // 0x68
       && f.value(out.fade_min) && f.value(out.fade_range)               // 0x70
       && f.value(out.spread_x) && f.value(out.spread_z)                 // 0x78
       && f.value(out.color_count);
  if (ok && (out.color_count < 0 || out.color_count > kPtcMaxColors)) {
    error = std::format("PTC: colour count {} outside 0..{}", out.color_count, kPtcMaxColors);
    return false;
  }
  for (std::int32_t i = 0; ok && i < out.color_count; ++i) {  // fread(3) per key
    auto& c = out.colors[static_cast<std::size_t>(i)];
    ok = f.value(c.b0) && f.value(c.b1) && f.value(c.b2);
  }
  ok = ok && f.value(out.loop)
       && f.read(out.texture_raw.data(), out.texture_raw.size());        // char[256]
  if (!ok) {
    error = std::format("PTC: short read at offset {} of {}", f.tell(), bytes.size());
    return false;
  }
  out.texture = c_string(out.texture_raw);
  out.bytes_consumed = static_cast<std::size_t>(f.tell());
  return true;
}

}  // namespace fc::assets
