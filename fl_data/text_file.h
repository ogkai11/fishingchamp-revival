// Shared pieces of the plain-text table loaders.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "engine/assets/igd_stream.h"
#include "fl_data/crt.h"

namespace fc::data {

// The "whole file split" pattern of GAMEINMESSAGE, GUIDEMESSAGE
// STRINGDATA and FILTERINGMESSAGE: Seek(0, end) to get the size,
// new char[size+1] zeroed, Read(size) raw (no CRLF folding), then strtok(buf, delims) until NULL.
// Consecutive delimiters collapse (strtok skips leading delimiters): split on LF only, a blank
// CRLF line is still the token CR and keeps its id; split on CR+LF, blank lines vanish.
inline std::vector<std::string> split_whole_file(assets::IgdStream& s, std::string_view delims) {
  s.seek(0, assets::IgdStream::kEnd);
  const std::uint32_t size = s.tell();
  s.seek(0, assets::IgdStream::kSet);
  std::string buf(size, '\0');
  s.read(buf.data(), size);
  std::vector<std::string> out;
  StrTok tok(buf);
  for (auto t = tok.next(delims); t; t = tok.next(delims)) out.push_back(std::move(*t));
  return out;
}

// One message of a table split on "\n" only: the entry still ends with the '\r' of the CRLF line
// end (the original keeps it in memory). This strips that one '\r' for display and tests.
inline std::string_view strip_cr(std::string_view s) {
  if (!s.empty() && s.back() == '\r') s.remove_suffix(1);
  return s;
}

// Strips one trailing '\n' (fields that strtok("\t") leaves at the end of a GetString line).
inline std::string_view strip_lf(std::string_view s) {
  if (!s.empty() && s.back() == '\n') s.remove_suffix(1);
  return s;
}

}  // namespace fc::data
