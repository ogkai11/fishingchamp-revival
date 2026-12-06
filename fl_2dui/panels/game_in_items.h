// The item / shop part of FLGameInControl (FL_2DUI\FLGameInControl.cpp
// phase G5UI) and the in-game manager that hosts it until the HUD lane's FLGameInControl does.
//
//   Init GameInUI.mpd into page slot 3, hide all, init all, show the HUD frames
//   (1) Shop.mpd / (2) CashShop.mpd into page slot 1 + ShopBG (0x2080004)
//   Release (slot 3 / slot 1)
//   Message (shop frames), (GameInUI frames); 0xFF / 0xFD hide
//            every frame of GameInUI / the shop page
//
// GameInItemsUi holds the item and shop cases so another FLGameInControl can forward to it:
//   message(msg, a, b, c)  the show (2) / hide (1) / extra cases with the original positions
//   open_shop(kind) (1 = NPC shop) / (2 = cash shop, stub)
//   close_shop() the shop menu's exit
//   show_inventory_page(n) (toggle / switch of the 3 bag pages)
//   render_hand(r)         the hand item (7, 0) at the cursor
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "fl_2dui/managers/managers.h"

namespace fc::ui {
class UiRoot;
}

namespace fc::ui::items {

// page 1 / 2 / 4. The same page again toggles it; another page hides the current
// one and shows the new one.
void show_inventory_page(UiRoot& root, int page);

class GameInItemsUi {
 public:
  explicit GameInItemsUi(UiRoot& root);
  ~GameInItemsUi();
  GameInItemsUi(const GameInItemsUi&) = delete;
  GameInItemsUi& operator=(const GameInItemsUi&) = delete;
  // The live instance (the original reaches FLGameInControl through).
  static GameInItemsUi* active();
  UiRoot& root() { return root_; }

  // Page slots: GameInUI (3) and the shop page (1); either may be null.
  void set_pages(Page* gamein, Page* shop) {
    gamein_ = gamein;
    shop_ = shop;
  }
  Page* gamein() const { return gamein_; }
  Page* shop() const { return shop_; }
  int shop_kind() const { return shop_kind_; }  // 0 none, 1 NPC shop, 2 cash shop

  // True when the message was one of the item / shop frames.
  bool message(std::uint32_t msg, int a, int b, int c);
  bool open_shop(int kind, std::string& error);
  void close_shop();
  // The exit buttons only raise the request; update() closes the shop outside the
  // shop page's own event handling. The hosting manager calls update() every frame.
  void request_close_shop() { close_requested_ = true; }
  void update(float dt);
  void render_hand(UiRenderer& r);

 private:
  Panel* show_in(Page* page, std::uint32_t tag, Point pos);
  Panel* hide_in(Page* page, std::uint32_t tag);

  UiRoot& root_;
  Page* gamein_ = nullptr;
  Page* shop_ = nullptr;
  int shop_kind_ = 0;
  bool close_requested_ = false;
};

// The in-game UI manager this lane uses for state 7 (a stand-in for the HUD lane's
// FLGameInControl): GameInUI.mpd with the main bars, the inventory, keep-net, tooltip, and the
// shop pages on demand.
class GameInItemsControl : public UiManager {
 public:
  explicit GameInItemsControl(UiRoot& root) : UiManager(root), items_(root) {}
  const char* name() const override { return "GameIn"; }
  bool init(std::string& error) override;
  void release() override;
  void render(UiRenderer& r) override;
  void update(float dt) override;
  bool input(const UiInput& in) override;
  bool message(std::uint32_t msg, int a, int b, int c) override;
  std::vector<Page*> pages() const override;
  GameInItemsUi& items() { return items_; }

 private:
  GameInItemsUi items_;
  Page* gamein_ = nullptr;
};

// Registers every G5UI panel class (inventory, keep-net, tooltip, shop, cash-shop stub, the buy
// popups and the sell confirmation box of common.mpd, the HUD buttons fallback). Call once
// BEFORE UiRoot::create (common.mpd is built there); it registers U1's built-ins first so the
// confirmation box override survives.
void register_item_panels();

}  // namespace fc::ui::items
