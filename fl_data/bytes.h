// Little-endian field readers for fixed-size disk records (x64-safe: never memcpy a struct).
#pragma once

#include <cstdint>
#include <cstring>
#include <span>
#include <string>

#include "fl_data/crt.h"

namespace fc::data {

inline std::uint16_t le16(std::span<const std::uint8_t> r, std::size_t off) {
  return static_cast<std::uint16_t>(r[off] | (r[off + 1] << 8));
}
inline std::uint32_t le32(std::span<const std::uint8_t> r, std::size_t off) {
  return static_cast<std::uint32_t>(r[off]) | (static_cast<std::uint32_t>(r[off + 1]) << 8) |
         (static_cast<std::uint32_t>(r[off + 2]) << 16) |
         (static_cast<std::uint32_t>(r[off + 3]) << 24);
}
inline std::int32_t le32s(std::span<const std::uint8_t> r, std::size_t off) {
  return static_cast<std::int32_t>(le32(r, off));
}
// A char[n] field read as a C string (strcpy semantics: up to the first NUL inside the field).
inline std::string cstr(std::span<const std::uint8_t> r, std::size_t off, std::size_t n) {
  return c_str_of(std::string_view(reinterpret_cast<const char*>(r.data() + off), n));
}

}  // namespace fc::data
