#include "fl_main/sound_mgr.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <format>

#include "engine/assets/vfs.h"
#include "engine/core/msvc_rand.h"
#include "fl_data/sound_log.h"
#include "fl_main/fl_app.h"

namespace fc {

namespace sound {

int volume_from_slider(int slider) {
  // the two option sliders (stream, effect) through the same ladder.
  static constexpr int kLadder[10] = {-10000, -4000, -3500, -3000, -2500, -2000, -1500, -1000, -500, 0};
  if (slider < 1) return kLadder[0];
  if (slider >= 10) return slider;  // the original leaves values >= 10 unchanged
  return kLadder[slider];
}

std::string effect_slot_file(int slot) {
  // "%s%02d.wav" with "GameEffect" (slots 0..4, numbers 1..5) or "FishingEffect"
  // (slots 5..0x22, numbers 1..30), both in the FishingEffect folder.
  if (slot >= 0 && slot < 5) return std::format("Models/Sounds/FishingEffect/GameEffect{:02}.wav", slot + 1);
  if (slot >= 5 && slot < 0x23) return std::format("Models/Sounds/FishingEffect/FishingEffect{:02}.wav", slot - 4);
  return {};
}

std::string sfx_file(int index) { return std::format("Models/Sounds/SFXE/SFX{:02}.wav", index + 1); }
std::string fighting_file(int index) {
  return std::format("Models/Sounds/Fighting/FightingEffect{:02}.wav", index + 1);
}
std::string bgm_file(int number) { return std::format("Models/Sounds/Stream/FLBG{:02}.wav", number); }

std::array<int, 2> zone_bgm(int map_index) {
  switch (map_index) {  // sound state 2
    case 1:
    case 7: return {0xC, 0xB};
    case 2: return {0xD, 0xA};
    case 4:
    case 9: return {0xC, 0x8};
    default: return {0xD, 0x9};
  }
}

}  // namespace sound

namespace {

std::string upper_name(const std::string& path) {
  std::string n = path.substr(path.find_last_of("/\\") + 1);
  for (char& c : n) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return n;
}

}  // namespace

SoundMgr::SoundMgr(Config cfg) : cfg_(std::move(cfg)) {}

SoundMgr::~SoundMgr() { finish(); }

void SoundMgr::log(const std::string& line) const {
  if (cfg_.log) cfg_.log(line);
}

std::uint64_t SoundMgr::tick_ms() const { return 1 + static_cast<std::uint64_t>(now_ * 1000.0); }

void SoundMgr::timer_start(float period) {
  timer_.start = now_;
  timer_.running = true;
  timer_.period = period;
  timer_.repeats = 0;
}

bool SoundMgr::timer_expired() const { return timer_.running && static_cast<double>(timer_.period) <= now_ - timer_.start; }

// ---------------------------------------------------------------- setup

void SoundMgr::init() {
  read_volumes();  // FLSoundMgr ctor
  if (cfg_.device == nullptr || !cfg_.device->is_open()) return;  // no sound at all
  inited_ = true;
  load_effects(1);  // GameEffect01-05 (SOUNDLOG is A2's table)
}

void SoundMgr::finish() {
  if (!inited_) return;
  release_npc();
  release_effects(0);
  release_effects(1);
  release_sfx();
  release_fighting();
  for (auto& e : effects_) e.reset();
  inited_ = false;
}

void SoundMgr::read_volumes() {
  // GetPrivateProfileInt("Sound Option", "StreamVolum"/"EffectVolum", 1,
  // "Models\Sounds\SoundLog.ini"); when the file is missing both are 0 (and the original writes
  // 0/0 into the game folder). Ours: the profile copy first, then the game folder's (read only),
  // then 0/0 written to the profile folder [A-S1-02].
  stream_volume_ = 0;
  effect_volume_ = 0;
  if (cfg_.load_volumes && cfg_.load_volumes(stream_volume_, effect_volume_)) {  // L9: options.json
    log(std::format("Sound volumes: stream {}, effect {} (options.json)", stream_volume_, effect_volume_));
    return;
  }
  stream_volume_ = 0;
  effect_volume_ = 0;
  std::vector<std::filesystem::path> candidates;
  if (!cfg_.profile_dir.empty()) candidates.push_back(cfg_.profile_dir / L"SoundLog.ini");
  if (cfg_.vfs != nullptr) candidates.push_back(cfg_.vfs->loose_path("Models/Sounds/SoundLog.ini"));
  for (const auto& p : candidates) {
    if (p.empty() || !std::filesystem::exists(p)) continue;
    stream_volume_ = static_cast<int>(GetPrivateProfileIntW(L"Sound Option", L"StreamVolum", 1, p.c_str()));
    effect_volume_ = static_cast<int>(GetPrivateProfileIntW(L"Sound Option", L"EffectVolum", 1, p.c_str()));
    log(std::format("Sound volumes: stream {}, effect {} ({})", stream_volume_, effect_volume_,
                    p.filename().string()));
    return;
  }
  write_volumes();
}

void SoundMgr::write_volumes() {
  if (cfg_.save_volumes) {  // L9: options.json instead of SoundLog.ini (A-L9-01)
    cfg_.save_volumes(stream_volume_, effect_volume_);
    return;
  }
  if (cfg_.profile_dir.empty()) return;
  std::error_code ec;
  std::filesystem::create_directories(cfg_.profile_dir, ec);
  const std::filesystem::path p = cfg_.profile_dir / L"SoundLog.ini";
  WritePrivateProfileStringW(L"Sound Option", L"StreamVolum", std::to_wstring(stream_volume_).c_str(), p.c_str());
  WritePrivateProfileStringW(L"Sound Option", L"EffectVolum", std::to_wstring(effect_volume_).c_str(), p.c_str());
}

void SoundMgr::set_volumes(int stream_cb, int effect_cb) {
  stream_volume_ = stream_cb;
  effect_volume_ = effect_cb;
  write_volumes();
  apply_volumes();
}

void SoundMgr::apply_volumes() {
  // playing NPC sounds get the effect volume, both streams the stream volume.
  if (!inited_) return;
  for (auto& s : npc_) {
    if (s && s->playing()) s->set_volume(effect_volume_);
  }
  if (effects_[sound::kSlotStream2]) effects_[sound::kSlotStream2]->set_volume(stream_volume_);
  if (effects_[sound::kSlotBgm]) effects_[sound::kSlotBgm]->set_volume(stream_volume_);
}

std::unique_ptr<audio::Sound> SoundMgr::create(const std::string& file) {
  // LeCSoundMgrDS9 +4 Create(path, 0xC0, guid, 1). Decoded waves are shared by path.
  auto it = cache_.find(file);
  std::shared_ptr<const audio::Wave> wave;
  if (it != cache_.end()) {
    wave = it->second;
  } else {
    std::vector<std::uint8_t> bytes;
    std::string err;
    auto w = std::make_shared<audio::Wave>();
    if (cfg_.vfs == nullptr || !cfg_.vfs->read_loose(file, bytes, err) || !audio::parse_wav(bytes, *w, err)) {
      log(std::format("Sound load failed: {} ({})", file, err.empty() ? "no game folder" : err));
      return nullptr;
    }
    wave = w;
    cache_.emplace(file, wave);
  }
  return std::make_unique<audio::Sound>(cfg_.device->mixer(), wave, upper_name(file));
}

bool SoundMgr::load_bgm(int number, int slot) {
  // stop + release the slot, then Create "Models\Sounds\Stream\FLBG%02d.wav".
  if (!inited_) return false;
  auto& s = effects_[static_cast<std::size_t>(slot)];
  if (s) {
    s->stop();
    s.reset();
  }
  s = create(sound::bgm_file(number));
  return s != nullptr;
}

void SoundMgr::load_effects(int which) {
  // which 0 -> FishingEffect01..30 into slots 5..0x22, 1 -> GameEffect01..05
  // into slots 0..4. Releases the range first.
  if (!inited_) return;
  release_effects(which);
  const int first = which == 0 ? 5 : 0;
  const int last = which == 0 ? 0x23 : 5;
  for (int slot = first; slot < last; ++slot) effects_[static_cast<std::size_t>(slot)] = create(sound::effect_slot_file(slot));
}

void SoundMgr::release_effects(int which) {
  const int first = which == 0 ? 5 : 0;
  const int last = which == 0 ? 0x23 : 5;
  for (int slot = first; slot < last; ++slot) effects_[static_cast<std::size_t>(slot)].reset();
}

void SoundMgr::load_sfx() {
  if (!inited_) return;
  for (int i = 0; i < sound::kSfxCount; ++i) sfx_[static_cast<std::size_t>(i)] = create(sound::sfx_file(i));
}

void SoundMgr::release_sfx() {
  for (auto& s : sfx_) s.reset();
}

void SoundMgr::load_fighting() {
  if (!inited_) return;
  for (int i = 0; i < sound::kFightingCount; ++i) fighting_[static_cast<std::size_t>(i)] = create(sound::fighting_file(i));
}

void SoundMgr::release_fighting() {
  for (auto& s : fighting_) s.reset();
}

bool SoundMgr::load_npc_list(int map_index) {
  // map list from NGR.IGD (A2 reader), one sound per line.
  if (!inited_) return false;
  release_npc();
  if (cfg_.vfs == nullptr) return true;
  data::MapSoundList list;
  data::LoadLog lg;
  if (!data::load_map_sound_list(*cfg_.vfs, map_index, list, lg)) {
    for (const std::string& e : lg.errors) log(e);
    return true;  // the original logs and returns 1
  }
  npc_ids_ = list.ids;
  for (const std::string& file : list.wav) npc_.push_back(create(file));
  return true;
}

void SoundMgr::release_npc() {
  npc_.clear();
  npc_ids_.clear();
}

void SoundMgr::build_ambient() {
  // for list positions 0..9 (outer) and the 19 SOUNDLOG entries (inner), every
  // entry whose id (low 16 bits) equals the non-zero list id is copied, and its +2 becomes the
  // list position.
  ambient_.clear();
  if (cfg_.sound_log == nullptr) return;
  for (int pos = 0; pos < sound::kNpcListScan; ++pos) {
    const std::int16_t id = pos < static_cast<int>(npc_ids_.size()) ? npc_ids_[static_cast<std::size_t>(pos)] : 0;
    if (id == 0) continue;
    for (const data::SoundLogEntry& e : cfg_.sound_log->entries) {
      if (static_cast<std::int16_t>(e.id) != id) continue;
      Ambient a;
      a.list_index = static_cast<std::int16_t>(pos);
      a.start_hour = static_cast<std::int16_t>(e.w04);
      a.end_hour = static_cast<std::int16_t>(e.w06);
      a.mode = static_cast<std::int16_t>(e.w08);
      a.mode_reload = static_cast<std::int16_t>(e.w0a);
      a.threshold = static_cast<std::int16_t>(e.v0c & 0xFFFF);
      a.counter = static_cast<std::int16_t>((static_cast<std::uint32_t>(e.v0c) >> 16) & 0xFFFF);
      a.day_flag = e.v2c;
      a.night_flag = e.v30;
      ambient_.push_back(a);
    }
  }
}

// ---------------------------------------------------------------- playing

void SoundMgr::start(audio::Sound& s, bool loop, bool bgm, const std::string& what) {
  const bool on = bgm ? streaming_on_ : sound_on_;
  if (!on) {
    log(std::format("MUTE {} {}", bgm ? "BGM" : "SFX", what));
    return;
  }
  s.play(loop);
  log(std::format("PLAY {} {}{}", bgm ? "BGM" : "SFX", what, loop ? " (loop)" : ""));
}

void SoundMgr::play_effect(int slot, bool loop) {
  // slot < 0x25; streams get the stream volume, the rest the effect volume;
  // Play(0, loop).
  if (!inited_ || slot < 0 || slot >= sound::kEffectSlots) return;
  audio::Sound* s = effects_[static_cast<std::size_t>(slot)].get();
  if (s == nullptr) return;
  const bool bgm = slot == sound::kSlotBgm || slot == sound::kSlotStream2;
  s->set_volume(bgm ? stream_volume_ : effect_volume_);
  start(*s, loop, bgm, bgm ? s->name() : std::format("{} (effect {})", s->name(), slot));
}

void SoundMgr::stop_effect(int slot) {
  // Stop, then (rewind) [I].
  if (!inited_ || slot < 0 || slot >= sound::kEffectSlots) return;
  audio::Sound* s = effects_[static_cast<std::size_t>(slot)].get();
  if (s == nullptr) return;
  if (s->playing()) log(std::format("STOP {}", s->name()));
  s->stop();
  s->rewind();
}

void SoundMgr::play_stream_exclusive(int slot) {
  // (with 0x23): stops the NPC sounds, plays the slot looped at the
  // stream volume, clears the ambient waits.
  if (!inited_ || slot < 0 || slot >= sound::kEffectSlots) return;
  for (auto& n : npc_) {
    if (n && n->playing()) n->stop();
  }
  audio::Sound* s = effects_[static_cast<std::size_t>(slot)].get();
  if (s == nullptr) return;
  s->set_volume(stream_volume_);
  start(*s, true, true, s->name());
  for (Ambient& a : ambient_) a.wait = 0;
}

void SoundMgr::play_sfx(int index) {
  // effect volume, Play(0, 0). The original has no range check.
  if (!inited_ || index < 0 || index >= sound::kSfxCount) return;
  audio::Sound* s = sfx_[static_cast<std::size_t>(index)].get();
  if (s == nullptr) return;
  s->set_volume(effect_volume_);
  start(*s, false, false, std::format("{} (sfx {})", s->name(), index));
}

void SoundMgr::play_fighting(int index, bool loop) {
  if (!inited_ || index < 0 || index >= sound::kFightingCount) return;
  audio::Sound* s = fighting_[static_cast<std::size_t>(index)].get();
  if (s == nullptr) return;
  s->set_volume(effect_volume_);
  start(*s, loop, false, std::format("{} (fighting {})", s->name(), index));
}

bool SoundMgr::effect_playing(int slot) const {
  if (!inited_ || slot < 0 || slot >= sound::kEffectSlots) return false;
  const audio::Sound* s = effects_[static_cast<std::size_t>(slot)].get();
  return s != nullptr && s->playing();
}

bool SoundMgr::fighting_playing(int index) const {
  if (!inited_ || index < 0 || index >= sound::kFightingCount) return false;
  const audio::Sound* s = fighting_[static_cast<std::size_t>(index)].get();
  return s != nullptr && s->playing();
}

void SoundMgr::stop_fighting(int index) {
  // Stop + rewind.
  if (!inited_ || index < 0 || index >= sound::kFightingCount) return;
  if (audio::Sound* s = fighting_[static_cast<std::size_t>(index)].get()) {
    s->stop();
    s->rewind();
  }
}

void SoundMgr::set_streaming_play(bool on) {
  streaming_on_ = on;
  if (on) return;
  for (int slot : {sound::kSlotStream2, sound::kSlotBgm}) {
    if (effects_[static_cast<std::size_t>(slot)]) effects_[static_cast<std::size_t>(slot)]->stop();
  }
}

void SoundMgr::set_sound_play(bool on) {
  sound_on_ = on;
  if (on) return;
  for (int slot = 0; slot < sound::kSlotStream2; ++slot) {
    if (effects_[static_cast<std::size_t>(slot)]) effects_[static_cast<std::size_t>(slot)]->stop();
  }
  for (auto& s : sfx_) if (s) s->stop();
  for (auto& s : fighting_) if (s) s->stop();
  for (auto& s : npc_) if (s) s->stop();
}

// ---------------------------------------------------------------- states

void SoundMgr::on_proc_init(int app_state) {
  switch (app_state) {
    case FLApp::kServerChoice:
    case FLApp::kMapChoice:
    case FLApp::kCharChoice:
      set_sound_state(1);
      break;
    case FLApp::kAquarium:
      set_sound_state(0xE);
      break;
    case FLApp::kTutorial:
      set_sound_state(0x11);
      break;
    case FLApp::kMainGame:
      flag_140_ = 1;
      set_sound_state(2);
      break;
    default:  // GameStart does not touch the sound manager
      break;
  }
}

void SoundMgr::on_proc_update(int app_state) {
  switch (app_state) {
    case FLApp::kServerChoice:
    case FLApp::kMapChoice:
    case FLApp::kCharChoice:
    case FLApp::kAquarium:
    case FLApp::kMainGame:      // (its call is G3's, see update_ambient)
      update_bgm();
      break;
    default:  // GameStart and Tutorial do not call
      break;
  }
}

bool SoundMgr::set_sound_state(int state) {
  if (!inited_ || state == 0 || state == state_) return false;
  stop_effect(sound::kSlotBgm);
  if (state_ == 2) {
    release_npc();
    release_effects(0);
    release_sfx();
  }
  log(std::format("Sound state {} -> {}", state_, state));
  state_ = state;
  flag_170_ = 1;
  bgm_on_ = 0;
  if (state == 2) {
    load_sfx();
    const int map = cfg_.map_index ? cfg_.map_index() : 0;
    load_npc_list(map);
    load_effects(0);
    build_ambient();
    const std::array<int, 2> bgm = sound::zone_bgm(map);
    load_bgm(bgm[0], sound::kSlotStream2);
    load_bgm(bgm[1], sound::kSlotBgm);
    log(std::format("Sound zone: map {}, {} ({} NPC sounds, {} ambient entries), streams FLBG{:02} / FLBG{:02}", map,
                    data::map_sound_list_file(map), npc_.size(), ambient_.size(), bgm[0], bgm[1]));
  } else if (state == 1) {
    load_bgm(1, sound::kSlotBgm);
    bgm_on_ = 1;
  } else if (state == 0xF) {
    load_bgm(0xF, sound::kSlotBgm);
    bgm_on_ = 1;
  } else if (state == 0xE) {
    load_bgm(0xE, sound::kSlotBgm);
    bgm_on_ = 1;
  } else if (state == 0x11) {
    load_bgm(0xC, sound::kSlotStream2);
    load_effects(0);
  }
  if (bgm_on_ != 0) play_effect(sound::kSlotBgm, true);
  if (state == 2) {
    // BGM after the first update: timer with period 0 (plays it when it expires).
    fading_ = 0;
    bgm_on_ = 1;
    timer_start(0.0f);
  }
  return true;
}

void SoundMgr::update_bgm() {
  if (!inited_) return;
  audio::Sound* bgm = effects_[sound::kSlotBgm].get();
  if (state_ != 2) {
    if (bgm != nullptr) bgm->set_volume(stream_volume_);  // the original has no null check here
    return;
  }
  if (bgm == nullptr) return;
  if (bgm_on_ == 0) {
    if (fading_ == 0) {
      // Not playing and not fading: once the avatar flag is clear, play again in 6 s.
      const bool flag = cfg_.avatar_flag_fc ? cfg_.avatar_flag_fc() : false;
      if (!flag) {
        bgm_on_ = 1;
        timer_start(6.0f);
      }
      return;
    }
    // Fading out: every 1 s the volume drops by 500 cB; at -5000 or below the stream stops.
    if (!timer_expired()) return;
    if (--timer_.repeats >= 0) {
      timer_.start = now_;
      return;
    }
    timer_.running = false;
    const int vol = bgm->volume();
    if (-5000 < vol) {
      bgm->set_volume(vol - 500);
      timer_start(1.0f);
      return;
    }
    stop_effect(sound::kSlotBgm);
    fading_ = 0;
    return;
  }
  if (!timer_expired()) return;
  if (--timer_.repeats < 0) {
    timer_.running = false;
    play_effect(sound::kSlotBgm, true);
    return;
  }
  timer_.start = now_;
}

void SoundMgr::bgm_fade_out() {
  // (casting starts)
  if (bgm_on_ == 0) return;
  bgm_on_ = 0;
  fading_ = 1;
  timer_start(1.0f);
}

void SoundMgr::on_game_hour(int hour) {
  // each game hour, active entries inside their hour window with a non-zero
  // threshold count one more hour.
  if (!inited_) return;
  int h0 = hour, h24 = hour;
  if (hour == 24) h0 = 0;
  else if (hour == 0) h24 = 24;
  const bool flag = cfg_.avatar_flag_fc ? cfg_.avatar_flag_fc() : false;
  for (Ambient& a : ambient_) {
    const std::int32_t on = flag ? a.night_flag : a.day_flag;
    if (on != 0 && a.start_hour <= h0 && h24 < a.end_hour && a.threshold != 0) ++a.counter;
  }
}

void SoundMgr::update_ambient(float game_hour) {
  // called by MainGame Update when its mode is 4 and the
  // avatar FSM is not in one state; needs NPC sound 0 to exist.
  if (!inited_ || npc_.empty() || !npc_[0]) return;
  int h0 = static_cast<int>(game_hour);  // ftol
  int h24 = h0;
  if (h0 == 24) h0 = 0;
  else if (h0 == 0) h24 = 24;
  const bool flag = cfg_.avatar_flag_fc ? cfg_.avatar_flag_fc() : false;
  const std::uint64_t now = tick_ms();
  for (Ambient& a : ambient_) {
    if (a.list_index < 0 || a.list_index >= static_cast<int>(npc_.size())) continue;
    audio::Sound* s = npc_[static_cast<std::size_t>(a.list_index)].get();
    if (s == nullptr) continue;
    const std::int32_t on = flag ? a.night_flag : a.day_flag;
    if (on == 0 || !(a.start_hour <= h0 && h24 < a.end_hour)) continue;
    auto play_once = [&] {
      if (!s->playing()) {
        s->set_volume(effect_volume_);
        if (sound_on_) {
          s->play(false);
          log(std::format("PLAY NPC {}", s->name()));
        }
        return true;
      }
      return false;
    };
    if (a.mode == 100) {
      if (a.tick == 0) {
        play_once();
        a.played = true;
      } else if (static_cast<std::int64_t>(now - a.tick) > static_cast<std::int64_t>(a.wait) * 1000) {
        a.tick = 0;
      }
      if (a.threshold <= a.counter && a.threshold != 0) {
        s->stop();
        a.tick = now;
        a.counter = 0;
        a.played = false;
      }
    } else if (a.mode == 0) {
      if (a.wait == 0) {
        if (a.threshold <= a.counter && a.threshold != 0) {
          a.tick = now;
          a.counter = 0;
          const int r = cfg_.rng ? cfg_.rng->rand() : 0;
          a.wait = (r % (a.threshold * 0x4B)) * 1000;
        }
      } else if (static_cast<std::uint64_t>(static_cast<std::uint32_t>(a.wait)) <= now - a.tick) {
        a.mode = a.mode_reload;
        a.wait = 0;
        a.tick = 0;
      }
    } else {
      if (play_once()) --a.mode;
    }
  }
}

// ---------------------------------------------------------------- per frame

void SoundMgr::frame(double dt) {
  if (dt > 0.0) now_ += dt;
  if (cfg_.device != nullptr) cfg_.device->pump(dt);
}

const audio::Sound* SoundMgr::effect(int slot) const {
  return slot >= 0 && slot < sound::kEffectSlots ? effects_[static_cast<std::size_t>(slot)].get() : nullptr;
}
const audio::Sound* SoundMgr::sfx(int index) const {
  return index >= 0 && index < sound::kSfxCount ? sfx_[static_cast<std::size_t>(index)].get() : nullptr;
}
const audio::Sound* SoundMgr::fighting(int index) const {
  return index >= 0 && index < sound::kFightingCount ? fighting_[static_cast<std::size_t>(index)].get() : nullptr;
}
const audio::Sound* SoundMgr::npc(int i) const {
  return i >= 0 && i < static_cast<int>(npc_.size()) ? npc_[static_cast<std::size_t>(i)].get() : nullptr;
}

// ---------------------------------------------------------------- scenario

bool SoundScenarioProbe::act(std::string_view args, std::string& error) {
  std::vector<std::string> w;
  std::string cur;
  for (char c : args) {
    if (c == ' ' || c == '\t') {
      if (!cur.empty()) w.push_back(std::move(cur));
      cur.clear();
    } else {
      cur.push_back(c);
    }
  }
  if (!cur.empty()) w.push_back(std::move(cur));
  auto num = [&](std::size_t i, int& out) {
    if (i >= w.size()) return false;
    try {
      std::size_t used = 0;
      out = std::stoi(w[i], &used, 0);
      return used == w[i].size();
    } catch (const std::exception&) {
      return false;
    }
  };
  int n = 0;
  if (w.empty()) {
    error = "missing verb";
    return false;
  }
  const std::string& v = w[0];
  if (v == "sfx" && w.size() == 2 && num(1, n)) {
    s_.play_sfx(n);
  } else if (v == "effect" && (w.size() == 2 || (w.size() == 3 && w[2] == "loop")) && num(1, n)) {
    s_.play_effect(n, w.size() == 3);
  } else if (v == "stop" && w.size() == 2 && num(1, n)) {
    s_.stop_effect(n);
  } else if (v == "state" && w.size() == 2 && num(1, n)) {
    s_.set_sound_state(n);
  } else if (v == "fade" && w.size() == 1) {
    s_.bgm_fade_out();
  } else if (v == "hour" && w.size() == 2 && num(1, n)) {
    s_.on_game_hour(n);
  } else if (v == "fighting" && w.size() == 2 && num(1, n)) {
    if (s_.fighting(n) == nullptr) s_.load_fighting();
    s_.play_fighting(n, false);
  } else {
    error = "expected sfx <i> | effect <slot> [loop] | stop <slot> | state <n> | fade | hour <h> | fighting <i>";
    return false;
  }
  return true;
}

}  // namespace fc
