#include "fl_network/handlers/item_handlers.h"
#include "fl_network/handlers/catch_list.h"

#include <ctime>
#include <format>
#include <memory>

#include "engine/core/log.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/player_items.h"

namespace fc::net {
namespace {

constexpr const char* kHandlersCpp = "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_NETWORK\\TCPacketHandlers.cpp";
void log_error(int line, std::string_view message) {
  fc::log::linef("{}({}): ERROR: {}", kHandlersCpp, line, message);
}

constexpr std::uint32_t kUiInfoBox = 0x2089000;  // FL2DUI::Broadcast(0x2089000, 2, GAMEIN id, 0)
constexpr int kStateAquarium = 5;

// One side of an ItemMoveReply: where it goes and the record (key 0 = empty).
struct MoveSide {
  int container = 0;
  int slot = 0;
  ItemData item;
};

// date text "%4d/%02d/%02d" (format string).
std::string fish_date(std::uint32_t t) {
  std::tm tm{};
  const std::time_t tt = static_cast<std::time_t>(t);
  localtime_s(&tm, &tt);
  return std::format("{:4}/{:02}/{:02}", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
}

class ItemHandlers {
 public:
  ItemHandlers(NetClient& net, GameGlobals& g, ClientApp& app) : net_(net), g_(g), app_(app) {}

  static void register_all(const std::shared_ptr<ItemHandlers>& h) {
    PacketManager& p = h->net_.packets();
    p.replace_handler<msg::ItemMoveReply>([h](Connection&, msg::ItemMoveReply& m) { h->item_move_reply(m); });
    p.replace_handler<msg::ItemBuyReply>([h](Connection&, msg::ItemBuyReply& m) { h->item_buy_reply(m); });
    p.replace_handler<msg::ItemSellReply>([h](Connection&, msg::ItemSellReply& m) { h->item_sell_reply(m); });
    p.replace_handler<msg::SellAllFishReply>([h](Connection&, msg::SellAllFishReply& m) { h->sell_all_fish_reply(m); });
    p.replace_handler<msg::ChangeDurabilityNotify>(
        [h](Connection&, msg::ChangeDurabilityNotify& m) { h->change_durability(m); });
    p.replace_handler<msg::RepaireItemReply>([h](Connection&, msg::RepaireItemReply& m) { h->repair_reply(m); });  // FIX2
    p.replace_handler<msg::AddItemListNotify>([h](Connection&, msg::AddItemListNotify& m) { h->add_item_list(m); });
    p.replace_handler<msg::RemoveItemListNotify>(
        [h](Connection&, msg::RemoveItemListNotify& m) { h->remove_item_list(m); });
  }

 private:
  // Puts one record into its container (the per-container switch). `fish` is what a
  // fish container (3/10) receives (see item_move_reply).
  void place(const MoveSide& s, const FishEntry& fish) {
    switch (s.container) {
      case 1:
      case 2:
      case 4:
        set_bag_item(g_, app_, s.container, s.slot, s.item);
        break;
      case 3:
      case 10: {
        // store the fish (+ aquarium stats for 10: they come with
        // the world's AquaStatusReply here, A-L1B-05).
        auto& list = s.container == 3 ? g_.player.keep_net : g_.player.aqua_fish;
        set_fish(list, s.slot, fish.date, fish.value, fish.length_cm, fish.fish_id, fish.caught_time);
        break;
      }
      case 5:
        set_equipment_item(g_, app_, s.slot, s.item, /*wear=*/true);
        break;
      case 6:
        set_quick_slot(g_, s.slot, s.item);
        break;
      case 7:
        set_cash_item(g_, s.slot, s.item);
        break;
      default:
        break;
    }
  }

  FishEntry fish_at(const MoveSide& s) const {
    if (s.slot < 0 || s.slot >= PlayerInfo::kBagItems) return FishEntry{};
    if (s.container == 3) return g_.player.keep_net[static_cast<std::size_t>(s.slot)];
    if (s.container == 10) return g_.player.aqua_fish[static_cast<std::size_t>(s.slot)];
    return FishEntry{};
  }

  // ItemMoveReply.
  void item_move_reply(const msg::ItemMoveReply& m) {
    net_.limiter().reset(0);  // the ItemMoveReq slot
    switch (m.f0) {
      case 0:
        log_error(0xCC, "ITEM_MOVE_REPLY FAILED");
        log_error(0xCD, std::format("Container {} Slot {}", m.f1, m.f2));
        log_error(0xCE, std::format("ItemID {}", m.f4));
        return;
      case 1: {
        MoveSide a{m.f1, m.f2, item_from_wire(m.f3, m.f4, m.f5, m.f6, m.f7, m.f8, m.f9, m.f10, m.f11)};
        MoveSide b{m.f12, m.f13, item_from_wire(m.f14, m.f15, m.f16, m.f17, m.f18, m.f19, m.f20, m.f21, m.f22)};
        // The original handles the record first. A fish there (container 3/10) is read
        // with the getters and its slot emptied (fish id -1)
        // record then receives that fish: the fish moves from the second
        // place of ItemMoveReq to the first (L1b; the W3 port copied the emptied slot back).
        const FishEntry moved = fish_at(b);
        place(b, FishEntry{});
        place(a, moved);
        if (app_.state() == kStateAquarium) app_.item_moved();
        return;
      }
      case 2:
        app_.system_chat(0x19);  // "You can not exchange items while fishing."
        return;
      case 3:
      case 4:
        app_.system_chat(0x5A);  // "Fish limit will be exceeded If you remove the bag."
        return;
      case 5:
        app_.system_chat(0x59);  // "... If you remove keepnet."
        return;
      default:
        return;
    }
  }

  // ItemBuyReply. Wire order (handler offsets): status, container
  // slot, serial, item key, count; the generated names of these
  // fields are shifted (docs/protocol.md, W3 notes).
  void item_buy_reply(const msg::ItemBuyReply& m) {
    const int container = m.new_item_uid;
    const int slot = m.item_key;
    const std::int32_t serial = m.qty;
    const std::int32_t key = m.container;
    const std::uint8_t count = m.slot;
    switch (m.status) {
      case 0:
        fc::log::line("ITEM_BUY_REPLY FAILED");
        return;
      case 1: {
        ItemData d;
        d.item_key = key;
        d.count = count;
        d.serial = serial;
        // Only a rod (category 8) gets a durability: ITEM.
        if (item_key_category(key) == 8) d.durability = app_.item_durability(key);
        set_bag_item(g_, app_, container, slot, d);
        app_.shop_bought(key);                       // FLShop list
        app_.ui_broadcast(kUiInfoBox, 2, 0xDF, 0);   // " purchased."
        return;
      }
      case 2:
        fc::log::line("ITEM_BUY_REPLY BAD_ITEMID");
        return;
      case 3:
        app_.ui_broadcast(kUiInfoBox, 2, 0x0A, 0);  // "Insufficient ping."
        return;
      case 4:
        fc::log::line("ITEM_BUY_REPLY NOT_AVATAR");
        return;
      case 5:
        app_.ui_broadcast(kUiInfoBox, 2, 0x0C, 0);  // "Inventory is full."
        return;
      case 6:
        app_.ui_broadcast(kUiInfoBox, 2, 0x44, 0);  // "Level too low to purchase item."
        return;
      default:
        return;
    }
  }

  // ItemSellReply.
  void item_sell_reply(const msg::ItemSellReply& m) {
    if (m.status == 1) {
      const int slot = m.slot_or_qty;
      const ItemData empty{};
      switch (m.container_kind) {
        case 1:
        case 2:
        case 4:
          set_bag_item(g_, app_, m.container_kind, slot, empty);
          break;
        case 3:
          set_fish(g_.player.keep_net, slot, "", 0, 0.0f, -1, 0);
          catch_list_remove_slot(g_, slot);
          break;
        case 5:
          set_equipment_item(g_, app_, slot, empty, /*wear=*/false);
          break;
        case 6:
          fc::log::line("ERR(BWHERE_EQUIP_SPECIAL_ITEM)");
          break;
        case 7:
          set_cash_item(g_, slot, empty);
          break;
        default:
          break;
      }
      g_.player.info.gold = m.gold;
      g_.player.info.second_currency = m.second_currency;
    } else if (m.status == 4) {
      app_.ui_broadcast(kUiInfoBox, 2, 0x13, 0);  // "This item can not be sold."
    }
    app_.shop_sold(m.container_kind, m.slot_or_qty);
  }

  // SellAllFishReply.
  void sell_all_fish_reply(const msg::SellAllFishReply& m) {
    if (m.status == 0) {
      log_error(0x39C, "SELL_ALLFISH FAIL !!");
      for (int i = 0; i < m.fish_count; ++i) {
        set_fish(g_.player.keep_net, i, "", 0, 0.0f, -1, 0);
        catch_list_remove_slot(g_, i);
      }
      g_.player.info.gold = m.gold;
      g_.player.info.second_currency = m.second_currency;
    } else if (m.status == 1) {
      // every slot up to the keep-net capacity is cleared, whatever the count.
      for (int i = 0; i < g_.player.keep_net_capacity; ++i) set_fish(g_.player.keep_net, i, "", 0, 0.0f, -1, 0);
      catch_list_clear(g_);
      g_.player.info.gold = m.gold;
      g_.player.info.second_currency = m.second_currency;
    }
    app_.fish_sold_all();
  }

  // ChangeDurabilityNotify: the container byte is not used; writes the
  // durability of EQUIPMENT slot `slot`. 0 or less -> box 0xFB "You must repair your fishing pole!".
  void change_durability(const msg::ChangeDurabilityNotify& m) {
    const auto d = static_cast<std::int32_t>(m.durability);
    if (d < 1) app_.ui_broadcast(kUiInfoBox, 2, 0xFB, 0);
    set_equipment_durability(g_, m.slot, d);
  }

  // RepaireItemReply (FIX2). 1: the worn item of slots 8..12 whose serial
  // is the reply's second field gets durability = ITEM through the
  // equipment setter (wear 0), then box 0xD9 "Repair complete."; no such item, or one
  // missing from ITEM.FOB, logs line 0x6F1. 2, 3 -> box 0xD7, 4 -> box 0xD8, others nothing.
  void repair_reply(const msg::RepaireItemReply& m) {
    switch (m.status) {
      case 1:
        for (int slot = 8; slot <= 12; ++slot) {
          ItemData d = g_.player.equipment[static_cast<std::size_t>(slot)];
          if (d.serial != m.gold) continue;  // the generated name: it is the item serial
          const auto st = app_.item_stats(d.item_key);  // (-1 when unknown)
          d.durability = app_.item_durability(d.item_key);
          set_equipment_item(g_, app_, slot, d, /*wear=*/false);
          app_.ui_broadcast(kUiInfoBox, 2, 0xD9, 0);
          if (st) return;
          break;
        }
        log_error(0x6F1, "Couldn't Find Item for Repairing");
        return;
      case 2:
      case 3: app_.ui_broadcast(kUiInfoBox, 2, 0xD7, 0); return;
      case 4: app_.ui_broadcast(kUiInfoBox, 2, 0xD8, 0); return;
      default: return;
    }
  }

  // AddItemListNotify: bag records only; 5/6/7 are logged as errors.
  void add_item_list(const msg::AddItemListNotify& m) {
    for (const auto& r : m.items) {
      const ItemData d = item_from_wire(r.f0, r.f1, r.f2, r.f3, r.f4, r.f5, r.f6, r.f7, r.f8);
      switch (r.f9) {
        case 1:
        case 2:
        case 4:
          fc::log::linef("AddItem {}", r.f1);
          set_bag_item(g_, app_, r.f9, r.f10, d);
          break;
        case 5:
        case 6:
        case 7:
          log_error(0x409, std::format("ADD_ITEM_LIST container {}", r.f9));
          break;
        default:
          break;
      }
    }
  }

  // RemoveItemListNotify {object id, [container, slot]}: only for my object.
  void remove_item_list(const msg::RemoveItemListNotify& m) {
    if (m.char_slot != g_.my_object_id) return;  // the i32 is an object id
    const ItemData empty{};
    for (const auto& r : m.removed) {
      switch (r.container) {
        case 1:
        case 2:
        case 4:
          set_bag_item(g_, app_, r.container, r.slot, empty);
          break;
        case 5:
        case 7:
          log_error(0x440, std::format("REMOVE_ITEM_LIST container {}", r.container));
          break;
        case 6:
          set_quick_slot(g_, r.slot, empty);
          break;
        default:
          break;
      }
    }
  }

  NetClient& net_;
  GameGlobals& g_;
  ClientApp& app_;
};

}  // namespace

void register_item_handlers(NetClient& net, GameGlobals& g, ClientApp& app) {
  ItemHandlers::register_all(std::make_shared<ItemHandlers>(net, g, app));
}

SendResult send_item_move(NetClient& net, int c1, int s1, int c2, int s2, bool no_limit) {
  msg::ItemMoveReq m;
  m.from_container = static_cast<std::uint8_t>(c1);
  m.from_slot = static_cast<std::uint8_t>(s1);
  m.to_container = static_cast<std::uint8_t>(c2);
  m.to_slot = static_cast<std::uint8_t>(s2);
  if (no_limit) return send_game_unlimited(net, m);
  return send_item_move_req(net, m);  // limiter slot 0
}

SendResult send_item_buy(NetClient& net, std::int32_t item_key, int qty) {
  msg::ItemBuyReq m;
  m.shop_item_key = item_key;
  m.qty = static_cast<std::uint8_t>(qty);
  fc::log::linef("ItemID : {} ItemCnt : {}", item_key, qty);
  return send_item_buy_req(net, m);
}

SendResult send_item_sell(NetClient& net, int container, int slot, std::int32_t uid, int qty) {
  msg::ItemSellReq m;
  m.container = static_cast<std::uint8_t>(container);
  m.slot = static_cast<std::uint8_t>(slot);
  m.item_uid = uid;
  m.qty = static_cast<std::uint8_t>(qty);
  return send_item_sell_req(net, m);
}

SendResult send_sell_all_fish(NetClient& net) { return send_sell_all_fish_req(net, msg::SellAllFishReq{}); }

}  // namespace fc::net
