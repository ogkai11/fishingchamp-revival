// Byte stream used by every message's serialize/deserialize (FL_NETWORK).
//
// stream object (report 03 §1). The original reads and writes straight
// on the socket ring buffer (SockBuf); its slots, all little-endian:
//
//   read string, u16 length write string, u16 length, max 0x2000
//         string, u8 length string, u8 length, max 0x100
//         8 bytes 8 bytes
//         i32, f32, u32 i32, f32, u32
//         i16, u16 i16, u16
//         u8, i8 u8, i8
//   raw bytes: read, write.
//
// Differences from the original, on purpose:
//  * The reader is bounded by the frame body. Reading past it fails (the original would read
//    into the next packet). A failed read leaves the value unchanged and makes ok() false.
//  * Short strings longer than 0xFF bytes are rejected. The original rejects > 0x100 and, for
//    exactly 0x100, writes the length byte 0x00 followed by 256 bytes, which corrupts the
//    stream (ASSUMPTION A-W1-03 in docs/assumptions.md).
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fc::net {

// "SockBuf::write(cosnt string&) - got bad str.size(%d)" when size > 0x100.
inline constexpr std::size_t kShortStringLimit = 0x100;
// Largest short string we write: the u8 length must hold it (see A-W1-03).
inline constexpr std::size_t kShortStringMax = 0xFF;
// long string (u16 length) limit 0x2000. No message uses it (report 03 §7).
inline constexpr std::size_t kLongStringLimit = 0x2000;

class StreamWriter {
 public:
  StreamWriter() = default;
  explicit StreamWriter(std::vector<std::uint8_t>* sink) : out_(sink) {}
  StreamWriter(const StreamWriter&) = delete;  // out_ may point at own_
  StreamWriter& operator=(const StreamWriter&) = delete;

  void write_u8(std::uint8_t v) { put(&v, 1); }
  void write_i8(std::int8_t v) { put(&v, 1); }
  void write_u16(std::uint16_t v) { put(&v, 2); }
  void write_i16(std::int16_t v) { put(&v, 2); }
  void write_u32(std::uint32_t v) { put(&v, 4); }
  void write_i32(std::int32_t v) { put(&v, 4); }
  void write_f32(float v) { put(&v, 4); }            // (bit copy, NaN payloads kept)
  void write_u64(std::uint64_t v) { put(&v, 8); }
  // u8 length + bytes, no terminator.
  void write_str8(std::string_view s);
  // u16 length + bytes. Unused by the 225 messages.
  void write_str16(std::string_view s);
  // raw bytes.
  void write_bytes(std::span<const std::uint8_t> b) { put(b.data(), b.size()); }

  // Marks the stream bad (first error text is kept). Returns false for use in returns.
  bool fail(const char* why);
  bool ok() const { return error_ == nullptr; }
  const char* error() const { return error_; }

  const std::vector<std::uint8_t>& bytes() const { return *out_; }
  std::size_t size() const { return out_->size(); }

 private:
  void put(const void* p, std::size_t n) {
    const auto* b = static_cast<const std::uint8_t*>(p);
    out_->insert(out_->end(), b, b + n);
  }

  std::vector<std::uint8_t> own_;
  std::vector<std::uint8_t>* out_ = &own_;
  const char* error_ = nullptr;
};

class StreamReader {
 public:
  explicit StreamReader(std::span<const std::uint8_t> data) : data_(data) {}

  bool read_u8(std::uint8_t& v) { return get(&v, 1); }
  bool read_i8(std::int8_t& v) { return get(&v, 1); }
  bool read_u16(std::uint16_t& v) { return get(&v, 2); }
  bool read_i16(std::int16_t& v) { return get(&v, 2); }
  bool read_u32(std::uint32_t& v) { return get(&v, 4); }
  bool read_i32(std::int32_t& v) { return get(&v, 4); }
  bool read_f32(float& v) { return get(&v, 4); }
  bool read_u64(std::uint64_t& v) { return get(&v, 8); }
  // u8 length, then the bytes.
  bool read_str8(std::string& s);
  // u16 length, then the bytes.
  bool read_str16(std::string& s);
  // n raw bytes.
  bool read_bytes(std::vector<std::uint8_t>& out, std::size_t n);

  bool fail(const char* why);
  bool ok() const { return error_ == nullptr; }
  const char* error() const { return error_; }

  std::size_t consumed() const { return pos_; }
  std::size_t remaining() const { return data_.size() - pos_; }

 private:
  bool get(void* p, std::size_t n) {
    if (error_ || remaining() < n) return fail("read past the end of the body");
    std::memcpy(p, data_.data() + pos_, n);
    pos_ += n;
    return true;
  }

  std::span<const std::uint8_t> data_;
  std::size_t pos_ = 0;
  const char* error_ = nullptr;
};

}  // namespace fc::net
