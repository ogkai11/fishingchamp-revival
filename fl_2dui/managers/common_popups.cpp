#include "fl_2dui/managers/common_popups.h"

#include <format>

#include "fl_2dui/panels/panel.h"
#include "fl_2dui/ui_root.h"

namespace fc::ui {

CommonPopups::~CommonPopups() { page_.reset(); }

const char* CommonPopups::file_of(int n) {
  switch (n) {  // switch (strings...)
    case 1: return "HELP.mpd";
    case 2: return "HOTKEY.mpd";
    case 3: return "LEVEL_GRADE_INFO.mpd";
    case 4: return "FishingOn_Help.mpd";
    case 5: return "CashItem_Expired.mpd";
    case 6: return "GameInUIPopUp.mpd";
    default: return nullptr;
  }
}

bool CommonPopups::load(int n) {
  if (current_ == n) return false;
  if (page_) {
    root_.logf(std::format("{} Release", file_of(current_) ? file_of(current_) : "popup"));
    page_.reset();
  }
  const char* f = file_of(n);
  if (!f) return false;
  std::string err;
  page_ = Page::load(root_.vfs(), f, root_.services(), err);
  if (!page_) {
    root_.logf(std::format("{} Load Fail!: {}", f, err));  // "%s Load Fail!!"
  } else {
    if (Control* r = page_->root()) {
      frame_root::hide_all(*r);
      frame_root::init_all(*r);
    }
    root_.logf(std::format("{} Load OK!", f));  // "%s Load OK!!"
    root_.popup_up() = 1;
  }
  current_ = n;  // (set even when the load failed, like the original)
  return true;
}

void CommonPopups::release() {
  if (page_) {
    page_.reset();
    root_.logf(std::format("{} Release", file_of(current_) ? file_of(current_) : "popup"));
  }
  current_ = 0;
}

bool CommonPopups::message(std::uint32_t msg, int a, int, int) {
  // LUI: case 0x2083802 (the rename window of popup 6, GameInUIPopUp.mpd): 2 loads
  // popup 6 when needed and shows it centred, 1 hides it.
  if (msg == 0x2083802) {
    if (a == 2 && current_ != 6) load(6);
    Control* r = page_ && current_ == 6 ? page_->root() : nullptr;
    if (!r) return true;
    if (a == 1) frame_root::hide(*r, msg);
    else if (a == 2) frame_root::show_aligned(*r, msg, 0, root_.screen());
    return true;
  }
  struct Pos {
    std::uint32_t tag;
    int x, y;
  };
  // popup cases (positions pushed before).
  static constexpr Pos kPos[] = {
      {0x2082501, 10, 10},    {0x2082502, 0x5c, 10},  {0x2082503, 0x5c, 10},   {0x2082504, 0x5c, 10},
      {0x2082505, 0x5c, 10},  {0x2082506, 0x5c, 10},  {0x2082507, 0x5c, 10},   {0x2082510, 0x2c, 0x9a},
      {0x2082520, 0x152, 0xb6}, {0x2082530, 0xe9, 0x93}, {0x2082540, 0x2b7, 0}, {0x2082550, 0x129, 0xce},
  };
  for (const Pos& p : kPos) {
    if (p.tag != msg) continue;
    Control* r = page_ ? page_->root() : nullptr;
    if (!r) return true;
    if (a == 1) {
      frame_root::hide(*r, msg);
    } else if (a == 2) {
      if (msg == 0x2082510) {     // the hot-key frame: only when it is not visible yet
        if (Panel* pnl = frame_root::find(*r, msg); pnl && pnl->visible()) return true;
      }
      frame_root::show_at(*r, msg, {p.x, p.y});
    }
    return true;
  }
  return false;
}

}  // namespace fc::ui
