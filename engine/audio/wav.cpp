#include "engine/audio/wav.h"

#include <cstring>
#include <format>

namespace fc::audio {

namespace {

std::uint32_t rd32(const std::uint8_t* p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}
std::uint16_t rd16(const std::uint8_t* p) {
  return static_cast<std::uint16_t>(p[0] | (p[1] << 8));
}

}  // namespace

bool parse_wav(std::span<const std::uint8_t> b, Wave& out, std::string& error) {
  out = Wave{};
  if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) != 0 || std::memcmp(b.data() + 8, "WAVE", 4) != 0) {
    error = "not a RIFF/WAVE file";
    return false;
  }
  WavHeader h;
  h.riff_size = rd32(b.data() + 4);
  bool have_fmt = false, have_data = false;
  std::size_t o = 12;
  while (o + 8 <= b.size()) {
    const std::uint8_t* c = b.data() + o;
    const std::uint32_t size = rd32(c + 4);
    const std::size_t body = o + 8;
    if (std::memcmp(c, "fmt ", 4) == 0) {
      if (size < 16 || body + 16 > b.size()) {
        error = "fmt chunk too short";
        return false;
      }
      h.fmt_size = size;
      h.format_tag = rd16(b.data() + body);
      h.channels = rd16(b.data() + body + 2);
      h.sample_rate = rd32(b.data() + body + 4);
      h.byte_rate = rd32(b.data() + body + 8);
      h.block_align = rd16(b.data() + body + 12);
      h.bits = rd16(b.data() + body + 14);
      have_fmt = true;
    } else if (std::memcmp(c, "data", 4) == 0 && !have_data) {
      h.data_offset = static_cast<std::uint32_t>(body);
      h.data_size = size;
      have_data = true;
    }
    const std::uint64_t next = static_cast<std::uint64_t>(body) + size + (size & 1u);  // RIFF pads to even
    if (next > b.size()) break;
    o = static_cast<std::size_t>(next);
  }
  if (!have_fmt) {
    error = "no fmt chunk";
    return false;
  }
  if (!have_data) {
    error = "no data chunk";
    return false;
  }
  if (h.format_tag != 1) {
    error = std::format("format tag {} is not PCM (1)", h.format_tag);
    return false;
  }
  if (h.channels < 1 || h.channels > 2) {
    error = std::format("{} channels (1 or 2 supported)", h.channels);
    return false;
  }
  if (h.bits != 8 && h.bits != 16) {
    error = std::format("{} bits per sample (8 or 16 supported)", h.bits);
    return false;
  }
  if (h.sample_rate == 0 || h.sample_rate > 192000) {
    error = std::format("sample rate {} out of range", h.sample_rate);
    return false;
  }
  const std::uint32_t align = h.channels * (h.bits / 8u);
  if (h.block_align != align) {
    error = std::format("block_align {} != channels*bits/8 = {}", h.block_align, align);
    return false;
  }
  if (h.byte_rate != h.sample_rate * align) {
    error = std::format("byte_rate {} != sample_rate*block_align = {}", h.byte_rate, h.sample_rate * align);
    return false;
  }

  std::size_t avail = b.size() - h.data_offset;
  std::size_t bytes = h.data_size < avail ? h.data_size : avail;
  bytes -= bytes % align;
  const std::uint8_t* d = b.data() + h.data_offset;
  out.header = h;
  out.rate = static_cast<int>(h.sample_rate);
  out.channels = h.channels;
  if (h.bits == 16) {
    out.samples.resize(bytes / 2);
    for (std::size_t i = 0; i < out.samples.size(); ++i) {
      out.samples[i] = static_cast<std::int16_t>(rd16(d + 2 * i));
    }
  } else {
    out.samples.resize(bytes);
    for (std::size_t i = 0; i < bytes; ++i) {
      out.samples[i] = static_cast<std::int16_t>((static_cast<int>(d[i]) - 128) << 8);
    }
  }
  return true;
}

}  // namespace fc::audio
