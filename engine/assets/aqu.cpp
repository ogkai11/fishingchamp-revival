#include "engine/assets/aqu.h"

#include <cstring>
#include <format>

#include "engine/assets/chunk_file.h"

namespace fc::assets {
namespace {

bool vec3(ChunkFile& f, AquVec3& v) { return f.value(v.x) && f.value(v.y) && f.value(v.z); }

bool name256(ChunkFile& f, std::string& out) {
  char raw[256];
  if (!f.read(raw, sizeof raw)) return false;
  out.assign(raw, strnlen(raw, sizeof raw));
  return true;
}

// A count read from the file must leave room for `count` records of at least `min_bytes` each.
bool count_fits(const ChunkFile& f, std::int64_t count, std::size_t min_bytes) {
  if (count < 0) return false;
  const std::uint64_t left = f.size() > f.tell() ? f.size() - f.tell() : 0;
  return static_cast<std::uint64_t>(count) <= left / min_bytes;
}

}  // namespace

// FLAquariumProc::LoadAquarium, the file reads in order.
bool parse_aqu(std::span<const std::uint8_t> bytes, AquFile& out, std::string& error) {
  out = AquFile{};
  ChunkFile f(bytes);
  auto fail = [&](const char* what) {
    error = std::format("AQU: {} at offset {} of {}", what, f.tell(), bytes.size());
    return false;
  };

  std::uint32_t n = 0;
  if (!f.value(n) || !count_fits(f, n, 0x24)) return fail("bad view count");  // Read(4)
  out.views.resize(n);
  for (auto& v : out.views) {  // Read(n * 0x24)
    if (!vec3(f, v.a) || !vec3(f, v.b) || !vec3(f, v.c)) return fail("short view");
  }
  if (!(f.value(out.size_x) && f.value(out.size_y) && f.value(out.size_z) &&
        f.value(out.form_80) && f.value(out.water_height) && f.value(out.wall_count) &&
        f.value(out.wall_mode) && vec3(f, out.ambient) && vec3(f, out.light_dir))) {
    return fail("short header");
  }
  if (!(name256(f, out.water_texture) && f.value(out.water_param) &&
        name256(f, out.reflect_texture) && f.value(out.reflect_param))) {
    return fail("short water block");
  }
  // for (i = 0; i <= form->wall_count; ++i)
  if (!count_fits(f, std::int64_t{out.wall_count} + 1, 256)) return fail("bad wall count");
  out.wall_textures.resize(static_cast<std::size_t>(out.wall_count) + 1);
  for (auto& t : out.wall_textures) {
    if (!name256(f, t)) return fail("short wall texture");
  }
  if (!f.value(n) || !count_fits(f, n, 256 + 0x44 + 4)) return fail("bad object count");
  out.objects.resize(n);
  for (auto& o : out.objects) {
    if (!name256(f, o.model)) return fail("short object name");
    for (auto& x : o.transform) {  // Read(0x44)
      if (!f.value(x)) return fail("short object transform");
    }
    if (!f.value(o.matrix_tag)) return fail("short object transform");
    if (!f.value(o.flags)) return fail("short object flags");
  }
  if (!(f.value(out.pair_count) && f.value(out.form_14) && f.value(out.form_18))) {
    return fail("short pair header");
  }
  if (!count_fits(f, out.pair_count, 8)) return fail("bad pair count");
  out.pairs.resize(out.pair_count);
  for (auto& p : out.pairs) {  // operator new(count * 8), Read(count * 8)
    if (!f.value(p[0]) || !f.value(p[1])) return fail("short pair");
  }
  if (!f.value(n) || !count_fits(f, n, 256 + 12)) return fail("bad particle count");
  out.particles.resize(n);
  for (auto& p : out.particles) {
    if (!name256(f, p.ptc) || !vec3(f, p.position)) return fail("short particle");
  }
  if (!f.value(n) || !count_fits(f, n, 12 + 4 + 256)) return fail("bad sprite count");
  out.sprites.resize(n);
  for (auto& s : out.sprites) {
    if (!vec3(f, s.position) || !f.value(s.size_bits) || !name256(f, s.texture)) {
      return fail("short sprite");
    }
  }
  out.bytes_consumed = static_cast<std::size_t>(f.tell());
  return true;
}

}  // namespace fc::assets
