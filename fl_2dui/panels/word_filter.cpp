#include "fl_2dui/panels/word_filter.h"

#include <cstdlib>
#include <cstring>
#include <cwchar>

#include "engine/assets/vfs.h"
#include "fl_2dui/text_renderer.h"

namespace fc::ui {

// The index: walking the words in file order, the first character of a
// word that differs from the previous recorded first character is inserted (if not present yet)
// with that word's index.
void WordFilter::build_index(const std::vector<std::wstring>& words, std::unordered_map<wchar_t, int>& index) {
  index.clear();
  wchar_t prev = 0;
  for (int i = 0; i < static_cast<int>(words.size()); ++i) {
    const wchar_t first = words[static_cast<std::size_t>(i)].empty() ? L'\0' : words[static_cast<std::size_t>(i)][0];
    if (first == prev) continue;
    index.emplace(first, i);  // keeps the first run (hash_map insert of an existing key does nothing)
    prev = first;
  }
}

bool WordFilter::load_abuse(assets::IgdStream s) {
  abuse_.clear();
  std::string line;
  while (s.get_string(line, 0x20)) {
    if (!line.empty()) line.pop_back();
    abuse_.push_back(cp949_to_wide(line));
  }
  build_index(abuse_, abuse_index_);
  abuse_count_ = static_cast<int>(abuse_.size()) - 1;
  abuse_loaded_ = true;
  return true;
}

bool WordFilter::load_chatword(assets::IgdStream s) {
  words_.clear();
  motions_.clear();
  std::string line;
  s.get_string(line, 0x20);  // header "chatmotion\tmotionnumber" (a missing one is only logged)
  while (s.get_string(line, 0x20)) {
    std::vector<char> buf(line.begin(), line.end());
    buf.push_back('\0');
    std::string word;
    int motion = 0;  // the original leaves the slot uninitialised when there is no second token
    char* ctx = nullptr;
    if (char* tok = strtok_s(buf.data(), "\t", &ctx)) {  // strtok(line, "\t")
      word = tok;
      if (char* num = strtok_s(nullptr, "\t", &ctx)) motion = std::atoi(num);
    }
    words_.push_back(cp949_to_wide(word));
    motions_.push_back(motion);
  }
  build_index(words_, words_index_);
  chatword_loaded_ = true;
  return true;
}

bool WordFilter::load(const assets::Vfs& vfs, std::string& error) {
  assets::IgdStream s;
  std::string e;
  bool ok = true;
  // FLApp::GetIGD(4) = NGR.IGD
  if (vfs.open(assets::ArchiveId::NGR, "ABUSE.TXT", s, e)) {
    load_abuse(std::move(s));
  } else {
    error = "Init Word Filter FAILED!";
    ok = false;
  }
  assets::IgdStream c;
  if (vfs.open(assets::ArchiveId::NGR, "CHATWORD.TXT", c, e)) {
    load_chatword(std::move(c));
  } else {
    if (!error.empty()) error += " ";
    error += "Init ChatWord Filter FAILED!";
    ok = false;
  }
  return ok;
}

bool WordFilter::is_abusive(std::string_view text_cp949) const {
  if (!abuse_loaded_) return false;
  std::wstring w = cp949_to_wide(text_cp949);
  const std::size_t n = w.size() + 1;  // cchWideChar includes the terminator
  for (std::size_t pos = 0; pos < n; ++pos) {
    const wchar_t c = pos < w.size() ? w[pos] : L'\0';
    auto it = abuse_index_.find(c);
    if (it == abuse_index_.end()) continue;
    int i = it->second;
    const std::wstring& first_word = abuse_[static_cast<std::size_t>(i)];
    const wchar_t first = first_word.empty() ? L'\0' : first_word[0];
    while (i < abuse_count_) {
      const std::wstring& word = abuse_[static_cast<std::size_t>(i)];
      if ((word.empty() ? L'\0' : word[0]) != first) break;
      if (std::wcsstr(w.c_str() + pos, word.c_str()) != nullptr) return true;
      ++i;
    }
  }
  return false;
}

std::optional<int> WordFilter::chat_motion(std::string_view text_cp949) const {
  if (!chatword_loaded_ || text_cp949.size() > 6) return std::nullopt;
  const std::wstring w = cp949_to_wide(text_cp949);
  const wchar_t c = w.empty() ? L'\0' : w[0];
  auto it = words_index_.find(c);
  if (it == words_index_.end()) return std::nullopt;
  int i = it->second;
  const wchar_t first = c;
  while (i < static_cast<int>(words_.size())) {
    const std::wstring& word = words_[static_cast<std::size_t>(i)];
    if ((word.empty() ? L'\0' : word[0]) != first) break;
    if (std::wcscmp(w.c_str(), word.c_str()) == 0) {
      const int m = motions_[static_cast<std::size_t>(i)];
      if (m >= 1 && m <= 7) return 0x2E + m;  // 1..7 -> 0x2F..0x35
      return m;
    }
    ++i;
  }
  return std::nullopt;
}

}  // namespace fc::ui
