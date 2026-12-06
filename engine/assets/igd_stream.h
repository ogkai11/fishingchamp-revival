// The per-entry cursor API of LeCommon CIGDFile (Read / GetC / Seek / GetString / Push / Pop),
// ported over an in-memory copy of one entry. Loaders that are ported 1:1 from code calling
// CIGDFile::Read etc. (FOB, TXT, I3D, ...) use this to keep the original read sequence and its
// edge cases (clamping at the entry end, GetC's sign extension, GetString's CRLF folding).
//
// The original keeps one FILE* per archive and a cursor `pos` relative to the
// current entry (index, set by Open). Here each stream owns its bytes, so
// several entries can be open at once.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace fc::assets {

class IgdStream {
 public:
  enum Origin : std::uint32_t { kSet = 0, kCur = 1, kEnd = 2 };

  IgdStream() = default;
  explicit IgdStream(std::vector<std::uint8_t> bytes) : bytes_(std::move(bytes)) {}

  std::uint32_t size() const { return static_cast<std::uint32_t>(bytes_.size()); }
  std::uint32_t tell() const { return pos_; }  // GetPosition
  bool eof() const { return pos_ >= size(); }
  std::span<const std::uint8_t> bytes() const { return bytes_; }

  // CIGDFile::Read: copies up to `count` bytes, never past the entry end.
  // Returns the number of bytes copied.
  std::uint32_t read(void* dst, std::uint32_t count);

  // Reads one little-endian value; false (and nothing consumed past the end) when short.
  template <class T>
  bool read_value(T& out) {
    return read(&out, sizeof(T)) == sizeof(T);
  }

  // CIGDFile::GetC: -1 at the entry end, otherwise the byte SIGN-EXTENDED
  // so a 0xFF byte also reads as -1.
  int getc();

  // CIGDFile::Seek: the target is clamped to [0, size]. Unknown origins do
  // nothing. Always returns 0 (the fseek result on a valid FILE*).
  int seek(std::int32_t offset, std::uint32_t origin);

  // CIGDFile::GetString(buf, n): fgets limited to the entry. Reads up to and
  // including '\n', at most n-1 bytes, and at most up to the entry end; a trailing "\r\n" becomes
  // "\n". Returns false at the entry end (or for n <= 0). `line` receives the text.
  // Note: the original advances its cursor by strlen(), so a NUL byte inside a line would
  // desynchronise it; text tables contain none, and this port advances by the bytes consumed.
  bool get_string(std::string& line, int n);

  // Push / Pop: save and restore the cursor (a stack).
  void push() { saved_.push_back(pos_); }
  void pop();

 private:
  std::vector<std::uint8_t> bytes_;
  std::uint32_t pos_ = 0;
  std::vector<std::uint32_t> saved_;
};

}  // namespace fc::assets
