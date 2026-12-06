// SOUNDLOG.TXT and the per-map ambient NPC sound lists (FL_MAIN\FLSoundMgr.cpp).
//
// SOUNDLOG.TXT: line 1 = count (atoi, stored as short), then one line
// per entry parsed with sscanf("%s : %d,%d,%d,%d,%d,%d,%d,%d,%d") (format) into
// 0x38-byte entries (room for 19, the loader zeroes 0x428 bytes). Every %d
// writes 4 bytes, and three targets overlap, so what survives is (entry offsets):
//   int = v1 (sound id: NPCEffect\NPCE<id>.wav)
//   u16 = low 16 bits of v2 (v3's write covers)
//   u16 = low 16 bits of v3, u16 = high 16 bits of v3 (then forced to 100 when the
//                u16 is 100)
//   u16 = low 16 bits of v4 (v5's write covers)
//   int = v5
//   int = v6, int = v7, int = v8; v9 is read and dropped
//   int = the sound manager's volume, not from the file
// Column meanings are OPEN ([I] v2/v3 look like start/end hours 0..24, v4 a chance in %).
//
// Map sound lists: map index 0,1,4,7,9 -> PARADISE.TXT, 2 -> SOUTHFISH.TXT,
// 6 -> FOREST.TXT, any other -> BLUEDRAGON.TXT. Line 1 = count, then lines "NPCE08": the id is
// atoi(line + 4) and the file "Models\Sounds\NPCEffect\NPCE%02d.wav" (format).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "engine/assets/igd_stream.h"
#include "fl_data/load_log.h"

namespace fc::assets {
class Vfs;
}

namespace fc::data {

inline constexpr int kSoundLogCapacity = 19;  // 0x10A dwords / 0x38

struct SoundLogEntry {
  std::string label;          // the %s field ("S07"), dropped by the original
  std::int32_t id = 0;
  std::uint16_t w04 = 0;
  std::uint16_t w06 = 0;
  std::uint16_t w08 = 0;
  std::uint16_t w0a = 0;
  std::int32_t v0c = 0;
  std::int32_t v20 = 0;
  std::int32_t v2c = 0;
  std::int32_t v30 = 0;
  std::int32_t fields = 0;    // sscanf's return value (number of conversions)
  std::array<std::int32_t, 9> raw{};  // the 9 numbers as written in the line, for tools
};

struct SoundLog {
  std::int16_t declared_count = 0;
  std::vector<SoundLogEntry> entries;
};

struct MapSoundList {
  std::string file;                  // "FOREST.TXT"
  std::vector<std::int16_t> ids;
  std::vector<std::string> wav;      // "Models/Sounds/NPCEffect/NPCE08.wav" (relative to game)
};

// "Models/Sounds/NPCEffect/NPCE%02d.wav".
std::string npc_effect_wav(int id);
const char* map_sound_list_file(int map_index);

bool read_sound_log(assets::IgdStream s, SoundLog& out, LoadLog& log);
bool read_map_sound_list(assets::IgdStream s, const char* file, MapSoundList& out);

bool load_sound_log(const assets::Vfs& vfs, SoundLog& out, LoadLog& log);
bool load_map_sound_list(const assets::Vfs& vfs, int map_index, MapSoundList& out, LoadLog& log);

}  // namespace fc::data
