#include "engine/assets/igd_stream.h"

#include <algorithm>
#include <cstring>

namespace fc::assets {

std::uint32_t IgdStream::read(void* dst, std::uint32_t count) {
  // if (size < pos + count) count = size - pos.
  const std::uint32_t left = size() - pos_;
  const std::uint32_t n = std::min(count, left);
  if (n > 0) std::memcpy(dst, bytes_.data() + pos_, n);
  pos_ += n;
  return n;
}

int IgdStream::getc() {
  if (pos_ >= size()) return -1;
  return static_cast<int>(static_cast<std::int8_t>(bytes_[pos_++]));
}

int IgdStream::seek(std::int32_t offset, std::uint32_t origin) {
  const std::int64_t size64 = size();
  std::int64_t target;
  switch (origin) {
    case kSet:
      target = offset < 1 ? 0 : offset;
      break;
    case kCur:
      target = static_cast<std::int64_t>(pos_) + offset;
      break;
    case kEnd:
      target = offset >= 0 ? size64 : size64 + offset;
      break;
    default:
      return 0;  // any other origin returns 0 without moving
  }
  pos_ = static_cast<std::uint32_t>(std::clamp<std::int64_t>(target, 0, size64));
  return 0;
}

bool IgdStream::get_string(std::string& line, int n) {
  line.clear();
  if (pos_ >= size() || n <= 0) return false;
  // if (size < pos + n) n = size - pos + 1, then fgets(buf, n, file).
  std::uint32_t limit = static_cast<std::uint32_t>(n);
  if (static_cast<std::uint64_t>(pos_) + limit > size()) limit = size() - pos_ + 1;
  // fgets: at most limit-1 bytes, stops after a '\n'.
  std::uint32_t taken = 0;
  while (taken + 1 < limit && pos_ + taken < size()) {
    const char c = static_cast<char>(bytes_[pos_ + taken]);
    ++taken;
    line.push_back(c);
    if (c == '\n') break;
  }
  pos_ += taken;
  if (line.size() > 1 && line[line.size() - 1] == '\n' && line[line.size() - 2] == '\r') {
    line.erase(line.size() - 2, 1);  // "\r\n" -> "\n"
  }
  return true;
}

void IgdStream::pop() {
  if (saved_.empty()) return;
  pos_ = std::min(saved_.back(), size());
  saved_.pop_back();
}

}  // namespace fc::assets
