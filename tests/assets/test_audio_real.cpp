// S1 acceptance on the REAL install (label "assets": fails, never skips, without the game).
//   * every one of the 92 .wav files under Models\Sounds loads, and what was decoded matches
//     the header (rate, channels, bits, frame count = data size / block_align)
//   * the ported FLSoundMgr tables name files that exist, and the manager drives BGM / SFX /
//     NPC ambient on the null device like the original
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <format>
#include <map>
#include <string>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/audio/device.h"
#include "engine/audio/wav.h"
#include "engine/core/config.h"
#include "engine/core/msvc_rand.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "fl_data/sound_log.h"
#include "fl_main/fl_app.h"
#include "fl_main/sound_mgr.h"

namespace {

std::filesystem::path game_dir() { return fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir()).path; }

const fc::assets::Vfs& vfs() {
  static fc::assets::Vfs v;
  static bool mounted = false;
  if (!mounted) {
    std::string error;
    mounted = v.mount(game_dir(), error);
    INFO("mount: " << error);
    REQUIRE(mounted);
  }
  return v;
}

std::uint32_t rd32(const std::vector<std::uint8_t>& b, std::size_t o) {
  return b[o] | (b[o + 1] << 8) | (b[o + 2] << 16) | (static_cast<std::uint32_t>(b[o + 3]) << 24);
}

}  // namespace

TEST_CASE("S1: all 92 WAV files load and match their headers", "[assets][audio]") {
  const std::filesystem::path root = game_dir() / L"Models" / L"Sounds";
  REQUIRE(std::filesystem::is_directory(root));
  int files = 0;
  std::map<std::string, int> formats;  // "rate/channels/bits" -> count
  for (const auto& e : std::filesystem::recursive_directory_iterator(root)) {
    if (!e.is_regular_file()) continue;
    std::string ext = e.path().extension().string();
    for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (ext != ".wav") continue;
    ++files;
    const std::string rel = std::filesystem::relative(e.path(), game_dir()).generic_string();
    std::vector<std::uint8_t> bytes;
    std::string err;
    REQUIRE(vfs().read_loose(rel, bytes, err));
    fc::audio::Wave w;
    INFO(rel << ": " << err);
    REQUIRE(fc::audio::parse_wav(bytes, w, err));
    const fc::audio::WavHeader& h = w.header;
    // The decoded sound is what the header says it is.
    CHECK(h.format_tag == 1);
    CHECK(w.rate == static_cast<int>(h.sample_rate));
    CHECK(w.channels == h.channels);
    CHECK(h.block_align == h.channels * h.bits / 8);
    CHECK(h.byte_rate == h.sample_rate * h.block_align);
    CHECK(w.frames() == h.data_size / h.block_align);
    CHECK(h.data_offset + h.data_size <= bytes.size());
    CHECK(h.riff_size + 8 == bytes.size());
    // Independent look at the raw fmt fields (first "fmt " chunk of every shipped file is at 12).
    CHECK(rd32(bytes, 24) == h.sample_rate);
    CHECK(w.frames() > 0);
    formats[std::format("{}/{}/{}", h.sample_rate, h.channels, h.bits)]++;
  }
  CHECK(files == 92);
  // The install's mix (R01 §6 sampled the same: 22050 stereo, 44100 mono, 22050 mono, 16000 mono).
  CHECK(formats["22050/2/16"] == 39);
  CHECK(formats["44100/1/16"] == 34);
  CHECK(formats["22050/1/16"] == 18);
  CHECK(formats["16000/1/16"] == 1);
  CHECK(formats.size() == 4);
}

TEST_CASE("S1: the ported tables name existing files", "[assets][audio]") {
  for (int slot = 0; slot < 0x23; ++slot) CHECK(vfs().exists_loose(fc::sound::effect_slot_file(slot)));
  for (int i = 0; i < fc::sound::kSfxCount; ++i) CHECK(vfs().exists_loose(fc::sound::sfx_file(i)));
  for (int i = 0; i < fc::sound::kFightingCount; ++i) CHECK(vfs().exists_loose(fc::sound::fighting_file(i)));
  for (int map = 0; map < 11; ++map) {
    for (int n : fc::sound::zone_bgm(map)) CHECK(vfs().exists_loose(fc::sound::bgm_file(n)));
  }
  for (int n : {1, 0xE, 0xF, 0xC}) CHECK(vfs().exists_loose(fc::sound::bgm_file(n)));
  CHECK(fc::sound::zone_bgm(6) == std::array<int, 2>{0xD, 0x9});  // Forest
  CHECK(fc::sound::zone_bgm(1) == std::array<int, 2>{0xC, 0xB});
  CHECK(fc::sound::volume_from_slider(0) == -10000);
  CHECK(fc::sound::volume_from_slider(2) == -3500);
  CHECK(fc::sound::volume_from_slider(9) == 0);
}

TEST_CASE("S1: FLSoundMgr on the null device", "[assets][audio]") {
  fc::audio::Device dev;
  fc::audio::Device::Desc desc;
  desc.null_device = true;
  std::string err;
  REQUIRE(dev.open(desc, err));
  fc::data::SoundLog log_table;
  fc::data::LoadLog ll;
  REQUIRE(fc::data::load_sound_log(vfs(), log_table, ll));
  std::vector<std::string> lines;
  bool avatar_flag = false;
  fc::MsvcRand rng(1);
  fc::SoundMgr::Config cfg;
  cfg.vfs = &vfs();
  cfg.sound_log = &log_table;
  cfg.device = &dev;
  cfg.map_index = [] { return 6; };  // Bamboo Forest
  cfg.avatar_flag_fc = [&] { return avatar_flag; };
  cfg.rng = &rng;
  cfg.log = [&](const std::string& l) { lines.push_back(l); };
  fc::SoundMgr s(std::move(cfg));
  s.init();
  auto step = [&](double seconds) {
    for (int i = 0; i < static_cast<int>(seconds * 60.0 + 0.5); ++i) {
      s.on_proc_update(fc::FLApp::kMainGame);
      s.frame(1.0 / 60.0);
    }
  };
  auto logged = [&](const std::string& text) {
    for (const auto& l : lines) {
      if (l == text) return true;
    }
    return false;
  };
  REQUIRE(s.effect(0) != nullptr);  // GameEffect01-05 at startup
  CHECK(s.effect(0)->name() == "GAMEEFFECT01.WAV");
  CHECK(s.sfx(0) == nullptr);       // SFX only in sound state 2

  // Front screens: FLBG01 at once, looping.
  s.on_proc_init(fc::FLApp::kServerChoice);
  CHECK(s.sound_state() == 1);
  REQUIRE(s.effect(0x24) != nullptr);
  CHECK(s.effect(0x24)->name() == "FLBG01.WAV");
  CHECK(s.effect(0x24)->playing());
  CHECK(logged("PLAY BGM FLBG01.WAV (loop)"));
  s.on_proc_init(fc::FLApp::kCharChoice);  // same state: nothing changes
  CHECK(s.effect(0x24)->playing());

  // The zone: FLBG13 / FLBG09, SFX, fishing effects, the Forest NPC list.
  s.on_proc_init(fc::FLApp::kMainGame);
  CHECK(s.sound_state() == 2);
  CHECK(s.effect(0x23)->name() == "FLBG13.WAV");
  CHECK(s.effect(0x24)->name() == "FLBG09.WAV");
  CHECK_FALSE(s.effect(0x24)->playing());  // starts on the first update (timer 0)
  CHECK(s.effect(5)->name() == "FISHINGEFFECT01.WAV");
  CHECK(s.effect(0x22)->name() == "FISHINGEFFECT30.WAV");
  CHECK(s.sfx(6)->name() == "SFX07.WAV");
  CHECK(s.npc_count() == 10);
  CHECK(s.ambient().size() == 6);
  step(1.0 / 60.0);
  CHECK(s.effect(0x24)->playing());
  CHECK(logged("PLAY BGM FLBG09.WAV (loop)"));

  s.play_sfx(fc::sound::kSfxLevelUp);
  CHECK(s.sfx(6)->playing());
  CHECK(logged("PLAY SFX SFX07.WAV (sfx 6)"));
  s.play_effect(fc::sound::kEffectUiClick, false);
  CHECK(logged("PLAY SFX GAMEEFFECT02.WAV (effect 1)"));

  // Cast: fade out by 500 cB per second down to -5000 (10 s), then stop; with the avatar flag
  // clear the BGM comes back 6 s later.
  avatar_flag = true;
  s.bgm_fade_out();
  CHECK(s.bgm_fading());
  step(1.1);
  CHECK(s.effect(0x24)->volume() == -500);
  step(9.5);
  CHECK(s.effect(0x24)->volume() == -5000);
  step(1.5);
  CHECK_FALSE(s.effect(0x24)->playing());
  CHECK_FALSE(s.bgm_fading());
  step(10.0);
  CHECK_FALSE(s.effect(0x24)->playing());  // flag set: stays off
  avatar_flag = false;
  step(5.9);
  CHECK_FALSE(s.effect(0x24)->playing());
  step(0.2);
  CHECK(s.effect(0x24)->playing());
  CHECK(s.effect(0x24)->volume() == 0);  // played again at the stream volume

  // NPC ambient (SOUNDLOG x FOREST.TXT). Order of the active list = list positions:
  // NPCE08 (S08), NPCE09, NPCE16, NPCE20, NPCE24, NPCE25.
  REQUIRE(s.ambient().size() == 6);
  CHECK(s.ambient()[0].list_index == 0);
  CHECK(s.ambient()[5].list_index == 5);
  CHECK(s.ambient()[5].mode == 100);  // S25: 12..24 h, w0a 100 forces +8 to 100
  // Daytime 13:00 (avatar flag clear -> flags): only S25 is on; mode 100 plays it.
  s.update_ambient(13.0f);
  CHECK(s.npc(5)->playing());
  CHECK(logged("PLAY NPC NPCE25.WAV"));
  CHECK_FALSE(s.npc(0)->playing());
  // Avatar flag set (flags): S08 (0..24 h, mode 0, threshold 1) waits for one counted hour,
  // then rand() % 75 seconds (MsvcRand(1) first value 41), then plays once (mode reload 1).
  avatar_flag = true;
  s.on_game_hour(13);
  CHECK(s.ambient()[0].counter == 1);
  s.update_ambient(13.0f);
  CHECK(s.ambient()[0].wait == 41000);
  CHECK(s.ambient()[0].counter == 0);
  for (int i = 0; i < 41 * 60 + 30; ++i) {
    s.frame(1.0 / 60.0);
    s.update_ambient(13.0f);
  }
  CHECK(logged("PLAY NPC NPCE08.WAV"));
  CHECK(s.ambient()[0].mode == 0);  // one play used up
  avatar_flag = false;

  // Mute flags.
  s.set_streaming_play(false);
  CHECK_FALSE(s.effect(0x24)->playing());
  s.set_sound_play(false);
  s.play_sfx(3);
  CHECK_FALSE(s.sfx(3)->playing());
  CHECK(logged("MUTE SFX SFX04.WAV (sfx 3)"));

  // Leaving the zone releases the zone sounds.
  s.on_proc_init(fc::FLApp::kAquarium);
  CHECK(s.sound_state() == 0xE);
  CHECK(s.sfx(6) == nullptr);
  CHECK(s.npc_count() == 0);
  CHECK(s.effect(0x24)->name() == "FLBG14.WAV");
}
