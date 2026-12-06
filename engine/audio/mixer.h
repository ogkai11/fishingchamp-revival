// Software mixer: many PCM voices -> one interleaved signed 16-bit stream.
//
// Replaces the DirectSound secondary buffers LeSound.dll made for every sound. The original
// primary buffer is 22050 Hz, 16-bit, 2 channels LeCSoundMgrDS9::Init(hwnd, 2, 2, 0x5622, 16)
// so that is the default output format. Each voice is resampled from its own
// rate (16000 / 22050 / 44100 Hz in the shipped files) by linear interpolation with a 32.32
// fixed-point position; mono voices go to both output channels, stereo voices to a mono output
// are averaged.
//
// Voice semantics follow IDirectSoundBuffer as LeISound uses it:
//   play(loop)  starts at the current position; on a playing voice only the loop flag changes
//   stop()      pauses at the current position (no rewind)
//   rewind()    position back to 0 (SetCurrentPosition(0))
//   a non-looping voice that reaches its end stops and its position returns to 0
// The mixer is single-threaded: the owner calls mix() (engine/audio/device.h does it on the
// main thread), so no locking is needed.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "engine/audio/wav.h"

namespace fc::audio {

// DirectSound volume (hundredths of a decibel, DSBVOLUME_MIN -10000 .. DSBVOLUME_MAX 0) as a
// linear gain: 10^(cb / 2000); -10000 and below is silence.
float gain_from_centibels(int centibels);

class Mixer {
 public:
  using VoiceId = std::uint32_t;
  static constexpr VoiceId kNoVoice = 0;

  explicit Mixer(int rate = 22050, int channels = 2);

  int rate() const { return rate_; }
  int channels() const { return channels_; }

  // A new stopped voice at position 0, gain 1. A null or empty wave still gets a voice (it
  // never plays).
  VoiceId add(std::shared_ptr<const Wave> wave);
  void remove(VoiceId id);

  void play(VoiceId id, bool loop);
  void stop(VoiceId id);
  void rewind(VoiceId id);
  bool playing(VoiceId id) const;
  bool looping(VoiceId id) const;
  void set_gain(VoiceId id, float gain);
  float gain(VoiceId id) const;
  // Source frame the voice will read next (integer part of the position).
  std::size_t position(VoiceId id) const;

  // Mixes `frames` output frames (frames * channels() samples) and advances every playing voice.
  void mix(std::int16_t* out, std::size_t frames);
  // Advances the voices by `frames` output frames without producing samples (null device).
  void advance(std::size_t frames);

  std::size_t voice_count() const { return voices_.size(); }
  std::size_t playing_count() const;
  std::uint64_t frames_mixed() const { return frames_mixed_; }

 private:
  struct Voice {
    VoiceId id = kNoVoice;
    std::shared_ptr<const Wave> wave;
    std::uint64_t pos = 0;   // 32.32 fixed point, in source frames
    std::uint64_t step = 0;  // source frames per output frame, 32.32
    float gain = 1.0f;
    bool playing = false;
    bool loop = false;
  };
  Voice* find(VoiceId id);
  const Voice* find(VoiceId id) const;
  // Steps every playing voice by `frames`; adds into `acc` (frames * channels) when not null.
  void run(float* acc, std::size_t frames);

  int rate_;
  int channels_;
  VoiceId next_id_ = 1;
  std::vector<Voice> voices_;
  std::vector<float> acc_;
  std::uint64_t frames_mixed_ = 0;
};

}  // namespace fc::audio
