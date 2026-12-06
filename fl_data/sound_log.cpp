#include "fl_data/sound_log.h"

#include <cstdio>
#include <cstring>
#include <format>

#include "engine/assets/vfs.h"
#include "fl_data/crt.h"
#include "fl_data/item_manager.h"

namespace fc::data {

std::string npc_effect_wav(int id) { return std::format("Models/Sounds/NPCEffect/NPCE{:02}.wav", id); }

const char* map_sound_list_file(int map_index) {
  switch (map_index) {
    case 0: case 1: case 4: case 7: case 9: return "PARADISE.TXT";
    case 2: return "SOUTHFISH.TXT";
    case 6: return "FOREST.TXT";
    default: return "BLUEDRAGON.TXT";
  }
}

bool read_sound_log(assets::IgdStream s, SoundLog& out, LoadLog& log) {
  out = SoundLog{};
  std::string line;
  s.get_string(line, 0x100);
  out.declared_count = static_cast<std::int16_t>(c_atoi(std::string_view(line)));
  if (out.declared_count > kSoundLogCapacity) {
    // The original would write past its 19-entry block; the port refuses (x64 hardening).
    log.error("ORIG 0x0041BFD0", std::format("SOUNDLOG.TXT count {} > {}", out.declared_count,
                                             kSoundLogCapacity));
    return false;
  }
  // Offsets of the 8 kept %d targets inside the 0x38-byte entry, in sscanf write order.
  constexpr std::array<int, 8> kOff = {0x00, 0x04, 0x06, 0x0A, 0x0C, 0x20, 0x2C, 0x30};
  for (int i = 0; i < out.declared_count; ++i) {
    line.clear();
    s.get_string(line, 0x100);
    char label[256] = {};
    std::array<int, 9> v{};
    const int n = std::sscanf(line.c_str(), "%255s : %d,%d,%d,%d,%d,%d,%d,%d,%d", label, &v[0],
                              &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7], &v[8]);
    std::array<std::uint8_t, 0x38> mem{};
    for (int k = 0; k < 8 && k + 1 < n; ++k) std::memcpy(mem.data() + kOff[k], &v[k], 4);
    auto rd16 = [&](int o) { std::uint16_t x; std::memcpy(&x, mem.data() + o, 2); return x; };
    auto rd32 = [&](int o) { std::int32_t x; std::memcpy(&x, mem.data() + o, 4); return x; };
    SoundLogEntry e;
    e.label = label;
    e.fields = n;
    e.raw = v;
    e.id = rd32(0x00);
    e.w04 = rd16(0x04);
    e.w06 = rd16(0x06);
    e.w08 = rd16(0x08);
    e.w0a = rd16(0x0A);
    if (e.w0a == 100) e.w08 = 100;  // if (*(short*)) *(short*)(e+8) = 100
    e.v0c = rd32(0x0C);
    e.v20 = rd32(0x20);
    e.v2c = rd32(0x2C);
    e.v30 = rd32(0x30);
    out.entries.push_back(std::move(e));
  }
  return true;
}

// (file part; the WAV loading belongs to the audio phase S1).
bool read_map_sound_list(assets::IgdStream s, const char* file, MapSoundList& out) {
  out = MapSoundList{};
  out.file = file;
  std::string line;
  s.get_string(line, 0x100);
  const std::int16_t count = static_cast<std::int16_t>(c_atoi(std::string_view(line)));
  for (int i = 0; i < count; ++i) {
    line.clear();
    s.get_string(line, 0x100);
    // atoi with: "NPCE08" -> atoi("08").
    const std::int16_t id =
        static_cast<std::int16_t>(line.size() > 4 ? c_atoi(std::string_view(line).substr(4)) : 0);
    out.ids.push_back(id);
    out.wav.push_back(npc_effect_wav(id));
  }
  return true;
}

bool load_sound_log(const assets::Vfs& vfs, SoundLog& out, LoadLog& log) {
  assets::IgdStream s;
  if (!open_ngr(vfs, "SOUNDLOG.TXT", s, log, "FLSoundMgr.cpp:0x107")) {
    log.line("SOUNDLOG.TXT Load Failed.!");  // "%s Load Failed.!"
    return false;
  }
  return read_sound_log(std::move(s), out, log);
}

bool load_map_sound_list(const assets::Vfs& vfs, int map_index, MapSoundList& out, LoadLog& log) {
  const char* file = map_sound_list_file(map_index);
  assets::IgdStream s;
  if (!open_ngr(vfs, file, s, log, "FLSoundMgr.cpp:0x358")) return false;
  return read_map_sound_list(std::move(s), file, out);
}

}  // namespace fc::data
