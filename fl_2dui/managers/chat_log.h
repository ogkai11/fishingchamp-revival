// The chat log behind the chat windows (object, FLChatLog [name ours]).
//
// One record per line: 0x108 bytes {u32 0, u32 type, char text[0x100]} built
// Five lists, one per chat tab (MainGame):
//   tab 0 general vector, count types 0 and 200 (accessor)
//   tab 1, count type 1
//   tab 3 system, count types 3 and 6
//   tab 8, count type 8
//   tab 4 whisper, count types 4 and 9
// add: a record goes to its type's list; types 4/9 are also added to the CURRENT tab's
// list when that is not tab 4; type 100 (system line) goes only to the current tab's list
// A list keeps at most 255 lines: when its count reaches 0x100 the count becomes 0xFF
// and the oldest line is erased.
// Cell text/colour of a row: (the chat list boxes' text callback).
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>

namespace fc::ui {

struct ChatLine {
  int type = 0;
  std::string text_cp949;  // char[0x100]
};

class ChatLog {
 public:
  static constexpr int kMaxLines = 0xFF;
  // The tabs the original keeps a list for (MainGame values).
  static bool valid_tab(int tab) { return tab == 0 || tab == 1 || tab == 3 || tab == 4 || tab == 8; }

  // `current_tab` = MainGame.
  void add(int type, std::string_view text_cp949, int current_tab);
  // into the current tab's list.
  void add_to_tab(int tab, int type, std::string_view text_cp949);
  // clears the system (tab 3) list.
  void clear(int tab);
  const std::deque<ChatLine>& lines(int tab) const;
  // the colour a row of `tab` is drawn in (D3DCOLOR); `def` when the type has no
  // colour in that tab (the original then leaves the caller's colour, A-HUD-06).
  static std::uint32_t row_color(int tab, int type, std::uint32_t def);

 private:
  int index(int tab) const;
  std::array<std::deque<ChatLine>, 5> lists_;
  std::deque<ChatLine> none_;
};

}  // namespace fc::ui
