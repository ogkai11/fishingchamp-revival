// .PTC particle-system definitions (Effect.IGD: FIGHTPTC000-013, COOKER000-002, MONSTER000,
// SNOW; Aquarium.IGD: AQ_*.PTC, FIRE, TWINKLE). Phase A6. Byte spec: docs/formats/ptc.md.
//
// The client has three readers that fread the SAME field order (no tags, no sizes):
//   LeParticleSys::Load(CIGDFile*, name) slot 7 (IGD entry)
//   LeParticleSys::Load(path, texdir) (loose file, unused)
//   FLParticleData::LoadFight "FIGHTPTC%03d.PTC" x14 into records of 0xB0
//   FLParticleData::LoadCooker "COOKER%03d.PTC" x3 (same order)
// FLParticleData keeps the raw record (= LeParticleSys) and copies it into a live
// system later (cooker / fight). This port parses into one PtcDef whose
// fields are named after the LeParticleSys offsets they land on ("P+0x..").
//
// Two layouts exist on disk:
//   kExe    the one all four readers above use (124 + 3*colors + 256 bytes).
//   kLegacy FIRE.PTC and TWINKLE.PTC only: the same fields WITHOUT the 6-float bounds box
//           (100 + 3*colors + 256 bytes). No reader in the exe loads these two names
//           (no string, no format string matches): ASSUMPTION A-A6-01.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <string>

namespace fc::assets {

struct PtcVec3 {
  float x = 0, y = 0, z = 0;
};

// One colour key as stored: 3 bytes; the client packs them as b0 | b1<<8 | b2<<16 (alpha 0),
// i.e. D3DCOLOR blue, green, red.
struct PtcColor {
  std::uint8_t b0 = 0, b1 = 0, b2 = 0;
  std::uint32_t packed() const {
    return std::uint32_t{b0} | (std::uint32_t{b1} << 8) | (std::uint32_t{b2} << 16);
  }
};

enum class PtcLayout { kExe, kLegacy };

inline constexpr int kPtcMaxColors = 5;      // then the 5 key times
inline constexpr int kPtcMaxParticles = 0x200;  // LeParticleSys::SetCount limit
inline constexpr std::size_t kPtcNameBytes = 0x100;

struct PtcDef {
  PtcLayout layout = PtcLayout::kExe;
  // In file order (kExe). "P+" = offset in LeParticleSys, "rec+" = offset in the 0xB0 record
  // of FLParticleData (= P+ minus 4).
  std::uint32_t type = 0;          // 3 = "static": no movement, spawn offset by velocity
  PtcVec3 bounds_min, bounds_max;  // (getters; aquarium
                                   //   uses them for the culling sphere). Absent in kLegacy.
  std::int32_t count = 0;          // particle count (SetCount, 1..0x200)
  std::int32_t spread_deg = 0;     // cone half-angle in degrees (int, fimul)
  float gravity = 0;               // copied into each particle's y acceleration
  float life_min = 0;
  float life_range = 0;
  float speed_min = 0;
  float speed_range = 0;
  float point_size = 0;            // D3DRS_POINTSIZE (render)
  float duration = 0;              // emitter lifetime; <= 0 = forever
  float unused_48 = 0;             // read and copied, no reader found (A-A6-02)
  PtcVec3 base_velocity;           // added to every spawn velocity
  std::int32_t wobble = 0;         // particles sway along x
  std::int32_t wobble_freq_min = 0;    // int, half-period = 1 / (2 * freq)
  std::int32_t wobble_freq_range = 0;
  float wobble_amp_min = 0;
  float wobble_amp_range = 0;
  float fade_min = 0;              // seconds of fade after the life ends (0 = die)
  float fade_range = 0;
  float spread_x = 0;              // spawn box half-size x
  float spread_z = 0;              // spawn box half-size z
  std::int32_t color_count = 0;    // (0..5)
  std::array<PtcColor, kPtcMaxColors> colors{};  // 3 bytes each
  std::int32_t loop = 0;           // dead particles respawn
  std::string texture;             // char[256] up to the first NUL (cp949 bytes as stored)
  std::array<std::uint8_t, kPtcNameBytes> texture_raw{};  // the 256 bytes as stored

  std::size_t bytes_consumed = 0;  // == file size for every shipped file
};

// Size of a file with `colors` colour keys in each layout.
constexpr std::size_t ptc_file_size(PtcLayout layout, std::int32_t colors) {
  return (layout == PtcLayout::kExe ? 124u : 100u) + 3u * static_cast<std::size_t>(colors) +
         kPtcNameBytes;
}

// Parses one .PTC. The layout is picked by the exact file size (the colour count is read at
// the layout's offset first). False with a message on a short read, a colour count outside
// 0..5 (the client would overrun its 5-key table), or a size that fits neither layout.
bool parse_ptc(std::span<const std::uint8_t> bytes, PtcDef& out, std::string& error);

// FLParticleData::LoadFight only reads (and loads) the texture name for these indices;
// the other 9 fight systems are drawn with the texture already bound (the bytes are still in
// the files). The cooker loader reads it for all three.
constexpr bool fight_ptc_reads_texture(int index) {
  return index == 0 || (index >= 10 && index <= 13);
}
inline constexpr int kFightPtcCount = 14;   // loop: 0..0xD
inline constexpr int kCookerPtcCount = 3;   // loop: 0..2

}  // namespace fc::assets
