// The game options (phase L9): what the original keeps in the registry key
// HKLM\Software\BETO\FishingOn (FLGameInfo / FLFishingPoll / FLSoundMgr) and in
// Models\Sounds\SoundLog.ini, stored as `<profile-dir>\options.json` with the original value
// names as the field names (ASSUMPTION A-L9-01):
//
//   StreamVolum int centibels, BGM volume SoundLog.ini [Sound Option]
//   EffectVolum  int  centibels, every other sound   SoundLog.ini [Sound Option]
//   MapOption    int  0 = texture details Low (the default terrain path), 1 = High
//                     registry DWORD (read, write; no rendering effect, A-R3-01)
//   bUsePoll int the fight's reel input: 0 keyboard + mouse buttons,
//                     1 mouse circles (the original's 2 = the USB fishing pole is not supported,
//                     A-L9-02); registry BYTE (read, write)
//   FishingPoll [b0, b1] the pole device's two settings (registry 2 bytes, default 1, 2)
//   bMotor int the pole's vibration motor (registry DWORD, default 1)
//
// A missing file or field keeps its default; the volumes then come from SoundLog.ini as S1
// read them (A-S1-02). Every write rewrites the whole file (temp file + rename).
#pragma once

#include <array>
#include <filesystem>
#include <optional>
#include <string>

namespace fc {

struct GameOptions {
  std::optional<int> stream_volume;  // StreamVolum (unset: SoundLog.ini / 0)
  std::optional<int> effect_volume;  // EffectVolum
  int map_option = 0;                // MapOption (writes 0 the first time)
  int reel_scheme = 0;               // bUsePoll
  std::array<int, 2> fishing_poll{1, 2};  // FishingPoll
  int motor = 1;                     // bMotor
};

// Reads `file`. A missing file gives the defaults and `true`; a broken file gives the defaults,
// `false` and the reason. Unknown fields are ignored; out-of-range values fall back to the default.
bool load_game_options(const std::filesystem::path& file, GameOptions& out, std::string& error);
// Writes all fields (pretty JSON). False + reason on an I/O error.
bool save_game_options(const std::filesystem::path& file, const GameOptions& in, std::string& error);

// The options of one run: the file, the values, and save-on-change.
class OptionsStore {
 public:
  OptionsStore() = default;
  explicit OptionsStore(std::filesystem::path file);
  // Loads the file; returns false (with the reason) on a broken file, the defaults stay.
  bool load(std::string& error);
  bool save(std::string& error) const;
  GameOptions& values() { return values_; }
  const GameOptions& values() const { return values_; }
  const std::filesystem::path& file() const { return file_; }

 private:
  std::filesystem::path file_;
  GameOptions values_;
};

}  // namespace fc
