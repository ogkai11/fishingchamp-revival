// The cash-shop windows of cashShop.mpd, the item-use feedback frames of GameInUI.mpd, the
// rename window of GameInUIPopUp.mpd and the Kinyo/Sena unlock frame of CharCreate.mpd (phase
// LUI, the client UI of L5), ported from FL_2DUI\ShopPannel and FL_2DUI\GameInControl:
//
//   FlCCashShopMenu        0x2082701  cash (1), ping (2), exit (3), avatar radios (6..9)
//                                     (OnInit, OnShow, draw
//                                     CashRefreshReply)
//   FlCCashShop_Frame      0x2082702  tabs 1..4, 8 offers per page, pages 0x21/0x22, info radios
//                                     0x23..0x30, buy radios 0x31..0x38 (OnShow
//                                     events, draw, texts)
//   FlCCashShopItemInfo    0x2082705  the offer's description (OK 2 closes)
//   FlCCashShopItemBuy     0x2082706  the buy dialog: item, period, price, cash, rest; buy (8),
//                                     close (9), charge (0x10), next offer column (0x11)
//                                     (OnShow, events, texts
//                                     icon, columns, buy)
//   FLCLuckyBoxFrame 0x2082158 the opening gauge (OnShow, tick)
//   FlCChangeNameFrame 0x2083802 the rename window OnShow, tick
//   FLCBuffCookingFrame 0x2082144 the four stat-food bars
//   FLCSpecialItemFrame 0x2082153 the ExpPower / PingPower / Shoestring icons
//   FlCCharKinyoFrame 0x2082604 the create screen's unlock purchase (OnInit
//                                     OnShow, events)
#pragma once

#include <array>
#include <cstdint>

#include "fl_2dui/panels/panel.h"

namespace fc::ui::lui {

inline constexpr std::uint32_t kTagCashMenu = 0x2082701;
inline constexpr std::uint32_t kTagCashFrame = 0x2082702;
inline constexpr std::uint32_t kTagCashInfo = 0x2082705;
inline constexpr std::uint32_t kTagCashBuy = 0x2082706;
inline constexpr std::uint32_t kTagLuckyBox = 0x2082158;
inline constexpr std::uint32_t kTagChangeName = 0x2083802;
inline constexpr std::uint32_t kTagBuffCooking = 0x2082144;
inline constexpr std::uint32_t kTagSpecialItems = 0x2082153;
inline constexpr std::uint32_t kTagKinyo = 0x2082604;
inline constexpr int kCashPageItems = 8;
// the price the Kinyo frame prints (0x1E14).
inline constexpr int kKinyoPrice = 0x1E14;

class CashMenuPanel : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
  void on_show() override;
  void tick(float dt) override;  // (texts every frame)
  bool handle(Control& src, std::uint32_t event) override;
};

class CashFramePanel : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
  void draw(UiRenderer& r, int ox, int oy) override;
  int tab() const { return tab_; }
  int page_no() const { return page_; }
  int count() const { return count_; }
  int chosen() const { return chosen_; }
  static CashFramePanel* active();

 private:
  void select_tab(int tab);
  void set_texts();
  int tab_ = 0;
  int page_ = 0;
  int count_ = 0;
  int chosen_ = 0;   // (row of the info / buy popups)
};

class CashInfoPanel : public Panel {
 public:
  using Panel::Panel;
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
  void draw(UiRenderer& r, int ox, int oy) override;
};

class CashBuyPanel : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
  void draw(UiRenderer& r, int ox, int oy) override;
  std::int32_t key() const { return key_; }
  int column() const { return column_; }

 private:
  void set_texts();
  int tab_ = 0, row_ = 0;
  std::int32_t key_ = 0;
  int column_ = 0;
  int max_column_ = 0;
};

class LuckyBoxPanel : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
  void on_show() override;
  void tick(float dt) override;
  int steps() const { return steps_; }

 private:
  Control* gift_ = nullptr;     // (id 2)
  ProgressBar* bar_ = nullptr;  // (id 1)
  Point gift_pos_;
  bool pos_saved_ = false;
  float step_t_ = 0, frame_t_ = 0;  // (0.1 s each)
  float gift_x_ = 0;
  int steps_ = 0;
  int frame_ = 0;
  bool finished_ = false;
};

class ChangeNamePanel : public Panel {
 public:
  using Panel::Panel;
  void on_show() override;
  void tick(float dt) override;
  bool handle(Control& src, std::uint32_t event) override;

 private:
  std::size_t last_len_ = 0;
  int shown_status_ = -1;
};

class BuffCookingPanel : public Panel {
 public:
  using Panel::Panel;
  void tick(float dt) override;
};

class SpecialItemPanel : public Panel {
 public:
  using Panel::Panel;
  void draw(UiRenderer& r, int ox, int oy) override;
};

class KinyoPanel : public Panel {
 public:
  using Panel::Panel;
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
};

void register_cash_panels();

}  // namespace fc::ui::lui
