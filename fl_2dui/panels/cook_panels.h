// The bait-collection and cooking windows of GameInUI.mpd (phase LUI, the client UI of L3) and
// the shared confirmation box follow-ups LUI adds:
//
//   FLCBaitCollectionFrame 0x2012142 the collecting gauge (ctor, OnInit
//                                       OnShow, tick): bar 1, worm 2, text 3
//   FLCCookingFrame 0x2082143 the cooking gauge (OnInit, start
//                                       update): lamp 1, text 2, bar 3, pot 4
//   FLCTemporaryInven_Frame 0x2082104 the reward pop-up (OnInit, events):
//                                       item frame 1, take 2, discard 3
//   FlCErrMsgBoxTwo_Common   0x2089100  G5UI's ShopConfirmBox plus the OK follow-ups of
//                                       for text 0xC7 (StartCookingReq) and
//                                       0xDE (CashItemBuyReq)
//
// What the frames show and send comes from L3's ported client code through lui::LuiBridge.
#pragma once

#include <cstdint>

#include "engine/core/msvc_rand.h"
#include "fl_2dui/panels/panel.h"
#include "fl_2dui/panels/shop_panels.h"

namespace fc::ui::lui {

inline constexpr std::uint32_t kTagBaitFrame = 0x2012142;
inline constexpr std::uint32_t kTagCookFrame = 0x2082143;
inline constexpr std::uint32_t kTagTempInven = 0x2082104;
inline constexpr int kTextStartCooking = 0xC7;  // GAMEIN "Start cooking?"
inline constexpr int kTextBuyCash = 0xDE;       // GAMEIN "Would you like to purchase ..."

class BaitCollectionPanel : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
  void on_show() override;
  void tick(float dt) override;
  int value() const { return value_; }

 private:
  ProgressBar* bar_ = nullptr;  // (id 1)
  Control* worm_ = nullptr;     // (id 2)
  Point worm_pos_;
  float blink_ = 0;
  int value_ = 0;
};

class CookingPanel : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
  void on_show() override;   // (the UI part)
  void tick(float dt) override;  // (the UI part; the gauge lives in the glue)
  int value() const { return value_; }

 private:
  Control* lamp_ = nullptr;     // (id 1)
  Control* text_ = nullptr;     // (id 2)
  ProgressBar* bar_ = nullptr;  // (id 3)
  Control* pot_ = nullptr;      // (id 4)
  Point text_pos_, pot_pos_;    // (the first OnShow's positions)
  bool pos_saved_ = false;
  int value_ = 0;
  int frame_ = 0;
};

class TempInvenPanel : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
  bool handle(Control& src, std::uint32_t event) override;
  void draw(UiRenderer& r, int ox, int oy) override;
  Point show_pos() const { return show_pos_; }

 private:
  void next_position();
  Point show_pos_{0x44, 0x95};  // (68, 149)
  MsvcRand rng_{1};             // stands in for srand(time(NULL)) + rand() (A-LUI-05)
};

class LuiConfirmBox : public items::ShopConfirmBox {
 public:
  using items::ShopConfirmBox::ShopConfirmBox;
  bool handle(Control& src, std::uint32_t event) override;
};

// The cash buy waiting for the 0xDE box (FlCCashShopItemBuy key, column).
void set_pending_cash_buy(std::int32_t key, int column);

void register_cook_panels();

}  // namespace fc::ui::lui
