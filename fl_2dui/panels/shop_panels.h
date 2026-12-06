// The NPC shop of Shop.mpd (+ ShopBG.mpd behind it), its popups in common.mpd and the cash-shop
// frame stub of cashShop.mpd (phase G5UI), ported from FL_2DUI\ShopPannel.
//
//   FlCShopMenu_Pannel        0x2082001  gold / cash, buy tab (3), sell tab (4), exit (5)
//                                        (handler; tabs)
//   FlCBuyList_Frame          0x2082002  the try-on list beside the avatar (texts cleared)
//   FlCBuyShop_Frame          0x2082003  categories, 8 items per page, buy buttons
//                                        OnInit, events, draw
//   FlCSellShop_Frame         0x2082004  fish / clothes / tackle / consumables, sell, sell all
//                                        OnShow, events, draw
//   FlCBuyShopItemInfo_Frame  0x2082005  the item info popup (OK closes)
//   FlCBuyShopDirectBuy 0x2089200 common.mpd: "buy?" (OnShow, events)
//   FlCBuyShopDirectBaitFRM 0x2089300 common.mpd: buy with a quantity (OnShow
//                                        events: 1..250)
//   FlCErrMsgBoxTwo_Common    0x2089100  common.mpd two-button box: the shop follow-ups of its
//                                        handler (text 0x11 sell list, 0x5E sell all fish)
//   FlCCashShopMenu           0x2082701  cashShop.mpd: gold texts, exit (3)   [stub, phase L5]
//   FlCCashShop_Frame         0x2082702  cashShop.mpd: the item grid           [stub, phase L5]
#pragma once

#include <array>
#include <cstdint>

#include "fl_2dui/panels/common_panels.h"
#include "fl_2dui/panels/item_ui.h"
#include "fl_2dui/panels/panel.h"

namespace fc::ui::items {

inline constexpr std::uint32_t kTagShopMenu = 0x2082001;
inline constexpr std::uint32_t kTagBuyList = 0x2082002;
inline constexpr std::uint32_t kTagBuyShop = 0x2082003;
inline constexpr std::uint32_t kTagSellShop = 0x2082004;
inline constexpr std::uint32_t kTagBuyItemInfo = 0x2082005;
inline constexpr std::uint32_t kTagCashMenu = 0x2082701;
inline constexpr std::uint32_t kTagCashFrame = 0x2082702;
inline constexpr std::uint32_t kTagDirectBuy = 0x2089200;
inline constexpr std::uint32_t kTagDirectBait = 0x2089300;
inline constexpr std::uint32_t kTagMsgBoxTwo = 0x2089100;
inline constexpr int kShopPageItems = 8;
inline constexpr int kBaitCategory = 10;  // category 10 asks for a quantity (0x2089300)

class ShopMenuPanel : public Panel {
 public:
  using Panel::Panel;
  void on_show() override;
  void tick(float dt) override;
  bool handle(Control& src, std::uint32_t event) override;
};

class BuyShopPanel : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
  bool handle(Control& src, std::uint32_t event) override;
  void draw(UiRenderer& r, int ox, int oy) override;
  int category() const { return category_; }
  int page_no() const { return page_; }
  int count() const { return count_; }
  // The item frame / text box of row-major position 0..7.
  static int position_of(std::uint32_t id, std::uint32_t first);  // (id/16)*10 + id%16 - first

 private:
  void select_tab(int tab);  // 1 clothes, 2 tackle, 0x99 consumables
  void select_category(int category);
  void set_texts();
  std::array<Control*, kShopPageItems> frames_{};   // ControlIDs 5..9, 16..18
  std::array<EditBox*, kShopPageItems> texts_{};    // 19..25, 32
  std::array<Control*, 13> sub_radios_{};          // 0x29..0x35 clothes, 0x36..0x41 tackle
  int category_ = 1;
  int page_ = 0;
  int count_ = 0;
};

class SellShopPanel : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
  void on_show() override;
  // The sell / sell-all replies refresh the window: the list is
  // rebuilt whenever the records behind it changed.
  void tick(float dt) override;
  bool handle(Control& src, std::uint32_t event) override;
  void draw(UiRenderer& r, int ox, int oy) override;
  int mode() const { return mode_; }

 private:
  void set_texts();
  std::array<Control*, kShopPageItems> frames_{};  // ControlIDs 7..9, 16..20
  std::array<EditBox*, kShopPageItems> texts_{};   // 21..25, 32..34
  int mode_ = 3;  // 1 clothes, 2 tackle, 3 fish, 4 consumables
  int page_ = 0;
  std::vector<SellEntry> list_;
};

// A panel whose edit boxes start empty (the file keeps designer placeholder texts).
class ClearedTextPanel : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
};

class BuyItemInfoPanel : public ClearedTextPanel {
 public:
  using ClearedTextPanel::ClearedTextPanel;
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
};

// 0x2089200 / 0x2089300: the buy confirmation (and quantity) boxes.
class BuyQuantityPanel : public Panel {
 public:
  using Panel::Panel;
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
};

// 0x2089100 with the shop follow-ups; every other text behaves as U1's box.
class ShopConfirmBox : public MsgBoxPanel {
 public:
  using MsgBoxPanel::MsgBoxPanel;
  bool handle(Control& src, std::uint32_t event) override;
};

class CashShopMenuPanel : public Panel {
 public:
  using Panel::Panel;
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
};

void register_shop_panels();

}  // namespace fc::ui::items
