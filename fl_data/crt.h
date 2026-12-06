// Ports of the MSVC C runtime calls the original table loaders lean on: strtok, atoi, atof.
//
// The text loaders (FLQuestData, FLStrData, LETxtData, FIGHTINGDATA, SOUNDLOG) split lines with
// strtok and convert with atoi/atof. Their quirks decide what the tables contain, so they are
// reproduced exactly instead of using a "nicer" splitter:
//   * strtok skips LEADING delimiters, so empty fields between two tabs collapse ("a\t\tb" gives
//     "a", "b"), and a line made only of delimiters yields no token at all.
//   * the delimiter set is a set of single characters ("\t", "\n", "\r\n", ",").
//   * the buffer is a C string: everything after the first NUL byte is invisible.
//   * atoi/atof accept leading whitespace and stop at the first character they cannot use
//     ("102cm" -> 102, "" -> 0). They are called on a NULL pointer in a few loaders when a line has
//     fewer fields than expected (an access violation in the original); here that is 0.
#pragma once

#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace fc::data {

// One strtok session over a private copy of a C string (MSVC strtok semantics, but without the
// hidden global state, so several sessions can be alive at once).
class StrTok {
 public:
  explicit StrTok(std::string_view text) : buf_(text.substr(0, text.find('\0'))) {}

  // strtok(first ? buf : NULL, delims): the next token, or nullopt when none is left.
  std::optional<std::string> next(std::string_view delims) {
    std::size_t p = pos_;
    while (p < buf_.size() && delims.find(buf_[p]) != std::string_view::npos) ++p;
    if (p >= buf_.size()) {
      pos_ = buf_.size();
      return std::nullopt;
    }
    std::size_t e = p;
    while (e < buf_.size() && delims.find(buf_[e]) == std::string_view::npos) ++e;
    pos_ = e < buf_.size() ? e + 1 : e;  // the delimiter is overwritten with NUL and skipped
    return buf_.substr(p, e - p);
  }

 private:
  std::string buf_;
  std::size_t pos_ = 0;
};

// atoi: leading whitespace, optional sign, decimal digits. Overflow wraps like the 32-bit CRT
// accumulator (never reached by the shipped files).
inline std::int32_t c_atoi(std::string_view s) {
  std::size_t i = 0;
  while (i < s.size() && (s[i] == ' ' || (s[i] >= '\t' && s[i] <= '\r'))) ++i;
  bool neg = false;
  if (i < s.size() && (s[i] == '+' || s[i] == '-')) neg = s[i++] == '-';
  std::uint32_t v = 0;
  while (i < s.size() && s[i] >= '0' && s[i] <= '9') v = v * 10u + static_cast<std::uint32_t>(s[i++] - '0');
  return static_cast<std::int32_t>(neg ? 0u - v : v);
}
// atoi of a strtok result (NULL -> 0, see the file comment).
inline std::int32_t atoi_tok(const std::optional<std::string>& s) {
  return s ? c_atoi(std::string_view(*s)) : 0;
}

// atof: strtod in the "C" locale (the original never calls setlocale for LC_NUMERIC).
inline double c_atof(const std::string& s) { return std::strtod(s.c_str(), nullptr); }
inline double atof_tok(const std::optional<std::string>& s) { return s ? c_atof(*s) : 0.0; }

// MSVC ftol: truncation toward zero (the quest loader stores atof results through ftol).
inline std::int32_t c_ftol(double v) { return static_cast<std::int32_t>(v); }

// A C string field copied with strcpy into a fixed buffer: the text up to the first NUL.
inline std::string c_str_of(std::string_view raw) { return std::string(raw.substr(0, raw.find('\0'))); }

}  // namespace fc::data
