// G5UI on the REAL install (label "assets"): the item / shop panels built from GameInUI.mpd,
// Shop.mpd and common.mpd (no device: logic only), driven with a fake item state, checking the
// requests they send (ItemMoveReq / ItemBuyReq / ItemSellReq / SellAllFishReq) and the texts.
#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/panels/game_in_items.h"
#include "fl_2dui/panels/inventory_panels.h"
#include "fl_2dui/panels/item_ui.h"
#include "fl_2dui/panels/shop_panels.h"
#include "fl_data/game_data.h"

using namespace fc::ui;
using namespace fc::ui::items;

namespace {

struct FakeState final : ItemState {
  std::vector<ItemView> bags[8];
  std::vector<FishView> net = std::vector<FishView>(50);
  int lvl = 1, chr = 0, map = 0;
  std::int64_t g = 1000;
  FakeState() {
    for (auto& b : bags) b.resize(50);
  }
  ItemView item(int c, int s) const override {
    if (c < 1 || c > 7 || s < 0 || s >= 50) return {};
    return bags[c][static_cast<std::size_t>(s)];
  }
  int capacity(int c) const override { return c == 3 ? 20 : c == 5 ? 14 : c == 6 ? 2 : c == 7 ? 50 : 24; }
  FishView fish(int s) const override { return s >= 0 && s < 50 ? net[static_cast<std::size_t>(s)] : FishView{}; }
  std::int64_t gold() const override { return g; }
  std::int64_t cash() const override { return 0; }
  int level() const override { return lvl; }
  int selected_char() const override { return chr; }
  int map_index() const override { return map; }
};

struct Sent {
  std::string what;
  int a = 0, b = 0, c = 0, d = 0;
};

struct FakeActions final : ItemActions {
  std::vector<Sent> sent;
  void move(int c1, int s1, int c2, int s2) override { sent.push_back({"move", c1, s1, c2, s2}); }
  void buy(std::int32_t key, int qty) override { sent.push_back({"buy", key, qty}); }
  void sell(int c, int s, std::int32_t uid, int qty) override { sent.push_back({"sell", c, s, uid, qty}); }
  void sell_all_fish() override { sent.push_back({"sellall"}); }
  void system_text(int id) override { sent.push_back({"text", id}); }
};

struct Fixture {
  fc::assets::Vfs vfs;
  fc::data::GameData data;
  FakeState state;
  FakeActions actions;
  std::unique_ptr<ItemUi> items;
  Fixture() {
    const auto game = fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir());
    std::string err;
    REQUIRE(vfs.mount(game.path, err));
    fc::data::LoadLog lg;
    REQUIRE(fc::data::load_game_data(vfs, data, lg));
    register_item_panels();
    items = std::make_unique<ItemUi>(&vfs, &data);
    items->bind(&state, &actions);
    ItemUi::set(items.get());
  }
  ~Fixture() { ItemUi::set(nullptr); }
  std::unique_ptr<Page> page(const char* file) {
    std::string err;
    auto p = Page::load(vfs, file, UiServices{}, err);
    INFO(err);
    REQUIRE(p);
    frame_root::init_all(*p->root());
    return p;
  }
};

ItemView item(std::int32_t key, int count = 1, int serial = 77) {
  ItemView v;
  v.key = key;
  v.count = static_cast<std::uint8_t>(count);
  v.serial = serial;
  return v;
}

}  // namespace

TEST_CASE("g5ui: digit groups like 0x4AB5D0", "[g5ui]") {
  CHECK(group_digits(0) == "0");
  CHECK(group_digits(999) == "999");
  CHECK(group_digits(1000) == "1,000");
  CHECK(group_digits(100000) == "100,000");
  CHECK(group_digits(1000000000) == "1,000,000,000");
}

TEST_CASE("g5ui: ControlID formulas of the bag pages", "[g5ui]") {
  CHECK(BagPagePanel::grid_index(3) == 0);
  CHECK(BagPagePanel::grid_index(9) == 6);
  CHECK(BagPagePanel::grid_index(16) == 7);
  CHECK(BagPagePanel::grid_index(24) == 15);
  CHECK(FishNetPanel::frame_index(8) == 0);
  CHECK(FishNetPanel::frame_index(16) == 2);
  CHECK(FishNetPanel::frame_index(39) == 19);
}

TEST_CASE("g5ui: inventory pages, pick and hand moves (0x4AA710, 0x4AAB10)", "[g5ui]") {
  Fixture fx;
  auto gamein = fx.page("GameInUI.mpd");
  auto* clothes = dynamic_cast<BagPagePanel*>(gamein->find_panel(kTagInventory));
  auto* tackle = dynamic_cast<BagPagePanel*>(gamein->find_panel(kTagPreparePage));
  REQUIRE(clothes);
  REQUIRE(tackle);
  REQUIRE(dynamic_cast<BagPagePanel*>(gamein->find_panel(kTagConsumablePage)));
  REQUIRE(dynamic_cast<FishNetPanel*>(gamein->find_panel(kTagFishNet)));
  REQUIRE(dynamic_cast<ItemInfoBalloon*>(gamein->find_panel(kTagItemBalloon)));
  // equipment slot ControlIDs: clothes 0x19,0x20..0x25 -> 1..7; tackle 0x19,0x20..0x24 -> 8..13
  CHECK(clothes->equip_slot_for(0x19) == 1);
  CHECK(clothes->equip_slot_for(0x25) == 7);
  CHECK(tackle->equip_slot_for(0x19) == 8);
  CHECK(tackle->equip_slot_for(0x24) == 13);
  REQUIRE(clothes->equip_slot_control(1));
  REQUIRE(clothes->bag_slot_control(0));

  fx.state.bags[1][0] = item(0x010132);  // Fur Hat (avatar 1, level 1, slot 1)
  // first press picks, the release on the same slot moves it into the hand (7, 0)
  clothes->bag_slot_control(0)->fire(kSlotClick);
  CHECK(fx.items->picked().present());
  CHECK(fx.actions.sent.empty());
  clothes->bag_slot_control(0)->fire(kSlotClick);
  REQUIRE(fx.actions.sent.size() == 1);
  CHECK(fx.actions.sent[0].what == "move");
  CHECK((fx.actions.sent[0].a == 7 && fx.actions.sent[0].b == 0 && fx.actions.sent[0].c == 1 && fx.actions.sent[0].d == 0));

  // the server put it in the hand: a press on equipment slot 1 sends (5, 1) <-> (7, 0)
  fx.state.bags[1][0] = {};
  fx.state.bags[7][0] = item(0x010132);
  fx.actions.sent.clear();
  clothes->equip_slot_control(2)->fire(kSlotClick);  // wrong slot: nothing
  CHECK(fx.actions.sent.empty());
  clothes->equip_slot_control(1)->fire(kSlotClick);
  REQUIRE(fx.actions.sent.size() == 1);
  CHECK((fx.actions.sent[0].a == 5 && fx.actions.sent[0].b == 1 && fx.actions.sent[0].c == 7 && fx.actions.sent[0].d == 0));

  // another character's item: GAMEIN 0x55 instead of a move
  fx.actions.sent.clear();
  fx.state.chr = 1;
  clothes->equip_slot_control(1)->fire(kSlotClick);
  REQUIRE(fx.actions.sent.size() == 1);
  CHECK((fx.actions.sent[0].what == "text" && fx.actions.sent[0].a == 0x55));
  fx.state.chr = 0;
  // a hand item into a bag slot: (1, 5) <-> (7, 0)
  fx.actions.sent.clear();
  clothes->bag_slot_control(5)->fire(kSlotClick);
  REQUIRE(fx.actions.sent.size() == 1);
  CHECK((fx.actions.sent[0].a == 1 && fx.actions.sent[0].b == 5 && fx.actions.sent[0].c == 7));

  // right press: a bag item straight to its equipment slot (key byte 2 = category)
  fx.state.bags[7][0] = {};
  fx.items->clear_picked();
  fx.state.bags[2][3] = item(0x080101);  // Basic Rod (category 8)
  fx.actions.sent.clear();
  tackle->bag_slot_control(3)->fire(kSlotUse);
  REQUIRE(fx.actions.sent.size() == 1);
  CHECK((fx.actions.sent[0].a == 2 && fx.actions.sent[0].b == 3 && fx.actions.sent[0].c == 5 && fx.actions.sent[0].d == 8));
  // right press on an equipped rod: to the first free place of the tackle bag
  fx.state.bags[5][8] = item(0x080101);
  fx.actions.sent.clear();
  tackle->equip_slot_control(8)->fire(kSlotUse);
  REQUIRE(fx.actions.sent.size() == 1);
  CHECK((fx.actions.sent[0].a == 5 && fx.actions.sent[0].b == 8 && fx.actions.sent[0].c == 2 && fx.actions.sent[0].d == 0));
  // level too low (Tin Robot bag, level 20): GAMEIN 0x20
  fx.state.bags[1][1] = item(0x070101);
  fx.actions.sent.clear();
  clothes->bag_slot_control(1)->fire(kSlotUse);
  REQUIRE(fx.actions.sent.size() == 1);
  CHECK((fx.actions.sent[0].what == "text" && fx.actions.sent[0].a == 0x20));
}

TEST_CASE("g5ui: NPC shop lists, buy and sell requests", "[g5ui]") {
  Fixture fx;
  // EORISHOP map 0 (The Sanctuary): category 1 has 6 entries, the first is Purple 1 (0x010101)
  CHECK(fx.items->shop_count(1) == 6);
  CHECK(fx.items->shop_key(1, 0) == 0x010101);
  CHECK(fx.items->shop_count(10) == 18);

  auto shop = fx.page("Shop.mpd");
  auto* buy = dynamic_cast<BuyShopPanel*>(shop->find_panel(kTagBuyShop));
  REQUIRE(buy);
  CHECK(buy->category() == 1);
  CHECK(buy->count() == 6);
  // the first text box: " Purple 1\r\n 15,500  Ping\r\n"
  auto* t0 = buy->find_by_id_as<EditBox>(0x13);
  REQUIRE(t0);
  CHECK(t0->text_utf8().find("Purple 1") != std::string::npos);
  CHECK(t0->text_utf8().find("15,500") != std::string::npos);
  // a BUY press records the index; the confirmation box (common.mpd) sends ItemBuyReq
  buy->find_by_id(0x22)->fire(kEventClick);
  CHECK(fx.items->shop_index == 1);
  auto common = fx.page("common.mpd");
  auto* direct = dynamic_cast<BuyQuantityPanel*>(common->find_panel(kTagDirectBuy));
  REQUIRE(direct);
  direct->on_show();
  direct->find_by_id(2)->fire(kEventClick);
  REQUIRE(fx.actions.sent.size() == 1);
  CHECK((fx.actions.sent[0].what == "buy" && fx.actions.sent[0].a == fx.items->shop_key(1, 1) && fx.actions.sent[0].b == 1));
  // bait: the quantity box (1..250)
  fx.items->shop_category = 10;
  fx.items->shop_index = 0;
  auto* bait = dynamic_cast<BuyQuantityPanel*>(common->find_panel(kTagDirectBait));
  REQUIRE(bait);
  bait->on_show();
  bait->find_by_id_as<EditBox>(4)->set_text(L"20");
  bait->find_by_id(1)->fire(kEventClick);
  REQUIRE(fx.actions.sent.size() == 2);
  CHECK((fx.actions.sent[1].what == "buy" && fx.actions.sent[1].a == fx.items->shop_key(10, 0) && fx.actions.sent[1].b == 20));

  // sell shop: fish tab lists the keep-net; sell-all through the two-button box text 0x5E
  fx.state.net[0] = FishView{0, 32.5f, 120};
  fx.state.bags[1][2] = item(0x010132, 1, 4242);
  auto* sell = dynamic_cast<SellShopPanel*>(shop->find_panel(kTagSellShop));
  REQUIRE(sell);
  sell->on_show();
  CHECK(sell->mode() == 3);
  auto* box = dynamic_cast<ShopConfirmBox*>(common->find_panel(kTagMsgBoxTwo));
  REQUIRE(box);
  box->set_text_id(0x5E);
  fx.actions.sent.clear();
  box->find_by_id(2)->fire(kEventClick);
  REQUIRE(fx.actions.sent.size() == 1);
  CHECK(fx.actions.sent[0].what == "sellall");
  // clothes tab, first SELL button -> sell list -> OK on text 0x11 -> ItemSellReq(1, 2, uid, 1)
  sell->find_by_id(2)->fire(kEventClick);
  sell->find_by_id(0x23)->fire(kEventClick);
  REQUIRE(fx.items->sell_list().size() == 1);
  box->set_text_id(0x11);
  fx.actions.sent.clear();
  box->find_by_id(2)->fire(kEventClick);
  REQUIRE(fx.actions.sent.size() == 1);
  CHECK((fx.actions.sent[0].what == "sell" && fx.actions.sent[0].a == 1 && fx.actions.sent[0].b == 2 &&
         fx.actions.sent[0].c == 4242 && fx.actions.sent[0].d == 1));
  CHECK(fx.items->sell_list().empty());
}
