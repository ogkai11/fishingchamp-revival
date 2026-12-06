// RIFF/WAVE PCM reader for the original sound files (Models\Sounds, 92 files).
//
// R01 §6 + S1 scan of the install: every file is RIFF "WAVE" with format tag 1 (PCM), 16-bit,
// mono or stereo at 16000, 22050 or 44100 Hz. Chunk orders seen: fmt/data, fmt/cue/data,
// fmt/data/LIST, fmt/scot/data, fmt/data/cue/LIST; 4 files have a 40-byte fmt chunk (the extra
// bytes are ignored). The reader also takes 8-bit PCM (unsigned) so hand-made test files work.
// The original opens these through LeSound.dll (LeCSoundMgrDS9::Create into DirectSound buffers).
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fc::audio {

// The fmt chunk and the data chunk position, as stored in the file.
struct WavHeader {
  std::uint32_t riff_size = 0;     // RIFF chunk size (file size - 8 when consistent)
  std::uint32_t fmt_size = 0;      // fmt chunk size (16, or 18/40 with extra bytes)
  std::uint16_t format_tag = 0;    // 1 = PCM
  std::uint16_t channels = 0;
  std::uint32_t sample_rate = 0;
  std::uint32_t byte_rate = 0;     // avg bytes per second
  std::uint16_t block_align = 0;   // bytes per frame
  std::uint16_t bits = 0;          // bits per sample
  std::uint32_t data_offset = 0;   // file offset of the first sample byte
  std::uint32_t data_size = 0;     // data chunk size as stored
};

// Decoded sound: interleaved signed 16-bit samples at the file's own rate and channel count.
struct Wave {
  WavHeader header;
  int rate = 0;
  int channels = 0;
  std::vector<std::int16_t> samples;
  std::size_t frames() const { return channels > 0 ? samples.size() / static_cast<std::size_t>(channels) : 0; }
  double seconds() const { return rate > 0 ? static_cast<double>(frames()) / rate : 0.0; }
};

// Parses a whole .wav file. Fails (with a reason) on a non-RIFF/WAVE file, a missing fmt or
// data chunk, a non-PCM format, 3+ channels, bits other than 8/16, or a fmt chunk whose
// block_align / byte_rate do not match channels * bits / 8 and sample_rate. A data chunk that
// runs past the end of the file is cut to the bytes present (and to whole frames).
bool parse_wav(std::span<const std::uint8_t> bytes, Wave& out, std::string& error);

}  // namespace fc::audio
