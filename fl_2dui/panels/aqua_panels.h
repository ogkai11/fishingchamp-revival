// The aquarium panels (FL_2DUI\Aquarium\FLCAqua_*.cpp, phase L1c) of AquaSelect.mpd,
// AquaMain.mpd, AquaShop.mpd, AquaExhibit.mpd and the aquarium system menu of common.mpd.
//
// Every class keeps the original's split: OnInit caches the children by ControlID, the
// draw writes the live values into the children before the base draw, the
// handler switches on the ControlID of the clicked child. Class tags,
// factories and the overridden virtuals (SH/a5/classes_exe.json):
//
//   class                       tag        OnInit    draw      handler
//   FLCAqua_Select_State 0x2083000 - fish data
//   FLCAqua_Select_FishingNet 0x2083001 keep-net
//   FLCAqua_Select_FNListSel 0x2073001 - (rows, click)
//   FLCAqua_Select_AquaFish 0x2083002 aquarium grid + buttons
//   FLCAqua_Select_Top 0x2083003 - notice (not shown)
//   FLCAqua_Select_Condition 0x2083004 - aquarium title
//   FLCAqua_Select_AquaList 0x2083005 - - my aquariums
//   FLCAqua_Select_AquaListSel 0x2073005 - (rows, click)
//   FLCAqua_Select_AquaCheck 0x2083006 aquarium ticks
//   FLCAqua_Main_Top 0x2083010
//   FLCAqua_Main_Lower 0x2083011 tank view bar
//   FLCAqua_Main_ConditionAqua 0x2083012
//   FLCAqua_Main_ConditionFish 0x2083013
//   FLCAqua_Main_Functional 0x2083014 size axes, address
//   FLCAqua_Main_Feed 0x2083015 feeding
//   FLCAqua_Shop_Box1 0x2083050 my aquariums (boxes)
//   FLCAqua_Shop_Purse 0x2083052
//   FLCAqua_Shop_State 0x2083053 - preview texts
//   FLCAqua_Shop_Buy 0x2083054 buy machine
//   FLCAqua_Shop_Upgrade 0x2083055 upgrade machine
//   FLCAqua_Shop_Lower 0x2083056 exit / buy / sell
//   FLCAqua_Shop_Top 0x2083057
//   FLCAqua_Exhibit_Top 0x2083060 visit by name, exit
//   FLCAqua_FavoritesList 0x2083062
//   FLCAqua_LatestList 0x2083063
//   FLCAqua_UnityList 0x2083064
//   FLCAqua_WeekList 0x2083065
//   FlCAquaSystemMenu 0x2089903 (common.mpd)
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "fl_2dui/panels/panel.h"

namespace fc::ui {

class AquaControl;
class AquaGame;

// Helpers every aquarium panel uses.
class AquaPanel : public Panel {
 public:
  using Panel::Panel;
  AquaControl* ctl() const;  // the state UI
  AquaGame* game() const;

 protected:
  void set_text(Control* c, std::string_view cp949);
  void set_text_id(std::uint32_t id, std::string_view cp949);
  // A digit static ("1~0", 10 frames): frame = the digit (MStatic).
  static void set_digit(Control* c, int d);
  void box(int text, bool two = false);
};

// ---------------------------------------------------------------- AquaSelect.mpd

// An aquarium grid frame ("물고기프레임N", MFrame): a click on it is an event for the panel
// (queries the MFrame interface of the clicked control).
class AquaClickFrame final : public Static {
 public:
  using Static::Static;
  bool interactive() const override { return visible(); }
  void on_lbutton_down(Point) override { fire(kEventClick); }
};

class AquaSelectStatePanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;

 private:
  std::array<EditBox*, 5> edits_{};  // ids 1..5 (name, date, place, size, picture box)
};

class AquaNetListBox;

// The aquarium's MListBox subclasses draw their rows themselves the cell callbacks
// each cell left aligned at the column's x, vertically centred in the row,
// clipped to [x, the column's second field] inside the list (A-L1C-01: the oracle captures show
// the MColumnInfo fields as x / right edge, not U1's x / width / DT_ flags guess).
class AquaListBase : public ListBox {
 public:
  using ListBox::ListBox;

 protected:
  void draw_rows(UiRenderer& r, int ox, int oy, const std::vector<std::vector<std::wstring>>& rows,
                 std::uint32_t color);
};

class AquaSelectNetPanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;
  // the keep-net ticks (100 entries, one per keep-net fish in list order).
  std::array<int, 100> checks{};

 private:
  std::array<CheckButton*, 9> boxes_{};  // ids 0x301..0x309
  std::array<Control*, 4> digits_{};     // ids 1..4
  AquaNetListBox* list_ = nullptr;
  Control* sort_arrows_[2]{};
};

class AquaNetListBox final : public AquaListBase {
 public:
  using AquaListBase::AquaListBase;
  void draw(UiRenderer& r, int ox, int oy) override;
  void on_lbutton_down(Point pt) override;
  // The keep-net slot of list row `row` (row-th filled slot), -1 when none (walk).
  int slot_of_row(int row) const;
};

class AquaSelectFishPanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;
  int selected = -1;  // (the frame drawn with the FishBG highlight)

  // The buttons (observe, exit, shop, public room,
  // put the ticked fish in, all in, back to the net).
  void observe();
  void put_checked();
  void put_all();
  void to_net(bool all);

 private:
  std::array<Control*, 20> frames_{};    // frame ids "1".."20" (hex digits read as decimal)
  std::array<Control*, 4> digits_{};     // ids 0x21..0x24
  std::array<Control*, 7> buttons_{};    // ids 0x31..0x37
  EditBox* max_text_ = nullptr;          // id 0x30 "%dCm"
};

class AquaSelectCheckPanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;
  // 10 shows the "no light" frames over slots 11..20 and hides their
  // ticks, 20 the other way round.
  void set_capacity(int cap);

 private:
  std::array<CheckButton*, 20> checks_{};  // ids "41".."60" (hex digits read as decimal)
  std::array<Control*, 11> nolight_{};     // ids 0x90..0x9A
};

class AquaSelectConditionPanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;

 private:
  std::array<EditBox*, 7> edits_{};  // ids 1..7
};

class AquaListBox final : public AquaListBase {
 public:
  using AquaListBase::AquaListBase;
  void draw(UiRenderer& r, int ox, int oy) override;
  void on_lbutton_down(Point pt) override;
};

class AquaSelectListPanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  AquaListBox* list = nullptr;
};

class AquaNoticePanel final : public AquaPanel {  // Select_Top, Main_Top, Shop_Top
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
};

// ---------------------------------------------------------------- AquaMain.mpd

class AquaMainLowerPanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;
  int camera = 0;

 private:
  void camera_step(int d);
  Control* see_ = nullptr;        // id 1 (3 frames)
  EditBox* camera_text_ = nullptr;  // id 2
  bool feed_open_ = false;
};

class AquaMainFeedPanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;

 private:
  std::array<EditBox*, 6> edits_{};  // ids 1..6
};

class AquaMainFunctionalPanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;
  float size_x = 0, size_y = 0, size_z = 0;

 private:
  std::array<Control*, 4> buttons_{};  // ids 1..4
  std::array<EditBox*, 5> edits_{};    // ids 5..9
  std::array<Control*, 2> statics_{};  // ids 0x11, 0x12
};

class AquaMainConditionPanel final : public AquaPanel {  // ConditionAqua / ConditionFish
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;
};

// ---------------------------------------------------------------- AquaShop.mpd

class AquaShopBox1Panel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;
  int first = 1;  // (the left box shows my aquarium `first`, the right one first + 1)
};

class AquaShopPursePanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  void draw(UiRenderer& r, int ox, int oy) override;
};

class AquaShopStatePanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  int source = 0;  // 0 nothing, 100 the buy machine's item, n my aquarium n
};

class AquaShopBuyPanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;
  void buy();
  void pick(int theme);
  int item = 0;           // the theme slot picked (0 none)
};

class AquaShopUpgradePanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;
};

class AquaShopLowerPanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  bool handle(Control& src, std::uint32_t event) override;
};

// ---------------------------------------------------------------- AquaExhibit.mpd

class AquaRankListBox final : public AquaListBase {
 public:
  AquaRankListBox(Page& p, const assets::mpd::Node& n, int first, int count, bool image_col)
      : AquaListBase(p, n), first_(first), count_(count), image_col_(image_col) {}
  void draw(UiRenderer& r, int ox, int oy) override;
  void on_lbutton_down(Point pt) override;
  int first_, count_;
  bool image_col_;
  bool favourites = false;
};

class AquaExhibitPanel final : public AquaPanel {  // Exhibit_Top and the four list frames
 public:
  using AquaPanel::AquaPanel;
  void on_init() override;
  void draw(UiRenderer& r, int ox, int oy) override;
  bool handle(Control& src, std::uint32_t event) override;
};

class AquaSystemMenuPanel final : public AquaPanel {
 public:
  using AquaPanel::AquaPanel;
  bool handle(Control& src, std::uint32_t event) override;
};

// Registers every class above (before the pages load). Called by UiRoot::create.
void register_aqua_panels();

}  // namespace fc::ui
