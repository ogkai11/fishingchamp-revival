// The chat word filters (FL_MAIN, object created in WinMain 0x41FD..):
//
//   ABUSE.TXT (NGR.IGD, load, check): forbidden words. A chat line that
//                contains one is replaced by a random FILTERINGMESSAGE line.
//   CHATWORD.TXT (NGR.IGD, load, check): "word<TAB>motion" lines after a
//                header line; a chat line that IS such a word plays an emote (types 10..16).
//
// Both lists are read with CIGDFile::GetString(buf, 0x20) and converted with
// MultiByteToWideChar(CP_ACP) (cp949 on the Korean client the data was made for, A-HUD-05). An
// index maps a first character to the index of the first word of the FIRST run of words that
// start with it (the files are not sorted, so later runs are never reached). Quirks kept on
// purpose (they change which lines are caught):
//   - ABUSE: each line loses its last character (meant for the '\n'; the last line of the file
//     has none, so it loses a real letter); the check loop stops at count-1, so the last word is
//     never tested; wcsstr is case sensitive and searches from every position of the line.
//   - CHATWORD: lines longer than 6 bytes are never emotes; only the first character's run is
//     searched, with a whole-string compare.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fc::assets {
class Vfs;
class IgdStream;
}  // namespace fc::assets

namespace fc::ui {

class WordFilter {
 public:
  // from the NGR archive. False (with the original's log texts
  // "Init Word Filter FAILED!" / "Init ChatWord Filter FAILED!") when a file is missing.
  bool load(const assets::Vfs& vfs, std::string& error);
  bool load_abuse(assets::IgdStream s);
  bool load_chatword(assets::IgdStream s);
  bool loaded() const { return abuse_loaded_ && chatword_loaded_; }

  // the line contains a forbidden word.
  bool is_abusive(std::string_view text_cp949) const;
  // the motion id (0x2F..0x35 for motions 1..7, else the raw number) when the
  // whole line is a chat word.
  std::optional<int> chat_motion(std::string_view text_cp949) const;

  const std::vector<std::wstring>& abuse_words() const { return abuse_; }
  const std::vector<std::wstring>& chat_words() const { return words_; }

 private:
  static void build_index(const std::vector<std::wstring>& words, std::unordered_map<wchar_t, int>& index);
  std::vector<std::wstring> abuse_;
  std::unordered_map<wchar_t, int> abuse_index_;
  int abuse_count_ = 0;  // (the check bound)
  std::vector<std::wstring> words_;
  std::vector<int> motions_;
  std::unordered_map<wchar_t, int> words_index_;
  bool abuse_loaded_ = false, chatword_loaded_ = false;
};

}  // namespace fc::ui
