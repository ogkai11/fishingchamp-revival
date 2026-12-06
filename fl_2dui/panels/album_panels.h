// L11: the character info window and the fish album (A-FIX2-08 / A-FIX2-09).
//
// FlCCharacterInfo_Pannel 0x2082111 (GameInUI.mpd; factory, ctor, 0x130 bytes)
//   OnInit: buttons 0x20 / 0x21, edits 0x10..0x18, progress
//                    bars 1..6, label frames 0x30..0x35
//   OnShow interface (the texts), then
//   draw (interface): base draw, then the same texts as
//   tick: the label frame under the cursor -> FLGameInControl
//                    position - 0x54 in y, balloon 0x2082137 shown with index + 1; else hidden
//   click: 0x20 (close) and 0x21 (X) -> MainPannel (the window toggle)
//   shown at (0xDE, 0x138); toggled by the C key
//   and the system menu's CHARACTER INFO.
//
// FlCharInfo_Balloon 0x2082137 (GameInUI.mpd; ctor, 0xDC bytes)
//   OnInit: edit 1; draw: base draw, then edit 1 = "%s" of STRINGDATA
//   [index + 0x32] (0x33 equipment capacity .. 0x38 HP). Shown at (0xC, - 10).
//
// FLCFishAlbumFrame 0x2083502 (GameInUISub.mpd; factory, ctor, 0x1AC bytes)
//   ctor pages (8) (FISH rows with a catalog number), page
//   OnInit: buttons 1..3, edits 0x10..0x40 ((id - 0x10) * 4) emptied
//   OnShow: edit 0x40 = "1/%d" (pages), then the fill of the current page
//   fill: edit 0x40 "%d/%d"; per entry i (0..7) of index (page - 1) * 8 + i:
//            number edit 0x18 + i "No.%d"; past the count all five texts empty; an entry never
//            registered only its number; else 0x20 + 4i "%s\r\n" FISH name,
//            0x21 + 4i "%0.2fCm\r\n" length, 0x22 + 4i "%s\r\n" ;MapName, 0x23 + 4i
//            "%s\r\n" the date
//   tick (and again in the draw): with nothing in the hand
//            (FLItemManager), the picture edit (0x10 + i) under the cursor puts
//            {catalog fish id, count 1} into the picked record (container 0, slot 0)
//            and sets /565C = the picture's position + (0, 199); the fish menu
//            0x2082126 is shown (2) when an entry of the page is under the cursor, else hidden (1)
//   draw: base draw, then per registered entry the FISH picture
//            128 x 64, at the picture edit + (1, 1)
//   click: 1 -> MainPannel (album off), 2 previous page (1 wraps to the
//            last), 3 next page (the last wraps to 1), each followed by the fill
//
// FlCFishMenuPannel 0x2082126 (the "Fish Data" the album's hover shows) is FIX3's port
//   (fl_2dui/panels/fish_viewer_panels.h: FishMenuPanel, shown by fishview::fish_viewer_message at
//   (0x81) = ItemUi fish_info_x / fish_info_y - 0x81).
#pragma once

#include <array>
#include <cstdint>

#include "fl_2dui/panels/panel.h"

namespace fc::ui {

class GameInControl;
class ProgressBar;
class EditBox;

namespace album {
inline constexpr std::uint32_t kCharInfo = 0x2082111;
inline constexpr std::uint32_t kCharInfoBalloon = 0x2082137;
inline constexpr std::uint32_t kAlbum = 0x2083502;
inline constexpr std::uint32_t kFishMenu = 0x2082126;
inline constexpr Point kCharInfoPos{0xDE, 0x138};
inline constexpr int kEntries = 8;
}  // namespace album

class GameCharInfoPanel final : public Panel {
 public:
  GameCharInfoPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  void on_show() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  void tick(float dt) override;
  bool handle(Control& src, std::uint32_t event) override;

 private:
  void refresh();
  int hovered_ = -2;  // the label frame under the cursor last tick (-1 none; -2 unknown)
};

class CharInfoBalloonPanel final : public Panel {
 public:
  CharInfoBalloonPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void draw(UiRenderer& r, int ox, int oy) override;
  int index = 0;  // 1..6 = the label frame 0x30..0x35 under the cursor
};

class AlbumPanel final : public Panel {
 public:
  AlbumPanel(Page& page, const assets::mpd::Node& node);
  void on_init() override;
  void on_show() override;
  void tick(float dt) override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;
  void fill(int page);                                      // (0 = the current page)
  int pages() const { return pages_; }
  int current_page() const { return page_no_; }

 private:
  void hover();  // the hover part
  int count() const;
  int pages_ = 1;
  int page_no_ = 1;
  int hovered_ = -2;  // the entry under the cursor last tick (-1 none; -2 unknown)
};

// the character info window on / off.
void toggle_character_info(UiRoot& root);
// (0): fills the album page again when the sub UI
// holds the album.
void refresh_album(UiRoot& root);

void register_album_panels();

}  // namespace fc::ui
