// In-memory stand-in for the C FILE* the Le3D loaders read with fread/fseek, plus the three
// chunk-header helpers they share. Used by the FLM, ITF and ITC loaders (phase A4).
//
// Every Le3D chunk starts with a 6-byte header: u16 tag, u32 size (the size includes the header).
// The loaders do NOT walk files by size: they fread fields in a fixed order and only look at the
// tag, so the ports keep that order. Only a few containers (FLM water dd75, ITF ff20/ff30,
// ITC ee20) are walked with sizes, through peek_header + skip_chunk.
#pragma once

#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace fc::assets {

struct ChunkHeader {
  std::uint16_t tag = 0;
  std::uint32_t size = 0;    // as stored: includes the 6 header bytes
  std::uint64_t offset = 0;  // file offset of the header (diagnostics)
};

class ChunkFile {
 public:
  explicit ChunkFile(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}

  std::uint64_t tell() const { return pos_; }  // ftell
  std::uint64_t size() const { return bytes_.size(); }
  bool at_end() const { return pos_ >= bytes_.size(); }

  // fseek(SEEK_SET / SEEK_CUR). Like the CRT, seeking past the end is allowed (reads then fail);
  // seeking before the start fails and leaves the position unchanged.
  bool seek_set(std::uint64_t offset) {
    pos_ = offset;
    return true;
  }
  bool seek_cur(std::int64_t delta) {
    const std::int64_t target = static_cast<std::int64_t>(pos_) + delta;
    if (target < 0) return false;
    pos_ = static_cast<std::uint64_t>(target);
    return true;
  }

  // fread(dst, n, 1, f) != 0: copies what is left (at most n bytes), advances by that much and
  // returns true only when all n bytes were there. n == 0 succeeds without reading (the CRT
  // returns 0 for a zero-size fread, but no ported call site reads 0 bytes and checks it).
  bool read(void* dst, std::size_t n) {
    const std::uint64_t avail = pos_ < bytes_.size() ? bytes_.size() - pos_ : 0;
    const std::size_t got = static_cast<std::size_t>(avail < n ? avail : n);
    if (got != 0 && dst != nullptr) std::memcpy(dst, bytes_.data() + pos_, got);
    pos_ += got;
    return got == n;
  }
  template <class T>
  bool value(T& out) {
    return read(&out, sizeof(T));
  }
  // Reads n bytes into a vector (resized to n; the unread tail stays zero on a short read).
  bool bytes(std::vector<std::uint8_t>& out, std::size_t n) {
    out.assign(n, 0);
    return read(out.data(), n);
  }

  // fread(tag, 2) then fread(size, 4); false when either is short.
  // Every header read is also appended to headers() for diagnostics.
  bool header(ChunkHeader& out) {
    out = ChunkHeader{};
    out.offset = pos_;
    if (!value(out.tag)) return false;
    if (!value(out.size)) return false;
    headers_.push_back(out);
    return true;
  }
  // ftell, read a header, fseek back. (Its result is ignored by every caller.)
  ChunkHeader peek_header() {
    const std::uint64_t saved = pos_;
    ChunkHeader h;
    h.offset = pos_;
    value(h.tag);
    value(h.size);
    pos_ = saved;
    return h;
  }
  // read a header, fseek(size - 6, SEEK_CUR).
  bool skip_chunk() {
    ChunkHeader h;
    h.offset = pos_;
    value(h.tag);
    value(h.size);
    headers_.push_back(h);
    return seek_cur(static_cast<std::int64_t>(static_cast<std::int32_t>(h.size)) - 6);
  }

  const std::vector<ChunkHeader>& headers() const { return headers_; }

 private:
  std::span<const std::uint8_t> bytes_;
  std::uint64_t pos_ = 0;
  std::vector<ChunkHeader> headers_;
};

}  // namespace fc::assets
