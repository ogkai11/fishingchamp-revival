// FLSoundMgr: BGM per screen/map, sound effects by id, NPC ambient sounds.
//
// Port of FL_MAIN\FLSoundMgr.cpp (object, functions) on top of
// engine/audio (replacing LeSound.dll). Sound tables (file = "Models\Sounds\" + folder + name,
// format "%s%s\%s"):
//
//   effect slots (0x25 entries) loader file
//     0..4 GameEffect01..05.wav FishingEffect\ (startup)
//     5..0x22 FishingEffect01..30.wav FishingEffect\ (sound state 2, 0x11)
//     0x23 second BGM stream FLBG%02d Stream\
// 0x24 main BGM stream FLBG%02d Stream\
// SFX (14) SFX01..14.wav SFXE\ (sound state 2)
//   fighting (15) FightingEffect01..15 Fighting\ (fight start)
//   NPC NPCE%02d.wav from the map list (PARADISE/SOUTHFISH/FOREST/BLUEDRAGON.TXT)
//                                              NPCEffect\ (sound state 2)
//
// Sound states ("SetState"; called from the procs' Init):
//   1 front screens (ServerChoice, MapChoice, CharChoice): FLBG01
//   2 in a zone (MainGame): SFX, NPC list, fishing effects, BGM by map:
//        map 1,7 -> FLBG12 / FLBG11   map 2 -> FLBG13 / FLBG10   map 4,9 -> FLBG12 / FLBG08
//        others (0,3,5,6,8,10) -> FLBG13 / FLBG09      (0x23 / 0x24; 0x24 is the one played)
//   0xE aquarium: FLBG14 0xF: FLBG15
//   0x11 tutorial: FLBG12 in slot 0x23 + fishing effects, nothing played
// Volumes are DirectSound centibels: StreamVolum (BGM) and EffectVolum (everything else) from
// [Sound Option] of SoundLog.ini (0 when the file is missing).
//
// Every play is logged ("PLAY BGM FLBG09.WAV", "PLAY SFX SFX07.WAV (sfx 6)", ...), with the
// real device and with the null device (--no-audio) alike.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "engine/audio/device.h"
#include "fl_main/app_hooks.h"
#include "fl_main/scenario_probes.h"

namespace fc::assets {
class Vfs;
}
namespace fc::data {
struct SoundLog;
}

namespace fc {

class MsvcRand;

namespace sound {
// Slot / index constants used by the original callers (evidence in docs/audio.md).
inline constexpr int kEffectSlots = 0x25;
inline constexpr int kSlotStream2 = 0x23;
inline constexpr int kSlotBgm = 0x24;
inline constexpr int kSfxCount = 14;
inline constexpr int kFightingCount = 15;
inline constexpr int kEffectUiClick = 1;    // GameEffect02: UI pages on event 0x10000
inline constexpr int kSfxLevelUp = 6;       // SFX07: LevelUp handler kind 0
inline constexpr int kSfxGradeUp = 0xB;     // SFX12: same handler, kind 1
inline constexpr int kNpcListScan = 10;     // matches only the first 10 list ids

// option slider 0..9 -> centibels (-10000, -4000, -3500 ... -500, 0).
int volume_from_slider(int slider);

// File of an effect slot ("Models/Sounds/FishingEffect/GameEffect02.wav"); BGM slots need the
// stream number, so they return "".
std::string effect_slot_file(int slot);
std::string sfx_file(int index);        // index 0..13 -> SFXE/SFX01..14.wav
std::string fighting_file(int index);   // index 0..14 -> Fighting/FightingEffect01..15.wav
std::string bgm_file(int number);       // Stream/FLBG%02d.wav
// switch: the two streams of sound state 2 for a map index ({slot 0x23, slot 0x24}).
std::array<int, 2> zone_bgm(int map_index);
}  // namespace sound

class SoundMgr final : public SoundHook {
 public:
  struct Config {
    const assets::Vfs* vfs = nullptr;           // loose files under the game folder
    const data::SoundLog* sound_log = nullptr;  // A2: SOUNDLOG.TXT
    audio::Device* device = nullptr;
    std::filesystem::path profile_dir;          // SoundLog.ini is read/written here first
    // L9: the options store (options.json StreamVolum / EffectVolum, A-L9-01). `load_volumes`
    // returns true when the store has both values; `save_volumes` replaces the SoundLog.ini
    // write. Unset: S1's SoundLog.ini only.
    std::function<bool(int& stream_cb, int& effect_cb)> load_volumes;
    std::function<void(int stream_cb, int effect_cb)> save_volumes;
    std::function<int()> map_index;             // [* 13] (ChannelList row 0)
    std::function<bool()> avatar_flag_fc;       // local avatar [I], default false
    MsvcRand* rng = nullptr;                    // rand()
    std::function<void(const std::string&)> log;
  };

  explicit SoundMgr(Config cfg);
  ~SoundMgr() override;

  // FLApp ctor (FLSoundMgr ctor -> volumes) + (after the device opened:
  // SOUNDLOG, GameEffect01-05).
  void init();
  // releases everything (NPC, effects, SFX, fighting).
  void finish();

  // Main loop, once per frame: advances the sound clock (GetTickCount / LeCTimer replacement)
  // and feeds the device.
  void frame(double dt);

  // --- SoundHook ----------------------------------------------------------------------------
  void on_proc_init(int app_state) override;
  void on_proc_update(int app_state) override;
  bool set_sound_state(int state) override;
  void play_effect(int slot, bool loop) override;
  void stop_effect(int slot) override;
  void play_stream_exclusive(int slot) override;
  void play_sfx(int index) override;
  void load_fighting() override;
  void release_fighting() override;
  void play_fighting(int index, bool loop) override;
  void stop_fighting(int index) override;
  bool effect_playing(int slot) const override;        // G4b: Play-while-playing is a no-op
  bool fighting_playing(int index) const override;
  void bgm_fade_out() override;
  void on_game_hour(int hour) override;
  void update_ambient(float game_hour) override;

  // BGM restart / fade logic, called by the procs' Update.
  void update_bgm();
  // new volumes (centibels), saved (options.json, else SoundLog.ini), applied.
  void set_volumes(int stream_cb, int effect_cb);
  // LeCSoundMgrDS9::SetStreamingPlay / SetSoundPlay: mute flags. Off = plays are skipped
  // (logged as "MUTE ...") and what is playing in that class stops [A-S1-03].
  void set_streaming_play(bool on);
  void set_sound_play(bool on);
  bool streaming_play() const { return streaming_on_; }
  bool sound_play() const { return sound_on_; }

  // --- inspection (tests, scenario) ----------------------------------------------------------
  int sound_state() const { return state_; }
  int stream_volume() const { return stream_volume_; }
  int effect_volume() const { return effect_volume_; }
  bool bgm_on() const { return bgm_on_ != 0; }
  bool bgm_fading() const { return fading_ != 0; }
  const audio::Sound* effect(int slot) const;
  const audio::Sound* sfx(int index) const;
  const audio::Sound* fighting(int index) const;
  std::size_t npc_count() const { return npc_.size(); }
  const audio::Sound* npc(int i) const;
  double clock() const { return now_; }

  // One entry of the active ambient list (0x38 bytes; built from the
  // SOUNDLOG entries whose id is in the map list). Offsets are of the original entry.
  struct Ambient {
    std::int16_t list_index = 0;   // NPC sound index (overwrites the id's high half)
    std::int16_t start_hour = 0;
    std::int16_t end_hour = 0;
    std::int16_t mode = 0;         // 100 = repeat until `threshold` hours, 0 = wait, n = n plays
    std::int16_t mode_reload = 0;
    std::int16_t threshold = 0;
    std::int16_t counter = 0;      // hours counted
    std::int32_t wait = 0;         // (seconds in mode 100, ms in mode 0)
    std::uint64_t tick = 0;        // GetTickCount when the wait started, 0 = none
    std::int32_t day_flag = 0;     // used when the avatar flag is 0
    std::int32_t night_flag = 0;   // used when it is set
    bool played = false;
  };
  const std::vector<Ambient>& ambient() const { return ambient_; }

 private:
  // LeCTimer (start, running, period seconds, repeats).
  struct Timer {
    double start = 0.0;
    bool running = false;
    float period = 0.0f;
    int repeats = 0;
  };
  void timer_start(float period);
  bool timer_expired() const;

  std::unique_ptr<audio::Sound> create(const std::string& file);  // LeCSoundMgrDS9 +4
  bool load_bgm(int number, int slot);
  void load_effects(int which);                                     // (0 fishing, 1 game)
  void release_effects(int which);
  void load_sfx();
  void release_sfx();
  bool load_npc_list(int map_index);
  void release_npc();
  void build_ambient();
  void apply_volumes();
  void read_volumes();
  void write_volumes();                                             // (file part)
  void start(audio::Sound& s, bool loop, bool bgm, const std::string& what);
  void log(const std::string& line) const;
  std::uint64_t tick_ms() const;  // GetTickCount replacement (game time, starts at 1)

  Config cfg_;
  bool inited_ = false;
  std::array<std::unique_ptr<audio::Sound>, sound::kEffectSlots> effects_;
  std::array<std::unique_ptr<audio::Sound>, sound::kSfxCount> sfx_;
  std::array<std::unique_ptr<audio::Sound>, sound::kFightingCount> fighting_;
  std::vector<std::unique_ptr<audio::Sound>> npc_;
  std::vector<std::int16_t> npc_ids_;
  std::vector<Ambient> ambient_;
  std::map<std::string, std::shared_ptr<const audio::Wave>> cache_;
  int state_ = 0;
  int stream_volume_ = 0;
  int effect_volume_ = 0;
  int flag_140_ = 0;         // (set at MainGame init; reader unknown)
  int flag_170_ = 0;         // (set to 1 on every state change; reader unknown)
  int bgm_on_ = 0;
  int fading_ = 0;
  Timer timer_;
  bool streaming_on_ = true;
  bool sound_on_ = true;
  double now_ = 0.0;         // seconds of game time
};

// Scenario command `sound ...` (debug): sfx <i> | effect <slot> [loop] | stop <slot> |
// state <n> | fade | hour <h> | fighting <i> (loads the fighting set first).
class SoundScenarioProbe final : public scenario::SoundProbe {
 public:
  explicit SoundScenarioProbe(SoundMgr& s) : s_(s) {}
  bool act(std::string_view args, std::string& error) override;

 private:
  SoundMgr& s_;
};

}  // namespace fc
