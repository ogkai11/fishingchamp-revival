#include "engine/audio/device.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <format>

namespace fc::audio {

Device::~Device() { close(); }

bool Device::open(const Desc& desc, std::string& error) {
  close();
  desc_ = desc;
  mixer_ = std::make_unique<Mixer>(desc.rate, desc.channels);
  if (desc.null_device) {
    open_ = true;
    description_ = std::format("null ({} Hz, {} ch)", mixer_->rate(), mixer_->channels());
    return true;
  }
  if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
    error = std::string("SDL_InitSubSystem(AUDIO) failed: ") + SDL_GetError();
    return false;
  }
  sdl_audio_inited_ = true;
  SDL_AudioSpec spec{};
  spec.format = SDL_AUDIO_S16LE;
  spec.channels = mixer_->channels();
  spec.freq = mixer_->rate();
  stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
  if (stream_ == nullptr) {
    error = std::string("SDL_OpenAudioDeviceStream failed: ") + SDL_GetError();
    close();
    return false;
  }
  if (!SDL_ResumeAudioStreamDevice(stream_)) {
    error = std::string("SDL_ResumeAudioStreamDevice failed: ") + SDL_GetError();
    close();
    return false;
  }
  const SDL_AudioDeviceID dev = SDL_GetAudioStreamDevice(stream_);
  SDL_AudioSpec hw{};
  int hw_frames = 0;
  SDL_GetAudioDeviceFormat(dev, &hw, &hw_frames);
  const char* driver = SDL_GetCurrentAudioDriver();
  const char* name = SDL_GetAudioDeviceName(dev);
  description_ = std::format("{}: {} (mix {} Hz {} ch -> device {} Hz {} ch, {} frames)", driver ? driver : "?",
                             name ? name : "default device", mixer_->rate(), mixer_->channels(), hw.freq,
                             hw.channels, hw_frames);
  open_ = true;
  return true;
}

void Device::close() {
  if (stream_ != nullptr) {
    SDL_DestroyAudioStream(stream_);  // also closes the logical device it opened
    stream_ = nullptr;
  }
  if (sdl_audio_inited_) {
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    sdl_audio_inited_ = false;
  }
  open_ = false;
  null_carry_ = 0.0;
}

void Device::pump(double dt) {
  if (!open_) return;
  if (stream_ == nullptr) {
    // Null device: game time drives the voices.
    null_carry_ += std::max(0.0, dt) * mixer_->rate();
    const auto frames = static_cast<std::size_t>(null_carry_);
    null_carry_ -= static_cast<double>(frames);
    if (frames > 0) mixer_->advance(frames);
    return;
  }
  const int bytes_per_frame = 2 * mixer_->channels();
  const int queued = SDL_GetAudioStreamQueued(stream_);
  const int target = static_cast<int>(desc_.latency * mixer_->rate()) * bytes_per_frame;
  if (queued < 0 || queued >= target) return;
  const std::size_t frames = static_cast<std::size_t>((target - queued) / bytes_per_frame);
  if (frames == 0) return;
  buffer_.resize(frames * static_cast<std::size_t>(mixer_->channels()));
  mixer_->mix(buffer_.data(), frames);
  SDL_PutAudioStreamData(stream_, buffer_.data(), static_cast<int>(buffer_.size() * sizeof(std::int16_t)));
}

Sound::Sound(Mixer& mixer, std::shared_ptr<const Wave> wave, std::string name)
    : mixer_(mixer), wave_(std::move(wave)), name_(std::move(name)) {
  voice_ = mixer_.add(wave_);
}

Sound::~Sound() { mixer_.remove(voice_); }

void Sound::set_volume(int centibels) {
  volume_ = std::clamp(centibels, -10000, 0);
  mixer_.set_gain(voice_, gain_from_centibels(volume_));
}

}  // namespace fc::audio
