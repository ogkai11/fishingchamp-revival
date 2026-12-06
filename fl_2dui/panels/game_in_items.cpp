#include "fl_2dui/panels/game_in_items.h"

#include <format>

#include "fl_2dui/panels/common_panels.h"
#include "fl_2dui/panels/cook_panels.h"  // LUI
#include "fl_2dui/panels/lui_panels.h"  // LUI
#include "fl_2dui/panels/inventory_panels.h"
#include "fl_2dui/panels/item_ui.h"
#include "fl_2dui/panels/shop_panels.h"
#include "fl_2dui/ui_root.h"

namespace fc::ui::items {

namespace {

GameInItemsUi* g_active = nullptr;

constexpr std::uint32_t kTagMainPanelTop = 0x2082125;     // FlCMainPannel
constexpr std::uint32_t kTagMainPanelBottom = 0x2082110;  // FlCMainPannelBottom
constexpr std::uint32_t kTagShopBg = 0x2080004;           // FlCShopBackImage (ShopBG.mpd)
constexpr std::uint32_t kGameSystemMenu = 0x2089902;

// Show positions ((&pos) then (class)).
constexpr Point kPosInventory{0xEA, 0x106};      // initial value
constexpr Point kPosFishNet{0x270, 0xCC};
constexpr Point kPosMainTop{0x2B0, 0};
constexpr Point kPosMainBottom{0, 0x2CF};        // case 0x2082110
constexpr Point kPosShopMenu{0, 0};
constexpr Point kPosBuyList{0x172, 0x95};
constexpr Point kPosBuySell{0x207, 0xAE};
constexpr Point kPosBuyInfo{0x17D, 0xCF};
constexpr Point kPosCashFrame{0x20B, 0xAE};

std::uint32_t page_tag(int page) {
  switch (page) {
    case 1: return kTagInventory;
    case 2: return kTagPreparePage;
    case 4: return kTagConsumablePage;
    default: return 0;
  }
}

Panel* find_panel(Page* page, std::uint32_t tag) {
  if (!page || !page->root()) return nullptr;
  return frame_root::find(*page->root(), tag);
}

// FlCMainPannelBottom fallback (the HUD lane owns this panel; it must call the same functions):
// cases 5 (ping shop), 6 (cash shop), 0x15 inventory
class HudItemButtonsPanel : public Panel {
 public:
  using Panel::Panel;
  bool handle(Control& src, std::uint32_t event) override {
    if (event != kEventClick) return false;
    UiRoot* root = ui();
    GameInItemsUi* g = GameInItemsUi::active();
    if (!root || !g) return false;
    std::string err;
    switch (src.control_id()) {
      case 5:
        if (!g->open_shop(1, err)) root->logf("Shop: " + err);
        return true;
      case 6:
        if (!g->open_shop(2, err)) root->logf("Cash shop: " + err);
        return true;
      case 0x15:
        show_inventory_page(*root, 1);
        return true;
      case 0x16: {
        Panel* net = find_panel(g->gamein(), kTagFishNet);
        root->broadcast(kTagFishNet, net && net->visible() ? 1 : 2, 0, 0);
        return true;
      }
      default: return false;
    }
  }
};

}  // namespace

// ---------------------------------------------------------------- page switch

void show_inventory_page(UiRoot& root, int page) {
  ItemUi* u = ItemUi::get();
  const int cur = u ? u->inventory_page : 1;
  if (cur == page) {
    // (the main game's "inventory open" flag) is the page's visibility here.
    GameInItemsUi* g = GameInItemsUi::active();
    Panel* p = g ? find_panel(g->gamein(), page_tag(page)) : nullptr;
    root.broadcast(page_tag(page), p && p->visible() ? 1 : 2, 0, 0);
    return;
  }
  root.broadcast(page_tag(cur), 1, 0, 0);
  root.broadcast(page_tag(page), 2, 0, 0);
  if (u) u->inventory_page = page;
}

// ---------------------------------------------------------------- GameInItemsUi

GameInItemsUi::GameInItemsUi(UiRoot& root) : root_(root) { g_active = this; }
GameInItemsUi::~GameInItemsUi() {
  if (g_active == this) g_active = nullptr;
}
GameInItemsUi* GameInItemsUi::active() { return g_active; }

Panel* GameInItemsUi::show_in(Page* page, std::uint32_t tag, Point pos) {
  if (!page || !page->root()) return nullptr;
  return frame_root::show_at(*page->root(), tag, pos);
}

Panel* GameInItemsUi::hide_in(Page* page, std::uint32_t tag) {
  if (!page || !page->root()) return nullptr;
  return frame_root::hide(*page->root(), tag);
}

bool GameInItemsUi::message(std::uint32_t msg, int a, int b, int c) {
  (void)b;
  (void)c;
  // 0xFF hides every frame of GameInUI, 0xFD those of the shop page
  if (msg == 0 && (a == 0xFF || a == 0xFD)) {
    Page* p = a == 0xFF ? gamein_ : shop_;
    if (p && p->root()) frame_root::hide_all(*p->root());
    return true;
  }
  switch (msg) {
    case kTagInventory:
    case kTagPreparePage:
    case kTagConsumablePage: {
      if (a == 1) {
        hide_in(gamein_, msg);
        root_.broadcast(kTagItemBalloon, 1, 0, 0);
        return true;
      }
      if (a != 2) return a == 5;  // 5: scroll range, kept by the page itself
      // case 2: the other pages hidden, the page shown where the last one was
      // (follows the visible page).
      Point pos = kPosInventory;
      for (std::uint32_t t : {kTagInventory, kTagPreparePage, kTagConsumablePage}) {
        if (t == msg) continue;
        if (Panel* p = find_panel(gamein_, t); p && p->visible()) {
          pos = p->screen_pos();
          hide_in(gamein_, t);
        }
      }
      if (ItemUi* u = ItemUi::get()) u->inventory_page = msg == kTagInventory ? 1 : msg == kTagPreparePage ? 2 : 4;
      show_in(gamein_, msg, pos);
      return true;
    }
    case lui::kTagTempInven:  // LUI: case 0x2082104 (shown at the panel's)
      if (a == 1) {
        hide_in(gamein_, msg);
      } else if (a == 2) {
        auto* t = dynamic_cast<lui::TempInvenPanel*>(find_panel(gamein_, msg));
        if (t) show_in(gamein_, msg, t->show_pos());
      }
      return true;
    case kTagFishNet:
      if (a == 1) hide_in(gamein_, msg);
      else if (a == 2) show_in(gamein_, msg, kPosFishNet);
      return true;
    case kTagItemBalloon:
    case kTagCashBalloon:
      // hides both balloons before every show, so each show re-positions.
      hide_in(gamein_, msg);
      if (a == 2) {
        if (ItemUi* u = ItemUi::get()) show_in(gamein_, msg, Point{u->balloon_x, u->balloon_y});
      }
      return true;
    case kTagMainPanelTop:
      if (a == 1) hide_in(gamein_, msg);
      else if (a == 2) show_in(gamein_, msg, kPosMainTop);
      return true;
    case kTagMainPanelBottom:
      if (a == 1) hide_in(gamein_, msg);
      else if (a == 2) show_in(gamein_, msg, kPosMainBottom);
      return true;
    // ---- shop page
    case kTagShopMenu:
    case kTagBuyList:
    case kTagBuyShop:
    case kTagSellShop:
    case kTagBuyItemInfo:
    case kTagCashMenu:
    case kTagCashFrame:
    case 0x2082705:  // LUI: FlCCashShopItemInfo (0x17D, 0xCF)
    case 0x2082706: {  // LUI: FlCCashShopItemBuy (same position)
      if (a == 1) {
        hide_in(shop_, msg);
        return true;
      }
      if (a != 2) return true;
      const Point pos = msg == kTagShopMenu || msg == kTagCashMenu ? kPosShopMenu
                        : msg == kTagBuyList                       ? kPosBuyList
                        : msg == kTagBuyItemInfo || msg == 0x2082705 || msg == 0x2082706 ? kPosBuyInfo
                        : msg == kTagCashFrame                     ? kPosCashFrame
                                                                   : kPosBuySell;
      show_in(shop_, msg, pos);
      return true;
    }
    // ---- common.mpd buy boxes (FLCommonControl only logs them in U1)
    case kTagDirectBuy:
    case kTagDirectBait: {
      Page* common = root_.common().page();
      if (!common || !common->root()) return true;
      if (a == 1) frame_root::hide(*common->root(), msg);
      else if (a == 2) frame_root::show_aligned(*common->root(), msg, 0, root_.screen());
      return true;
    }
    default: return false;
  }
}

// (kind 1) / (kind 2) + FLGameInControl.
bool GameInItemsUi::open_shop(int kind, std::string& error) {
  if (kind != 1 && kind != 2) {
    error = "shop kind must be 1 (NPC shop) or 2 (cash shop)";
    return false;
  }
  ItemUi* u = ItemUi::get();
  if (u && !u->hand().empty()) {
    error = "the hand holds an item";
    return false;
  }
  if (shop_kind_ == kind && shop_) {
    if (kind == 1) {  // already in the shop: back to the buy tab (first branch)
      root_.broadcast(kTagSellShop, 1, 0, 0);
      root_.broadcast(kGameSystemMenu, 1, 0, 0);
      root_.broadcast(kTagBuyShop, 2, 0, 0);
      root_.broadcast(kTagBuyList, 2, 0, 0);
    }
    return true;
  }
  if (shop_) close_shop();
  // the open inventory page closes first.
  if (u) root_.broadcast(page_tag(u->inventory_page), 1, 0, 0);
  root_.broadcast(0, 0xFE, 0, 0);
  root_.broadcast(0, 0xFF, 0, 0);
  root_.broadcast(kGameSystemMenu, 1, 0, 0);
  // Shop.mpd / CashShop.mpd into page slot 1, then ShopBG behind it.
  const char* file = kind == 1 ? "Shop.mpd" : "CashShop.mpd";
  Page* page = root_.load_page(file, 1, error);
  if (!page) {
    root_.logf(std::format("{} Load Fail!! ({})", file, error));
    return false;
  }
  if (Control* r = page->root()) {
    frame_root::init_all(*r);
    frame_root::hide_all(*r);
  }
  root_.logf(std::format("{} Load Success", file));
  shop_ = page;
  shop_kind_ = kind;
  std::string bg_err;
  if (root_.bg().load(kTagShopBg, bg_err)) root_.bg().message(kTagShopBg, 2, 0, 0);
  else root_.logf("ShopBG: " + bg_err);
  if (kind == 1) {
    root_.broadcast(kTagSellShop, 1, 0, 0);
    root_.broadcast(kTagBuyShop, 2, 0, 0);
    root_.broadcast(kTagBuyList, 2, 0, 0);
    root_.broadcast(kTagShopMenu, 2, 0, 0);
  } else {
    root_.broadcast(kTagCashFrame, 2, 0, 0);
    root_.broadcast(kTagCashMenu, 2, 0, 0);
  }
  return true;
}

// The shop menu's exit (case 5 sets; the main game proc then releases the
// shop page and the background and returns to the zone view).
void GameInItemsUi::close_shop() {
  if (!shop_) return;
  if (ItemUi* u = ItemUi::get()) u->clear_sell_list();
  root_.release_page(1);
  shop_ = nullptr;
  shop_kind_ = 0;
  root_.bg().release();
  root_.logf("Shop closed");
  root_.broadcast(kTagMainPanelTop, 2, 0, 0);
  root_.broadcast(kTagMainPanelBottom, 2, 0, 0);
}

void GameInItemsUi::update(float) {
  if (close_requested_) {
    close_requested_ = false;
    close_shop();
  }
}

// The hand item (7, 0) follows the cursor (ItemBG + the bag icon, centred).
void GameInItemsUi::render_hand(UiRenderer& r) {
  ItemUi* u = ItemUi::get();
  if (!u) return;
  const ItemView h = u->hand();
  if (h.empty()) return;
  const Point cur = root_.cursor();
  if (const render::Texture* t = u->bag_icon(h.key); t && t->valid()) r.draw(*t, cur.x - 16, cur.y - 16);
}

// ---------------------------------------------------------------- GameInItemsControl

// (the item-relevant part): GameInUI.mpd into slot 3, every frame hidden and
// initialised, the main bars shown.
bool GameInItemsControl::init(std::string& error) {
  gamein_ = root_.load_page("GameInUI.mpd", 3, error);
  if (!gamein_) {
    root_.logf("GameInUI.mpd Load Fail!! (" + error + ")");
    return false;
  }
  if (Control* r = gamein_->root()) {
    frame_root::hide_all(*r);
    frame_root::init_all(*r);
  }
  items_.set_pages(gamein_, nullptr);
  root_.broadcast(0x2089901, 1, 0, 0);
  root_.broadcast(kTagMainPanelTop, 2, 0, 0);
  root_.broadcast(kTagMainPanelBottom, 2, 0, 0);
  root_.logf("GameInUI.mpd Load OK!");
  return true;
}

void GameInItemsControl::release() {
  items_.close_shop();
  root_.release_page(3);
  gamein_ = nullptr;
  items_.set_pages(nullptr, nullptr);
}

void GameInItemsControl::update(float dt) {
  items_.update(dt);
  UiManager::update(dt);
}

void GameInItemsControl::render(UiRenderer& r) {
  UiManager::render(r);
  items_.render_hand(r);
}

bool GameInItemsControl::input(const UiInput& in) {
  if (Page* s = items_.shop(); s && dispatch(s, in)) return true;
  return dispatch(gamein_, in);
}

bool GameInItemsControl::message(std::uint32_t msg, int a, int b, int c) { return items_.message(msg, a, b, c); }

std::vector<Page*> GameInItemsControl::pages() const { return {gamein_, items_.shop()}; }

// ---------------------------------------------------------------- registration

void register_item_panels() {
  register_builtin_panels();  // U1 first: the shop's confirmation box replaces its 0x2089100
  register_inventory_panels();
  register_shop_panels();
  register_panel(kTagMainPanelBottom, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<HudItemButtonsPanel>(p, n);
  });
  lui::register_lui_panels();  // LUI: quest / cooking / cash windows (replace the cash-shop stub)
}

}  // namespace fc::ui::items
