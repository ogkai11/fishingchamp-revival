// FIX3: the Fish viewer and what a click on its entries opens (GameInUI.mpd):
//
//   FlCRecentFishPannel 0x2082102  the "Fish viewer" (bottom right while seated; TakeChairReply
//       shows it at (0x39A, 0x221)). ctor, OnInit (5 up, 6 down, MFrame
//       cells 7 / 8 / 9), OnShow (scroll, cells
//       enabled), draw, events.
//       The cells show the session's catch list (fl_network/handlers/catch_list.h) newest first:
//       cell i (0..2) = entry scroll - i + count (1-based); each entry's picture is the FISH
//       image (64 x 32) of the fish NOW in the entry's keep-net slot, and the
//       entry whose slot is the picked keep-net item gets the
//       FishBG highlight under it and becomes the info picture.
//       5 (up) shows older entries while one is below the window (scroll - 3 + count >= 1:
//       scroll - 1), 6 (down) newer ones (scroll < 0: scroll + 1). Clicking a cell: an entry ->
//       the picked item = {fish, 1} in keep-net slot, the fish info record
//       FlCFishInfoPannel shown and moved to; no entry
//       -> pick and record cleared, the info panel hidden.
//   FlCFishInfoPannel 0x2082109 the fish card: ctor, OnInit (edit boxes 1
//       picture box, 3 name, 4 length, 5 place, 6 date; buttons 2 X, 7 album, 8 cook), draw
//       events, tick (the fish manual while the mouse is held on the
//       picture).
//   FlCFishMenuPannel 0x2082126  the fish manual (FISHMENU.TXT row of the picked fish): OnInit
//       (edit boxes 1..5), OnShow (texts emptied), draw.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "fl_2dui/panels/panel.h"

namespace fc::ui {

class EditBox;

namespace fishview {

inline constexpr std::uint32_t kTagRecentFish = 0x2082102;
inline constexpr std::uint32_t kTagFishInfo = 0x2082109;
inline constexpr std::uint32_t kTagFishMenu = 0x2082126;
inline constexpr int kInfoX = 0x2F3, kInfoY = 0x205;  // case 0x2082109, b = 2
inline constexpr int kMenuDy = -0x81;                 // case 0x2082126
inline constexpr int kTextAlbumKnown = 0x3EA;         // box text "[%s]%s ... %0.2fCm"
inline constexpr int kTextStartCooking = 0xC7;        // GAMEIN "Start cooking?"
inline constexpr int kTextUnprocessed = 0x1C;         // GAMEIN "Item has not been processed."
inline constexpr std::uint32_t kPlaceNoAlbum = 10;    // place 10 hides the album button

// What the fish card reads and does outside the item manager (fl_main implements it).
class FishViewerHost {
 public:
  virtual ~FishViewerHost() = default;
  static FishViewerHost* get();
  static void set(FishViewerHost* h);

  virtual bool avatar_seated() const = 0;
  virtual bool avatar_cook_area() const = 0;
  virtual bool avatar_flag_144() const = 0;
  virtual bool cook_pending() const = 0;       // (FLApp)
  // (catalog_no - 1) * 0x50: registered, the registered length.
  virtual bool catalog_registered(int catalog_no) const = 0;
  virtual float catalog_length(int catalog_no) const = 0;
  virtual void register_catalog(int keep_net_slot) = 0;  // (CatalogUpdateReq)
  virtual void system_text(int gamein_id) = 0;
};

class RecentFishPanel final : public Panel {
 public:
  RecentFishPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  void on_show() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;
  // The M library reports a mouse press on any control to its panel's handler; the port's MFrame
  // is a plain image, so the panel takes the presses on its cells itself (A-FIX3-04).
  bool interactive() const override { return true; }
  bool hit_children_first() const override { return true; }
  void on_lbutton_down(Point pt) override;

  int scroll() const { return scroll_; }
  // The catch-list index (0-based) cell `cell` shows, -1 = none.
  int entry_of_cell(int cell) const;
  int clicks() const { return clicks_; }
  // What the last draw showed per cell: the keep-net fish whose picture was drawn (-1 none) and
  // whether the FishBG highlight was under it (probes, shots).
  const std::array<int, 3>& drawn_fish() const { return drawn_fish_; }
  const std::array<bool, 3>& drawn_highlight() const { return drawn_highlight_; }
  int draws() const { return draws_; }

 private:
  Control* up_ = nullptr;                // (5)
  Control* down_ = nullptr;              // (6)
  std::array<Control*, 3> cells_{};
  int scroll_ = 0;
  int clicks_ = 0;
  std::array<int, 3> drawn_fish_{-1, -1, -1};
  std::array<bool, 3> drawn_highlight_{};
  int draws_ = 0;
};

class FishInfoPanel final : public Panel {
 public:
  FishInfoPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;
  void tick(float dt) override;

  std::string text(int id) const;  // probes: the edit box texts (3 name, 4 length, 5 place, 6 date)
  bool album_button_shown() const;
  bool cook_button_shown() const;

 private:
  Control* picture_ = nullptr;   // (1)
  Control* close_ = nullptr;     // (2)
  Control* album_ = nullptr;     // (7)
  Control* cook_ = nullptr;      // (8)
  EditBox* name_ = nullptr;      // (3)
  EditBox* length_ = nullptr;    // (4)
  EditBox* place_ = nullptr;     // (5)
  EditBox* date_ = nullptr;      // (6)
};

class FishMenuPanel final : public Panel {
 public:
  FishMenuPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  void on_show() override;
  void draw(UiRenderer& r, int ox, int oy) override;

 private:
  std::array<EditBox*, 5> edits_{};  // (1..5)
};

// on TXTDATA:MapName[index]; nullopt at or past the count
// the original returns NULL and "%s" prints "(null)".
std::optional<std::string> map_name(std::uint32_t index);

// case 0x3EA (the message box text of "already in the album"):
// "[%s]%s\r\n %s%0.2fCm\r\n %s%0.2fCm" with the card fish's name, STRINGDATA 0x58, 0x59, the
// album's registered length (4), STRINGDATA 0x5A and the card's length.
std::string album_known_text(const UiRoot& ui);

// The UI messages for the two cards (GameInControl calls it): true when handled.
bool fish_viewer_message(Control& page_root, std::uint32_t msg, int a, int b);

}  // namespace fishview

void register_fish_viewer_panels();

}  // namespace fc::ui
