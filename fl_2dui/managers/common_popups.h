// The common manager's popup page (FLCommonControl page, file name, root;
// loaded popup's number). Part of FLCommonControl
//   Load(n): n = 1 HELP.mpd, 2 HOTKEY.mpd, 3 LEVEL_GRADE_INFO.mpd,
//                  4 FishingOn_Help.mpd, 5 CashItem_Expired.mpd, 6 GameInUIPopUp.mpd. Returns 0 when
//                  popup n is already loaded; otherwise releases the old one, loads the new one into
//                  page slot 1, hides all its panels, runs their OnInit and sets
//   Release: page slot 1 released
//   (the popup cases): 0x2082501 (10,10), 0x2082502..0x2082507 (92,10), 0x2082510
//                  (44,154, only when not visible), 0x2082520 (338,182), 0x2082530 (233,147),
//                  0x2082540 (695,0), 0x2082550 (297,206) +; a = 1 hides
//                  a = 2 shows at the position on the first show.
// Deviation (A-HUD-07): the popup page is held here instead of in FL2DUI page slot 1, which the
// in-game shop page (FLGameInControl, G5) and CharCreate also use; sharing the slot would
// leave the other manager with a dangling page.
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "fl_2dui/mpd_binder.h"

namespace fc::ui {

class UiRoot;
struct UiInput;

class CommonPopups {
 public:
  explicit CommonPopups(UiRoot& root) : root_(root) {}
  ~CommonPopups();
  bool load(int n);
  void release();
  int current() const { return current_; }
  Page* page() const { return page_.get(); }
  // The popup cases. False when `msg` is not a popup message.
  bool message(std::uint32_t msg, int a, int b, int c);
  static const char* file_of(int n);
  // (a popup's close button, FIX2): the common manager's tick
  // then releases the popup page and clears the flag.
  void request_release() { release_requested_ = true; }
  bool take_release_request() {
    const bool r = release_requested_ && page_ != nullptr;
    if (r) release_requested_ = false;
    return r;
  }

 private:
  UiRoot& root_;
  std::unique_ptr<Page> page_;
  int current_ = 0;
  bool release_requested_ = false;  // (FIX2)
};

}  // namespace fc::ui
