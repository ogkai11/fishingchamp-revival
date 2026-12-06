#include "engine/audio/mixer.h"

#include <algorithm>
#include <cmath>

namespace fc::audio {

float gain_from_centibels(int centibels) {
  if (centibels <= -10000) return 0.0f;
  if (centibels >= 0) return 1.0f;
  return static_cast<float>(std::pow(10.0, centibels / 2000.0));
}

Mixer::Mixer(int rate, int channels) : rate_(rate > 0 ? rate : 22050), channels_(channels == 1 ? 1 : 2) {}

Mixer::Voice* Mixer::find(VoiceId id) {
  for (Voice& v : voices_) {
    if (v.id == id) return &v;
  }
  return nullptr;
}

const Mixer::Voice* Mixer::find(VoiceId id) const {
  for (const Voice& v : voices_) {
    if (v.id == id) return &v;
  }
  return nullptr;
}

Mixer::VoiceId Mixer::add(std::shared_ptr<const Wave> wave) {
  Voice v;
  v.id = next_id_++;
  if (wave && wave->rate > 0) {
    v.step = (static_cast<std::uint64_t>(wave->rate) << 32) / static_cast<std::uint64_t>(rate_);
  }
  v.wave = std::move(wave);
  voices_.push_back(std::move(v));
  return voices_.back().id;
}

void Mixer::remove(VoiceId id) {
  voices_.erase(std::remove_if(voices_.begin(), voices_.end(), [id](const Voice& v) { return v.id == id; }),
                voices_.end());
}

void Mixer::play(VoiceId id, bool loop) {
  Voice* v = find(id);
  if (!v || !v->wave || v->wave->frames() == 0 || v->step == 0) return;
  v->loop = loop;
  v->playing = true;
}

void Mixer::stop(VoiceId id) {
  if (Voice* v = find(id)) v->playing = false;
}

void Mixer::rewind(VoiceId id) {
  if (Voice* v = find(id)) v->pos = 0;
}

bool Mixer::playing(VoiceId id) const {
  const Voice* v = find(id);
  return v && v->playing;
}

bool Mixer::looping(VoiceId id) const {
  const Voice* v = find(id);
  return v && v->loop;
}

void Mixer::set_gain(VoiceId id, float gain) {
  if (Voice* v = find(id)) v->gain = std::clamp(gain, 0.0f, 1.0f);
}

float Mixer::gain(VoiceId id) const {
  const Voice* v = find(id);
  return v ? v->gain : 0.0f;
}

std::size_t Mixer::position(VoiceId id) const {
  const Voice* v = find(id);
  return v ? static_cast<std::size_t>(v->pos >> 32) : 0;
}

std::size_t Mixer::playing_count() const {
  return static_cast<std::size_t>(std::count_if(voices_.begin(), voices_.end(), [](const Voice& v) { return v.playing; }));
}

void Mixer::run(float* acc, std::size_t frames) {
  for (Voice& v : voices_) {
    if (!v.playing) continue;
    const Wave& w = *v.wave;
    const std::uint64_t n = w.frames();
    const std::int16_t* s = w.samples.data();
    const int ch = w.channels;
    for (std::size_t f = 0; f < frames && v.playing; ++f) {
      const std::uint64_t idx = v.pos >> 32;  // always < n here (wrapped/stopped below)
      if (acc != nullptr) {
        const float t = static_cast<float>(v.pos & 0xFFFFFFFFull) * (1.0f / 4294967296.0f);
        const std::uint64_t nxt = idx + 1 < n ? idx + 1 : (v.loop ? 0 : idx);
        float l0, r0, l1, r1;
        if (ch == 1) {
          l0 = r0 = s[idx];
          l1 = r1 = s[nxt];
        } else {
          l0 = s[2 * idx];
          r0 = s[2 * idx + 1];
          l1 = s[2 * nxt];
          r1 = s[2 * nxt + 1];
        }
        const float l = (l0 + (l1 - l0) * t) * v.gain;
        const float r = (r0 + (r1 - r0) * t) * v.gain;
        if (channels_ == 2) {
          acc[2 * f] += l;
          acc[2 * f + 1] += r;
        } else {
          acc[f] += (ch == 1) ? l : 0.5f * (l + r);
        }
      }
      v.pos += v.step;
      const std::uint64_t next = v.pos >> 32;
      if (next >= n) {
        if (v.loop) {
          v.pos -= (n << 32) * (next / n);
        } else {
          v.playing = false;  // end of a one-shot: stops, position back to 0
          v.pos = 0;
        }
      }
    }
  }
}

void Mixer::mix(std::int16_t* out, std::size_t frames) {
  const std::size_t count = frames * static_cast<std::size_t>(channels_);
  acc_.assign(count, 0.0f);
  run(acc_.data(), frames);
  for (std::size_t i = 0; i < count; ++i) {
    const float x = std::nearbyint(acc_[i]);
    out[i] = static_cast<std::int16_t>(std::clamp(x, -32768.0f, 32767.0f));
  }
  frames_mixed_ += frames;
}

void Mixer::advance(std::size_t frames) {
  run(nullptr, frames);
  frames_mixed_ += frames;
}

}  // namespace fc::audio
