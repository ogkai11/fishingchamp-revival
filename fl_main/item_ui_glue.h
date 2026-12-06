// The G5UI glue: the item panels of fl_2dui (fl_2dui/panels/item_ui.h) bound to the client.
//
//   GameGlobalsItemState  ItemState over net::GameGlobals (what the W2/W3 handlers fill: the
//                         player-info bags, equipment, quick slots, keep-net, cash bag, gold)
//   NetItemActions        ItemActions through W3's senders over the W1 generated ones
//                         (send_item_move, send_item_buy, send_item_sell
//                         send_sell_all_fish) and ClientApp::system_chat
//   ItemUiGlue            owns ItemUi + the two adapters, installs the state-7 UI manager
//                         (GameInItemsControl) while no other manager holds state 7, and adds
//                         `front item ...` scenario commands (ItemFrontProbe).
#pragma once

#include <memory>
#include <string>
#include <string_view>

#include "fl_2dui/panels/game_in_items.h"
#include "fl_2dui/panels/item_ui.h"
#include "fl_main/scenario_probes.h"
#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/game_globals.h"
#include "fl_network/send_message.h"

namespace fc::assets {
class Vfs;
}
namespace fc::data {
struct GameData;
}
namespace fc::ui {
class UiRoot;
}

namespace fc {

class GameGlobalsItemState final : public ui::items::ItemState {
 public:
  explicit GameGlobalsItemState(const net::GameGlobals& g) : g_(g) {}
  ui::items::ItemView item(int container, int slot) const override;
  int capacity(int container) const override;
  ui::items::FishView fish(int slot) const override;
  std::int64_t gold() const override { return g_.player.info.gold; }
  std::int64_t cash() const override { return g_.player.info.second_currency; }
  int level() const override { return g_.player.info.level; }
  int selected_char() const override { return static_cast<int>(g_.selected_char); }
  int map_index() const override;
  int catch_count() const override;                         // FIX3
  ui::items::CatchView catch_entry(int index) const override;  // FIX3

 private:
  const net::GameGlobals& g_;
};

class NetItemActions final : public ui::items::ItemActions {
 public:
  NetItemActions(net::NetClient& net, net::ClientApp* app) : net_(net), app_(app) {}
  void move(int c1, int s1, int c2, int s2) override;
  void buy(std::int32_t item_key, int qty) override;
  void sell(int container, int slot, std::int32_t uid, int qty) override;
  void sell_all_fish() override;
  void system_text(int gamein_id) override;

 private:
  net::NetClient& net_;
  net::ClientApp* app_;
};

// `front item ...` (scenario commands; everything else goes to the W2 front end):
//   front item give <container> <slot> <hex key> [count]   client-side record (debug only)
//   front item shop | cashshop | close                       open / close the shop pages
//   front item page <1|2|4>
class ItemFrontProbe final : public scenario::FrontProbe {
 public:
  ItemFrontProbe(scenario::FrontProbe* next, net::GameGlobals& g, ui::UiRoot* ui) : next_(next), g_(g), ui_(ui) {}
  bool act(std::string_view args, std::string& error) override;

 private:
  scenario::FrontProbe* next_;
  net::GameGlobals& g_;
  ui::UiRoot* ui_;
};

class ItemUiGlue {
 public:
  ItemUiGlue(net::GameGlobals& g, net::NetClient& net, net::ClientApp* app, const assets::Vfs* vfs,
             const data::GameData* data);
  ~ItemUiGlue();
  ItemUiGlue(const ItemUiGlue&) = delete;
  ItemUiGlue& operator=(const ItemUiGlue&) = delete;

  // After UiRoot::create: textures need its device; log lines go to Log.txt.
  void attach(ui::UiRoot& ui);
  // Once per frame after FLApp::frame: state 7 gets GameInItemsControl when no state UI exists;
  // leaving state 7 removes it.
  void on_frame(int active_state);
  ui::items::ItemUi& item_ui() { return ui_items_; }

 private:
  ui::items::ItemUi ui_items_;
  GameGlobalsItemState state_;
  NetItemActions actions_;
  ui::UiRoot* ui_ = nullptr;
  bool installed_ = false;
  bool failed_ = false;
};

}  // namespace fc
