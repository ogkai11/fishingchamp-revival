#include "fl_2dui/managers/chat_log.h"

namespace fc::ui {

int ChatLog::index(int tab) const {
  switch (tab) {
    case 0:
    case 200: return 0;
    case 1: return 1;
    case 3: return 2;
    case 8: return 3;
    case 4: return 4;
    default: return -1;
  }
}

// (+ the per-list push): append, then trim at 0x100 lines.
void ChatLog::add_to_tab(int tab, int type, std::string_view text_cp949) {
  const int i = index(tab);
  if (i < 0) return;
  auto& l = lists_[static_cast<std::size_t>(i)];
  ChatLine line;
  line.type = type;
  line.text_cp949.assign(text_cp949.substr(0, 0xFF));  // char[0x100]
  l.push_back(std::move(line));
  if (static_cast<int>(l.size()) > kMaxLines) l.pop_front();  // count 0x100 -> 0xFF, erase first
}

void ChatLog::add(int type, std::string_view text_cp949, int current_tab) {
  switch (type) {
    case 0:
    case 200: add_to_tab(0, type, text_cp949); break;
    case 1: add_to_tab(1, type, text_cp949); break;
    case 3:
    case 6: add_to_tab(3, type, text_cp949); break;
    case 4:
    case 9:
      if (current_tab != 4) add_to_tab(current_tab, type, text_cp949);
      add_to_tab(4, type, text_cp949);
      break;
    case 8: add_to_tab(8, type, text_cp949); break;
    case 100: add_to_tab(current_tab, type, text_cp949); break;
    default: break;  // other types are not stored (emotes 10..16 only show a balloon)
  }
}

void ChatLog::clear(int tab) {
  const int i = index(tab);
  if (i >= 0) lists_[static_cast<std::size_t>(i)].clear();
}

const std::deque<ChatLine>& ChatLog::lines(int tab) const {
  const int i = index(tab);
  return i < 0 ? none_ : lists_[static_cast<std::size_t>(i)];
}

// colour switch, per tab.
std::uint32_t ChatLog::row_color(int tab, int type, std::uint32_t def) {
  switch (tab) {
    case 0:
    case 200:
      switch (type) {
        case 0: return 0xFFFFFF99;
        case 4: return 0xFF00FFFF;
        case 9: return 0xFFFF50D6;
        case 100: return 0xFFFF9900;
        case 200: return 0xFFFF0000;
        default: return def;
      }
    case 1:
      switch (type) {
        case 1: return 0xFFFFFF99;
        case 4: return 0xFF00FFFF;
        case 9: return 0xFFFF50D6;
        case 100: return 0xFFFF9900;
        default: return def;
      }
    case 3:
      switch (type) {
        case 3: return 0xFFFFFF71;
        case 4: return 0xFF00FFFF;
        case 6: return 0xFFFF00C3;
        case 9: return 0xFFFF50D6;
        case 100: return 0xFFFF9900;
        default: return def;
      }
    case 4:
      switch (type) {
        case 4: return 0xFF00FFFF;
        case 9: return 0xFFFF50D6;
        case 100: return 0xFFFF9900;
        default: return def;
      }
    case 8:
      switch (type) {
        case 4: return 0xFF00FFFF;
        case 8: return 0xFF48FFC2;
        case 9: return 0xFFFF50D6;
        case 100: return 0xFFFF9900;
        default: return def;
      }
    default: return def;
  }
}

}  // namespace fc::ui
