// Chunk primitives of the chunked FOB files (CHARACTER.FOB, FISH.FOB), FLItemManager.cpp.
//
// A chunk is [u16 id][u32 size including this 6-byte header][body]. Containers hold child chunks
// back to back. The original walks them with these helpers on a CIGDFile cursor; the ports below
// keep their exact read sequence and failure rules (a Read that copies 0 bytes fails the load, a
// short read does not).
#pragma once

#include <cstdint>
#include <string>

#include "engine/assets/igd_stream.h"

namespace fc::data::fob {

struct ChunkHeader {
  std::uint16_t id = 0;
  std::int32_t size = 0;  // includes the 6-byte header; the loaders treat it as a signed int
};

// read chunk header: Read(2) then Read(4); false when either copies nothing.
inline bool read_header(assets::IgdStream& s, ChunkHeader& h) {
  std::uint16_t id = 0;
  if (s.read(&id, 2) == 0) return false;
  std::int32_t size = 0;
  if (s.read(&size, 4) == 0) return false;
  h.id = id;
  h.size = size;
  return true;
}

// peek chunk header: reads the header, then seeks back to where it started.
inline bool peek_header(assets::IgdStream& s, ChunkHeader& h) {
  const std::uint32_t pos = s.tell();
  if (!read_header(s, h)) return false;
  s.seek(static_cast<std::int32_t>(pos), assets::IgdStream::kSet);
  return true;
}

// skip chunk: reads the header (result ignored) and seeks over the body.
// CIGDFile::Seek always returns 0, so in practice this never fails.
inline bool skip_chunk(assets::IgdStream& s) {
  ChunkHeader h;
  read_header(s, h);
  return s.seek(h.size - 6, assets::IgdStream::kCur) == 0;
}

// xor a dword in place.
inline std::uint32_t xor_dword(std::uint32_t v, std::uint32_t key) { return v ^ key; }

// read an obfuscated string body: Read(len) (fails when it copies
// nothing, so a zero-length string fails the whole load), then XOR every byte with `key`.
// The original buffer is new char[len+1] with a NUL at [len]; the C string ends at the first NUL.
inline bool read_xor_string(assets::IgdStream& s, std::uint16_t len, std::uint8_t key,
                            std::string& out) {
  std::string buf(len, '\0');
  const std::uint32_t got = s.read(buf.data(), len);
  if (got == 0) return false;
  buf.resize(got);  // a short read leaves uninitialised bytes in the original; we drop them
  for (char& c : buf) c = static_cast<char>(static_cast<std::uint8_t>(c) ^ key);
  out = buf.substr(0, buf.find('\0'));
  return true;
}

// The string leaf of every chunked loader: Read(2) length, then read_xor_string.
inline bool read_string_leaf(assets::IgdStream& s, std::uint8_t key, std::string& out) {
  std::uint16_t len = 0;
  if (s.read(&len, 2) == 0) return false;
  return read_xor_string(s, len, key, out);
}

}  // namespace fc::data::fob
