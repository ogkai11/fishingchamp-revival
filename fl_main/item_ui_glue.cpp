#include "fl_main/item_ui_glue.h"

#include "fl_network/handlers/catch_list.h"

#include <charconv>
#include <format>
#include <sstream>
#include <vector>

#include "engine/core/log.h"
#include "engine/core/text.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/item_handlers.h"

namespace fc {

namespace items = ui::items;

// ---------------------------------------------------------------- ItemState over GameGlobals

namespace {
items::ItemView view_of(const net::ItemData& d) {
  items::ItemView v;
  v.key = d.item_key;
  v.count = d.count;
  v.serial = d.serial;
  v.durability = d.durability;
  v.stats[0] = d.stat_a;
  v.stats[1] = d.stat_b;
  v.stats[2] = d.stat_c;
  v.stats[3] = d.stat_d;
  return v;
}
}  // namespace

items::ItemView GameGlobalsItemState::item(int container, int slot) const {
  if (slot < 0) return {};
  const auto& p = g_.player;
  switch (container) {
    case items::kBagClothes:
    case items::kBagTackle:
    case items::kBagConsumables:
      if (slot >= net::PlayerInfo::kBagItems) return {};
      return view_of(p.bags[static_cast<std::size_t>(container)][static_cast<std::size_t>(slot)]);
    case items::kEquipment:
      if (slot >= static_cast<int>(p.equipment.size())) return {};
      return view_of(p.equipment[static_cast<std::size_t>(slot)]);
    case items::kQuickSlots:
      if (slot >= static_cast<int>(p.quick_slots.size())) return {};
      return view_of(p.quick_slots[static_cast<std::size_t>(slot)]);
    case items::kCashBag:
      if (slot >= net::CashBag::kItems) return {};
      return view_of(g_.cash_bag.items[static_cast<std::size_t>(slot)]);  // FLItemManager
    default: return {};
  }
}

int GameGlobalsItemState::capacity(int container) const {
  switch (container) {
    case items::kBagClothes:
    case items::kBagTackle:
    case items::kBagConsumables: return g_.player.bag_capacity[static_cast<std::size_t>(container)];
    case items::kKeepNet: return g_.player.keep_net_capacity;
    case items::kEquipment: return items::kEquipSlots;
    case items::kQuickSlots: return static_cast<int>(g_.player.quick_slots.size());
    case items::kCashBag: return net::CashBag::kItems;
    default: return 0;
  }
}

items::FishView GameGlobalsItemState::fish(int slot) const {
  if (slot < 0 || slot >= net::PlayerInfo::kBagItems) return {};
  const net::FishEntry& e = g_.player.keep_net[static_cast<std::size_t>(slot)];
  items::FishView f;
  f.fish_id = e.fish_id;
  f.length_cm = e.length_cm;
  f.value = e.value;
  f.date = e.date;
  f.caught_time = e.caught_time;
  return f;
}

int GameGlobalsItemState::catch_count() const { return net::catch_list_count(g_); }

items::CatchView GameGlobalsItemState::catch_entry(int index) const {
  const net::CatchEntry c = net::catch_list_at(g_, index);
  return items::CatchView{c.fish_id, c.slot};
}

int GameGlobalsItemState::map_index() const {
  const int row = g_.channel_row;
  if (row < 0 || row >= net::kChannelRows) return 0;
  return g_.channels[static_cast<std::size_t>(row)].map_index;
}

// ---------------------------------------------------------------- actions

void NetItemActions::move(int c1, int s1, int c2, int s2) {
  const net::SendResult r = net::send_item_move(net_, c1, s1, c2, s2);  // limiter slot 0
  log::linef("ItemMoveReq ({}, {}) -> ({}, {}){}", c1, s1, c2, s2,
             r == net::SendResult::kSent ? "" : r == net::SendResult::kDropped ? " dropped (limiter slot 0)" : " not sent");
}

void NetItemActions::buy(std::int32_t item_key, int qty) {
  net::send_item_buy(net_, item_key, qty);  // (logs "ItemID : %d ItemCnt : %d")
}

void NetItemActions::sell(int container, int slot, std::int32_t uid, int qty) {
  net::send_item_sell(net_, container, slot, uid, qty);
  log::linef("ItemSellReq ({}, {}) uid {} qty {}", container, slot, uid, qty);
}

void NetItemActions::sell_all_fish() {
  net::send_sell_all_fish(net_);
  log::line("SellAllFishReq");
}

// a system line in the chat window (ClientApp::system_chat, W3: logged as
// "[chat] ..." until the HUD's chat window exists).
void NetItemActions::system_text(int gamein_id) {
  if (app_) app_->system_chat(gamein_id);
  else log::linef("[chat] GAMEIN 0x{:X}", gamein_id);
}

// ---------------------------------------------------------------- scenario commands

bool ItemFrontProbe::act(std::string_view args, std::string& error) {
  std::vector<std::string> w;
  std::istringstream in{std::string(args)};
  for (std::string s; in >> s;) w.push_back(s);
  if (w.empty() || w[0] != "item") {
    if (next_) return next_->act(args, error);
    error = "no front end";
    return false;
  }
  auto num = [](const std::string& s, int& v, int base = 10) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v, base);
    return r.ec == std::errc() && r.ptr == s.data() + s.size();
  };
  items::GameInItemsUi* g = items::GameInItemsUi::active();
  if (w.size() >= 5 && w[1] == "give") {
    int c = 0, s = 0, key = 0, count = 1;
    if (!num(w[2], c) || !num(w[3], s) || !num(w[4], key, 16) || (w.size() > 5 && !num(w[5], count))) {
      error = "front item give <container> <slot> <hex key> [count]";
      return false;
    }
    net::ItemData d;
    d.item_key = key;
    d.count = static_cast<std::uint8_t>(count);
    d.serial = 900000 + c * 100 + s;  // debug serial (no world record behind it)
    net::ItemData* dst = nullptr;
    if ((c == 1 || c == 2 || c == 4) && s >= 0 && s < net::PlayerInfo::kBagItems) dst = &g_.player.bags[static_cast<std::size_t>(c)][static_cast<std::size_t>(s)];
    else if (c == 5 && s >= 1 && s < static_cast<int>(g_.player.equipment.size())) dst = &g_.player.equipment[static_cast<std::size_t>(s)];
    else if (c == 7 && s >= 0 && s < net::CashBag::kItems) dst = &g_.cash_bag.items[static_cast<std::size_t>(s)];
    if (!dst) {
      error = "container must be 1, 2, 4 (bags), 5 (equipment 1..13) or 7";
      return false;
    }
    *dst = d;
    if ((c == 1 || c == 2 || c == 4) && g_.player.bag_capacity[static_cast<std::size_t>(c)] <= s) {
      g_.player.bag_capacity[static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(s + 1);
    }
    log::linef("Debug item: ({}, {}) = {:06X} x{} (client side only)", c, s, key, count);
    return true;
  }
  if (w.size() == 6 && w[1] == "fish") {
    int s = 0, id = 0, value = 0;
    float len = 0;
    const auto rl = std::from_chars(w[4].data(), w[4].data() + w[4].size(), len);
    if (!num(w[2], s) || !num(w[3], id) || rl.ec != std::errc() || !num(w[5], value) || s < 0 ||
        s >= net::PlayerInfo::kBagItems) {
      error = "front item fish <slot> <fish id> <length cm> <value>";
      return false;
    }
    net::FishEntry& e = g_.player.keep_net[static_cast<std::size_t>(s)];
    e.fish_id = id;
    e.length_cm = len;
    e.value = static_cast<std::uint32_t>(value);
    if (g_.player.keep_net_capacity <= s) g_.player.keep_net_capacity = static_cast<std::uint8_t>(s + 1);
    log::linef("Debug fish: keep-net {} = fish {} {:.2f} cm value {} (client side only)", s, id, len, value);
    return true;
  }
  if (w.size() == 2 && (w[1] == "shop" || w[1] == "cashshop")) {
    if (!g) {
      error = "no in-game UI (state 7 with the UI on)";
      return false;
    }
    return g->open_shop(w[1] == "shop" ? 1 : 2, error);
  }
  if (w.size() == 2 && w[1] == "close") {
    if (g) g->request_close_shop();
    return true;
  }
  int page = 0;
  if (w.size() == 3 && w[1] == "page" && num(w[2], page) && (page == 1 || page == 2 || page == 4)) {
    if (!ui_) {
      error = "no UI";
      return false;
    }
    items::show_inventory_page(*ui_, page);
    return true;
  }
  error = "front item give <c> <s> <hex key> [count] | fish <s> <id> <cm> <value> | shop | cashshop | close | page <1|2|4>";
  return false;
}

// ---------------------------------------------------------------- glue

ItemUiGlue::ItemUiGlue(net::GameGlobals& g, net::NetClient& net, net::ClientApp* app, const assets::Vfs* vfs,
                       const data::GameData* data)
    : ui_items_(vfs, data), state_(g), actions_(net, app) {
  ui_items_.bind(&state_, &actions_);
  ui_items_.log = [](const std::string& l) { log::line(l); };
  items::ItemUi::set(&ui_items_);
}

ItemUiGlue::~ItemUiGlue() {
  if (ui_ && installed_ && dynamic_cast<items::GameInItemsControl*>(ui_->state_ui())) ui_->clear_state_ui();
  items::ItemUi::set(nullptr);
}

void ItemUiGlue::attach(ui::UiRoot& ui) {
  ui_ = &ui;
  ui_items_.set_device(ui.services().device);
}

void ItemUiGlue::on_frame(int active_state) {
  if (!ui_ || !ui_->created()) return;
  constexpr int kMainGame = 7;
  if (active_state == kMainGame) {
    if (!installed_ && !failed_ && ui_->state_ui() == nullptr) {
      std::string err;
      installed_ = ui_->set_state_ui(std::make_unique<items::GameInItemsControl>(*ui_), err);
      failed_ = !installed_;
      if (failed_) log::line("GameIn UI: " + err);
    }
  } else {
    if (installed_ && dynamic_cast<items::GameInItemsControl*>(ui_->state_ui())) ui_->clear_state_ui();
    installed_ = false;
    failed_ = false;
  }
}

}  // namespace fc
