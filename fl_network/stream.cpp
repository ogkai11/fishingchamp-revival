#include "fl_network/stream.h"

namespace fc::net {

bool StreamWriter::fail(const char* why) {
  if (!error_) error_ = why;
  return false;
}

// SockBuf::write(const string&): length > 0x100 is refused and nothing is written.
// We also refuse exactly 0x100 (A-W1-03): its length byte would wrap to 0.
void StreamWriter::write_str8(std::string_view s) {
  if (s.size() > kShortStringMax) {
    fail("short string longer than 0xFF bytes");
    return;
  }
  write_u8(static_cast<std::uint8_t>(s.size()));
  put(s.data(), s.size());
}

// SockBuf::write(const text&): length > 0x2000 is refused.
void StreamWriter::write_str16(std::string_view s) {
  if (s.size() > kLongStringLimit) {
    fail("long string longer than 0x2000 bytes");
    return;
  }
  write_u16(static_cast<std::uint16_t>(s.size()));
  put(s.data(), s.size());
}

bool StreamReader::fail(const char* why) {
  if (!error_) error_ = why;
  return false;
}

bool StreamReader::read_str8(std::string& s) {
  std::uint8_t n = 0;
  if (!read_u8(n)) return false;
  if (remaining() < n) return fail("string longer than the body");
  s.assign(reinterpret_cast<const char*>(data_.data() + pos_), n);
  pos_ += n;
  return true;
}

bool StreamReader::read_str16(std::string& s) {
  std::uint16_t n = 0;
  if (!read_u16(n)) return false;
  if (remaining() < n) return fail("string longer than the body");
  s.assign(reinterpret_cast<const char*>(data_.data() + pos_), n);
  pos_ += n;
  return true;
}

bool StreamReader::read_bytes(std::vector<std::uint8_t>& out, std::size_t n) {
  if (error_ || remaining() < n) return fail("raw block longer than the body");
  out.assign(data_.begin() + static_cast<std::ptrdiff_t>(pos_),
             data_.begin() + static_cast<std::ptrdiff_t>(pos_ + n));
  pos_ += n;
  return true;
}

}  // namespace fc::net
