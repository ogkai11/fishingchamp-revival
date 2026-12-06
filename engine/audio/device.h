// Audio output: an SDL3 audio stream fed by the Mixer, or a null device (--no-audio).
//
// Replaces LeSound.dll's LeCSoundMgrDS9 (Init/Create/Finish) and LeISound
// buffers. The SDL stream takes the mixer's format (default 22050 Hz, s16, stereo, the
// original primary buffer) and SDL converts it to whatever the hardware wants.
//
// Feeding is a push model on the main thread: pump(dt) is called once per frame and keeps
// about `latency` seconds queued in the SDL stream. The null device instead advances the voices
// by dt of game time, so "is it still playing" follows the (fixed) frame time and scripted runs
// stay reproducible. Both devices play, stop and loop the same way; only the samples go nowhere.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "engine/audio/mixer.h"
#include "engine/audio/wav.h"

struct SDL_AudioStream;

namespace fc::audio {

class Device {
 public:
  struct Desc {
    bool null_device = false;  // --no-audio
    int rate = 22050;
    int channels = 2;
    double latency = 0.10;     // seconds kept queued in the SDL stream
  };

  Device() = default;
  Device(const Device&) = delete;
  Device& operator=(const Device&) = delete;
  ~Device();

  // Opens the default playback device (or the null device). A failure leaves the device closed
  // and returns the SDL error; the caller may then open the null device instead.
  bool open(const Desc& desc, std::string& error);
  void close();
  bool is_open() const { return open_; }
  bool is_null() const { return open_ && stream_ == nullptr; }
  // "null" or "<driver>: <device name> (<rate> Hz, <channels> ch)".
  const std::string& description() const { return description_; }

  Mixer& mixer() { return *mixer_; }
  const Mixer& mixer() const { return *mixer_; }

  // Once per frame: hardware -> top the SDL queue up to `latency`; null -> advance by dt.
  void pump(double dt);

 private:
  bool open_ = false;
  Desc desc_;
  SDL_AudioStream* stream_ = nullptr;
  bool sdl_audio_inited_ = false;
  std::unique_ptr<Mixer> mixer_ = std::make_unique<Mixer>();
  std::string description_;
  std::vector<std::int16_t> buffer_;
  double null_carry_ = 0.0;  // fractional frames of the null device
};

// One sound buffer (LeISound). Volume is in DirectSound centibels like the original calls
// (SetVolume / GetVolume).
class Sound {
 public:
  Sound(Mixer& mixer, std::shared_ptr<const Wave> wave, std::string name);
  Sound(const Sound&) = delete;
  Sound& operator=(const Sound&) = delete;
  ~Sound();  // +4 Release

  void play(bool loop) { mixer_.play(voice_, loop); }       // Play(0, loop)
  void stop() { mixer_.stop(voice_); }                        // Stop
  void rewind() { mixer_.rewind(voice_); }                    // (SetCurrentPosition 0) [I]
  bool playing() const { return mixer_.playing(voice_); }     // IsPlaying
  void set_volume(int centibels);
  int volume() const { return volume_; }
  const std::string& name() const { return name_; }
  const Wave& wave() const { return *wave_; }

 private:
  Mixer& mixer_;
  std::shared_ptr<const Wave> wave_;
  std::string name_;
  Mixer::VoiceId voice_ = Mixer::kNoVoice;
  int volume_ = 0;
};

}  // namespace fc::audio
