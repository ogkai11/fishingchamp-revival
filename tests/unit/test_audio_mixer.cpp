// S1: WAV reader and mixer (engine/audio) on hand-built sounds.
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <vector>

#include "engine/audio/device.h"
#include "engine/audio/mixer.h"
#include "engine/audio/wav.h"

using namespace fc::audio;

namespace {

void put16(std::vector<std::uint8_t>& b, std::uint16_t v) {
  b.push_back(static_cast<std::uint8_t>(v));
  b.push_back(static_cast<std::uint8_t>(v >> 8));
}
void put32(std::vector<std::uint8_t>& b, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
void tag(std::vector<std::uint8_t>& b, const char* t) { b.insert(b.end(), t, t + 4); }

// A 16-bit PCM file; `extra_chunk` puts a "LIST" chunk (odd size, padded) before data.
std::vector<std::uint8_t> make_wav(int rate, int channels, const std::vector<std::int16_t>& samples,
                                   bool extra_chunk = false) {
  std::vector<std::uint8_t> b;
  tag(b, "RIFF");
  put32(b, 0);
  tag(b, "WAVE");
  if (extra_chunk) {
    tag(b, "LIST");
    put32(b, 3);
    b.push_back('a');
    b.push_back('b');
    b.push_back('c');
    b.push_back(0);  // pad byte
  }
  tag(b, "fmt ");
  put32(b, 16);
  put16(b, 1);
  put16(b, static_cast<std::uint16_t>(channels));
  put32(b, static_cast<std::uint32_t>(rate));
  put32(b, static_cast<std::uint32_t>(rate * channels * 2));
  put16(b, static_cast<std::uint16_t>(channels * 2));
  put16(b, 16);
  tag(b, "data");
  put32(b, static_cast<std::uint32_t>(samples.size() * 2));
  for (std::int16_t s : samples) put16(b, static_cast<std::uint16_t>(s));
  const std::uint32_t riff = static_cast<std::uint32_t>(b.size() - 8);
  std::memcpy(b.data() + 4, &riff, 4);
  return b;
}

std::shared_ptr<Wave> wave_of(int rate, int channels, std::vector<std::int16_t> samples) {
  auto w = std::make_shared<Wave>();
  w->rate = rate;
  w->channels = channels;
  w->samples = std::move(samples);
  return w;
}

std::shared_ptr<Wave> constant(int rate, int channels, std::size_t frames, std::int16_t value) {
  return wave_of(rate, channels, std::vector<std::int16_t>(frames * static_cast<std::size_t>(channels), value));
}

// Output frames a one-shot voice produces before it stops (mixed in 64-frame blocks).
std::size_t frames_until_stop(Mixer& m, Mixer::VoiceId v) {
  std::size_t total = 0;
  std::vector<std::int16_t> buf(64 * static_cast<std::size_t>(m.channels()));
  while (m.playing(v) && total < 10'000'000) {
    const std::uint64_t before = m.frames_mixed();
    m.mix(buf.data(), 64);
    total += static_cast<std::size_t>(m.frames_mixed() - before);
  }
  return total;
}

}  // namespace

TEST_CASE("wav: 16-bit PCM with an odd-sized chunk before data", "[audio]") {
  const auto bytes = make_wav(22050, 2, {1, -1, 1000, -1000, 32767, -32768}, true);
  Wave w;
  std::string err;
  REQUIRE(parse_wav(bytes, w, err));
  CHECK(w.rate == 22050);
  CHECK(w.channels == 2);
  CHECK(w.frames() == 3);
  CHECK(w.samples == std::vector<std::int16_t>{1, -1, 1000, -1000, 32767, -32768});
  CHECK(w.header.block_align == 4);
  CHECK(w.header.byte_rate == 88200);
  CHECK(w.header.data_size == 12);
}

TEST_CASE("wav: bad files are refused with a reason", "[audio]") {
  Wave w;
  std::string err;
  std::vector<std::uint8_t> junk(64, 0);
  CHECK_FALSE(parse_wav(junk, w, err));
  auto bytes = make_wav(22050, 1, {1, 2});
  bytes[20] = 3;  // format tag 3 (float)
  CHECK_FALSE(parse_wav(bytes, w, err));
  CHECK(err.find("PCM") != std::string::npos);
  bytes = make_wav(22050, 1, {1, 2});
  bytes[32] = 4;  // block_align 4 for a mono 16-bit file
  CHECK_FALSE(parse_wav(bytes, w, err));
  // A data chunk that claims more than the file holds is cut to whole frames.
  bytes = make_wav(22050, 2, {1, 2, 3, 4, 5, 6});
  bytes.resize(bytes.size() - 3);
  REQUIRE(parse_wav(bytes, w, err));
  CHECK(w.frames() == 2);
}

TEST_CASE("mixer: silence when nothing plays", "[audio][mixer]") {
  Mixer m(22050, 2);
  const auto v = m.add(constant(22050, 1, 100, 1000));
  std::vector<std::int16_t> out(2 * 50, 123);
  m.mix(out.data(), 50);
  CHECK(std::all_of(out.begin(), out.end(), [](std::int16_t s) { return s == 0; }));
  CHECK_FALSE(m.playing(v));
  CHECK(m.frames_mixed() == 50);
}

TEST_CASE("mixer: two voices add up, mono goes to both channels, overflow clamps", "[audio][mixer]") {
  Mixer m(22050, 2);
  const auto a = m.add(constant(22050, 1, 100, 1000));
  const auto b = m.add(wave_of(22050, 2, std::vector<std::int16_t>(200, 0)));
  // b: left 300, right -200 on every frame
  {
    auto w = wave_of(22050, 2, {});
    for (int i = 0; i < 100; ++i) {
      w->samples.push_back(300);
      w->samples.push_back(-200);
    }
    m.remove(b);
    const auto b2 = m.add(w);
    m.play(a, false);
    m.play(b2, false);
    std::vector<std::int16_t> out(2 * 10);
    m.mix(out.data(), 10);
    for (int f = 0; f < 10; ++f) {
      CHECK(out[2 * f] == 1300);
      CHECK(out[2 * f + 1] == 800);
    }
  }
  Mixer loud(22050, 1);
  const auto x = loud.add(constant(22050, 1, 10, 30000));
  const auto y = loud.add(constant(22050, 1, 10, 30000));
  loud.play(x, false);
  loud.play(y, false);
  std::vector<std::int16_t> out(4);
  loud.mix(out.data(), 4);
  CHECK(out[0] == 32767);
}

TEST_CASE("mixer: gain in DirectSound centibels", "[audio][mixer]") {
  CHECK(gain_from_centibels(0) == 1.0f);
  CHECK(gain_from_centibels(-10000) == 0.0f);
  CHECK_THAT(gain_from_centibels(-2000), Catch::Matchers::WithinRel(0.1f, 1e-5f));
  CHECK_THAT(gain_from_centibels(-600), Catch::Matchers::WithinRel(0.501187f, 1e-4f));
  Mixer m(22050, 1);
  const auto v = m.add(constant(22050, 1, 10, 10000));
  m.set_gain(v, gain_from_centibels(-2000));
  m.play(v, false);
  std::vector<std::int16_t> out(4);
  m.mix(out.data(), 4);
  CHECK(out[0] == 1000);
}

TEST_CASE("mixer: resampled length follows the rate ratio", "[audio][mixer]") {
  Mixer m(22050, 2);
  SECTION("44100 Hz -> 22050 Hz: half the frames") {
    const auto v = m.add(constant(44100, 1, 44100, 100));
    m.play(v, false);
    CHECK(frames_until_stop(m, v) == 22050 + 64 - (22050 % 64));  // stops inside the last block
    Mixer exact(22050, 2);
    const auto e = exact.add(constant(44100, 2, 1000, 100));
    exact.play(e, false);
    std::vector<std::int16_t> out(2 * 600);
    exact.mix(out.data(), 600);
    // 1000 source frames at step 2 = 500 output frames, then silence.
    CHECK(out[2 * 499] == 100);
    CHECK(out[2 * 500] == 0);
    CHECK_FALSE(exact.playing(e));
  }
  SECTION("22050 Hz -> 22050 Hz: same length") {
    Mixer exact(22050, 2);
    const auto e = exact.add(constant(22050, 1, 1000, 100));
    exact.play(e, false);
    std::vector<std::int16_t> out(2 * 1001);
    exact.mix(out.data(), 1001);
    CHECK(out[2 * 999] == 100);
    CHECK(out[2 * 1000] == 0);
  }
  SECTION("16000 Hz -> 22050 Hz: 1.378x the frames") {
    Mixer exact(22050, 2);
    const auto e = exact.add(constant(16000, 1, 16000, 100));
    exact.play(e, false);
    std::vector<std::int16_t> out(2 * 23000);
    exact.mix(out.data(), 23000);
    std::size_t n = 0;
    while (n < 23000 && out[2 * n] != 0) ++n;
    CHECK(n >= 22049);
    CHECK(n <= 22051);
  }
}

TEST_CASE("mixer: linear interpolation between source frames", "[audio][mixer]") {
  Mixer m(22050, 1);
  const auto v = m.add(wave_of(11025, 1, {0, 1000, 2000, 3000}));
  m.play(v, false);
  std::vector<std::int16_t> out(8);
  m.mix(out.data(), 8);
  CHECK(out == std::vector<std::int16_t>{0, 500, 1000, 1500, 2000, 2500, 3000, 3000});
}

TEST_CASE("mixer: looping, stop keeps the position, rewind resets it", "[audio][mixer]") {
  Mixer m(22050, 1);
  const auto v = m.add(wave_of(22050, 1, {1, 2, 3}));
  m.play(v, true);
  std::vector<std::int16_t> out(7);
  m.mix(out.data(), 7);
  CHECK(out == std::vector<std::int16_t>{1, 2, 3, 1, 2, 3, 1});
  CHECK(m.playing(v));
  m.stop(v);
  CHECK(m.position(v) == 1);
  m.play(v, false);
  m.mix(out.data(), 3);
  CHECK(out[0] == 2);
  CHECK(out[1] == 3);
  CHECK(out[2] == 0);       // a one-shot ends ...
  CHECK(m.position(v) == 0);  // ... and returns to the start
  CHECK_FALSE(m.playing(v));
  m.play(v, false);
  m.mix(out.data(), 1);
  m.stop(v);
  m.rewind(v);
  CHECK(m.position(v) == 0);
}

TEST_CASE("null device: game time drives the voices", "[audio][device]") {
  Device d;
  Device::Desc desc;
  desc.null_device = true;
  std::string err;
  REQUIRE(d.open(desc, err));
  CHECK(d.is_null());
  Sound s(d.mixer(), constant(22050, 1, 22050, 100), "ONE_SECOND.WAV");  // 1.0 s
  s.set_volume(-10000);
  CHECK(s.volume() == -10000);
  s.play(false);
  for (int i = 0; i < 59; ++i) d.pump(1.0 / 60.0);
  CHECK(s.playing());
  d.pump(2.0 / 60.0);
  CHECK_FALSE(s.playing());
  CHECK(d.mixer().frames_mixed() >= 22050);
}
