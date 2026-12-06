#include "fl_network/handlers/cash_handlers.h"

#include <format>
#include <memory>

#include "engine/core/log.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/player_items.h"
#include "fl_network/packet_manager.h"

namespace fc::net {

namespace {

constexpr std::uint32_t kUiInfoBox = 0x2089000;        // FL2DUI::Broadcast(0x2089000, mode, GAMEIN id, 0)
constexpr std::uint32_t kUiSpecialItems = 0x2082153;   // FLCSpecialItemFrame
constexpr std::uint32_t kUiStatBars = 0x2082144;       // the stat-food bars (panel)
constexpr std::uint32_t kUiScan = 0x2082155;           // fish scan panel
constexpr std::uint32_t kUiLuckyBox = 0x2082158;       // lucky-box panel
constexpr std::uint32_t kUiKinyoFrame = 0x2082604;     // FlCCharKinyoFrame (create screen)
constexpr std::uint32_t kUiRename = 0x2083802;         // the rename window (shown, hidden)
constexpr std::uint32_t kUiHiddenForRename = 0x2082145;  // hidden when the rename window opens
constexpr std::uint32_t kUiExpiredItems = 0x2082550;   // the expired-items window
constexpr std::uint32_t kUiLuckyChat0 = 0x2082103, kUiLuckyChat1 = 0x2082123, kUiLuckyChat2 = 0x2082124;

// GAMEINMESSAGE ids (the pointer table).
constexpr int kTextPleaseWait = 0xE3;
constexpr int kTextNoCash = 0x0B;
constexpr int kTextBagFull = 0x0C;
constexpr int kTextPurchased = 0xDF;
constexpr int kTextCashNotLoaded = 0x101;
constexpr int kTextBadName = 6, kTextNameUsed = 7;
constexpr int kTextNameChanged = 0xFE;
constexpr int kTextStatUp = 0xE8;          // 0xE8..0xEB, kinds 1..4
constexpr int kTextExpBonus = 0xF8, kTextPingBonus = 0xF9, kTextShoes = 0x100, kTextScan = 0xF7;
constexpr int kTextWait10s = 0xFA, kTextHpFull = 0xFC, kTextInUse = 0xFD, kTextOnlyFishing = 0xE2;
constexpr int kTextNoRoom = 0x81, kTextSitting = 0x42;
constexpr int kStringLuckyPrize = 0x5D;    // STRINGDATA line after the prize name
// The HP item lines: amount -> GAMEIN id (switch, pointers).
int hp_text(int amount) {
  switch (amount) {
    case 10: return 0xEC;
    case 30: return 0xED;
    case 50: return 0xEE;
    case 60: return 0xEF;
    case 80: return 0xF0;
    case 100: return 0xF1;
    case 130: return 0xF2;
    case 150: return 0xF3;
    case 200: return 0xF4;
    case 250: return 0xF5;
    case 300: return 0xF6;
    default: return -1;  // no line (the switch falls through to the HP update)
  }
}
// Special-item icon of a function kind (first argument).
int special_index(int kind) { return kind == 5 ? 0 : kind == 6 ? 1 : kind == 9 ? 2 : -1; }

void say_gamein(ClientApp& app, int id) {
  app.system_chat(id);
  const std::string t = app.gamein_text(id);
  if (!t.empty()) app.chat_line(t);
}

class CashHandlers : public std::enable_shared_from_this<CashHandlers> {
 public:
  CashHandlers(NetClient& net, GameGlobals& g, ClientApp& app) : net_(net), g_(g), app_(app) {}

  static void register_all(const std::shared_ptr<CashHandlers>& h) {
    PacketManager& p = h->net_.packets();
    p.replace_handler<msg::CashRefreshReply>([h](Connection&, msg::CashRefreshReply& m) { h->cash_refresh(m); });
    p.replace_handler<msg::CashItemBuyReply>([h](Connection&, msg::CashItemBuyReply& m) { h->cash_item_buy(m); });
    p.replace_handler<msg::CashChargeInfoReply>([h](Connection&, msg::CashChargeInfoReply& m) { h->charge_info(m); });
    p.replace_handler<msg::CashRefreshGameClientReply>(
        [h](Connection&, msg::CashRefreshGameClientReply& m) { h->refresh_game_client(m); });
    p.replace_handler<msg::CashItemBuyGameClientReply>(
        [h](Connection&, msg::CashItemBuyGameClientReply& m) { h->buy_game_client(m); });
    p.replace_handler<msg::ItemUseReply>([h](Connection&, msg::ItemUseReply& m) { h->item_use(m); });
    p.replace_handler<msg::ItemUseNotify>([h](Connection&, msg::ItemUseNotify& m) { h->item_use_notify(m); });
    p.replace_handler<msg::ExpiredFunctionNotify>([h](Connection&, msg::ExpiredFunctionNotify& m) { h->expired_function(m); });
    p.replace_handler<msg::ExpiredItemNotify>([h](Connection&, msg::ExpiredItemNotify& m) { h->expired_items(m); });
    p.replace_handler<msg::FunctionListNotify>([h](Connection&, msg::FunctionListNotify& m) { h->function_list(m); });
    p.replace_handler<msg::CharNameCheckReply>([h](Connection&, msg::CharNameCheckReply& m) { h->name_check(m); });
    p.replace_handler<msg::CharChangeNameReply>([h](Connection&, msg::CharChangeNameReply& m) { h->change_name(m); });
    p.replace_handler<msg::LuckyBoxUsedStartReply>([h](Connection&, msg::LuckyBoxUsedStartReply& m) { h->lucky_start(m); });
    p.replace_handler<msg::LuckyBoxUsedStartNotify>(
        [h](Connection&, msg::LuckyBoxUsedStartNotify& m) { h->lucky_start_notify(m); });
    p.replace_handler<msg::LuckyBoxUsedFinishReply>([h](Connection&, msg::LuckyBoxUsedFinishReply& m) { h->lucky_finish(m); });
    p.replace_handler<msg::LuckyBoxUsedFinishNotify>(
        [h](Connection&, msg::LuckyBoxUsedFinishNotify& m) { h->lucky_finish_notify(m); });
  }

 private:
  CashClient& c() { return g_.cash; }
  void set_cash(std::int32_t v) { g_.player.info.second_currency = v; }

  // CashRefreshReply: box 0xE3 off; 1 -> the shop's cash text also calls
  // other non-zero -> log "CashRefreshReply Default Fail!"
  void cash_refresh(const msg::CashRefreshReply& m) {
    app_.ui_broadcast(kUiInfoBox, 1, kTextPleaseWait, 0);
    if (m.f0 == 1) {
      set_cash(m.f1);
    } else if (m.f0 != 0) {
      fc::log::line("CashRefreshReply Default Fail!");
    }
    c().waiting = 0;
  }

  // CashItemBuyReply.
  void cash_item_buy(const msg::CashItemBuyReply& m) {
    app_.ui_broadcast(kUiInfoBox, 1, kTextPleaseWait, 0);
    c().last_cash_buy_status = m.status;
    int text = -1;
    switch (m.status) {
      case 0:
        c().waiting = 0;
        return;
      case 1: {
        set_cash(m.at_08);  // on the open shop panel
        const ItemData rec = item_from_wire(m.serial, m.item_key, m.count, m.param_c, m.stat_a, m.stat_b, m.stat_c,
                                            m.stat_d, m.durability);
        switch (m.container) {
          case 1:
          case 2:
          case 4:
            set_bag_item(g_, app_, m.container, m.slot, rec);
            break;
          case 5:
          case 6:
          case 7:
            fc::log::linef("Cash Buy Item Fail! Inven- {}", m.container);
            break;
          default:
            break;
        }
        text = kTextPurchased;  // " purchased."
        break;
      }
      case 7:
        text = kTextNoCash;  // "Insufficient cash."
        break;
      case 0x11:
        text = kTextBagFull;  // "Inventory is full."
        break;
      default:
        fc::log::linef("CashItemBuyReply {} Fail!", m.status);
        c().waiting = 0;
        return;
    }
    app_.ui_broadcast(kUiInfoBox, 2, text, 0);
    c().waiting = 0;
  }

  // CashChargeInfoReply: kept once, then the page is opened
  // OFFLINE: the app hook never opens a browser.
  void charge_info(const msg::CashChargeInfoReply& m) {
    if (!c().charge_url.empty()) return;
    c().charge_url = m.f0;
    app_.open_charge_page(m.f0);
  }

  // CashRefreshGameClientReply (create screen).
  void refresh_game_client(const msg::CashRefreshGameClientReply& m) {
    app_.ui_broadcast(kUiInfoBox, 1, kTextPleaseWait, 0);
    net_.limiter().reset(9);
    if (m.f0 == 0) {
      app_.ui_broadcast(kUiInfoBox, 2, kTextCashNotLoaded, 0);
      return;
    }
    if (m.f0 != 1) {
      fc::log::line("CashRefreshGameClientReply Default Fail!");
      return;
    }
    set_cash(m.f1);  // on FlCCharKinyoFrame
    c().kinyo_frame_shown = true;
    app_.ui_broadcast(kUiKinyoFrame, 2, 0, 0);
  }

  // CashItemBuyGameClientReply.
  void buy_game_client(const msg::CashItemBuyGameClientReply& m) {
    net_.limiter().reset(10);
    c().kinyo_status = m.at_04;
    c().kinyo_billing = m.status;
    int text = -1;
    if (m.at_04 == 1) {
      if (m.status == 1) {
        c().kinyo_frame_shown = false;
        app_.ui_broadcast(kUiKinyoFrame, 1, 0, 0);
        set_cash(m.at_08);
        return;
      }
      if (m.status != 7) {
        fc::log::linef("CashItemBuyGameClientReply BillingErrorCode - {}!", m.status);
        return;
      }
      text = kTextNoCash;
    } else if (m.at_04 == 2) {
      text = kTextNameUsed;
    } else if (m.at_04 == 3) {
      text = kTextBadName;
    } else {
      fc::log::linef("CashItemBuyGameClientReply {} Fail!", m.at_04);
      return;
    }
    app_.ui_broadcast(kUiInfoBox, 2, text, 0);
  }

  void set_stat(int kind, std::int32_t v) {
    CharSlot& p = g_.player.info;
    switch (kind) {
      case 1: p.strength = v; break;
      case 2: p.luck = v; break;
      case 3: p.focus_power = v; break;
      default: p.focus_rate = v; break;
    }
    // The fight table rows (fisher, 50 rows): column kind-1 = v * 25 & 0x3FFFFFFF.
    for (auto& row : g_.fishing.fight_table) row[static_cast<std::size_t>(kind - 1)] = (v * 0x19) & 0x3FFFFFFF;
  }

  void set_special(int kind, bool on, std::uint32_t value) {
    const int i = special_index(kind);
    if (i < 0) return;
    c().special.active[static_cast<std::size_t>(i)] = on ? 1u : 0u;
    c().special.expiry[static_cast<std::size_t>(i)] = value;
  }

  // ItemUseReply (status 1 only).
  void item_use(const msg::ItemUseReply& m) {
    if (m.status != 1) return;
    const int kind = m.kind;
    const std::int32_t v = m.value;
    c().last_item_use_kind = kind;
    switch (kind) {
      case 1:
      case 2:
      case 3:
      case 4:
        set_stat(kind, v);
        app_.avatar_motion(0x12 + kind, g_.my_object_id);  // 0x13..0x16
        say_gamein(app_, kTextStatUp + kind - 1);          // 0xE8..0xEB
        app_.play_sound(6 + kind);
        break;
      case 5:
        g_.exp_bonus = 1;  // (+20% exp)
        app_.avatar_motion(0x28, g_.my_object_id);
        set_special(5, true, static_cast<std::uint32_t>(v));
        say_gamein(app_, kTextExpBonus);
        c().special.shown = true;
        app_.ui_broadcast(kUiSpecialItems, 2, 0, 0);
        break;
      case 6:
        g_.ping_bonus = 1;  // (+20% fish price)
        app_.avatar_motion(0x29, g_.my_object_id);
        set_special(6, true, static_cast<std::uint32_t>(v));
        say_gamein(app_, kTextPingBonus);
        c().special.shown = true;
        app_.ui_broadcast(kUiSpecialItems, 2, 0, 0);
        break;
      case 7: {
        c().hp_item_cooldown = 10.0f;
        if (const int t = hp_text(v); t >= 0) say_gamein(app_, t);
        CharSlot& p = g_.player.info;
        if (g_.fishing.seated) {  // avatar (fishing) [I: seated stands for it]
          p.hp = std::min(p.hp + v, p.hp_max);  // (+ fight table column 4 = hp*100>>2)
          for (auto& row : g_.fishing.fight_table) row[4] = (p.hp * 100) >> 2;
        } else {
          p.hp = std::min(v, p.hp_max);  // SETS the HP (the world follows with 0x78)
        }
        break;
      }
      case 8:
        c().scan_shown = true;
        app_.ui_broadcast(kUiScan, 2, 0, 0);
        app_.avatar_motion(0x2A, g_.my_object_id);
        say_gamein(app_, kTextScan);
        break;
      case 9:
        c().shoe_bonus = 1;
        set_special(9, true, static_cast<std::uint32_t>(v));
        say_gamein(app_, kTextShoes);
        c().special.shown = true;
        app_.ui_broadcast(kUiSpecialItems, 2, 0, 0);
        break;
      default:
        break;
    }
    if (kind >= 1 && kind <= 4) {  // the stat bar panel
      c().stat_frame_shown = true;
      app_.ui_broadcast(kUiStatBars, 2, 0, 0);
      if (m.value2 != 0) {
        StatBar& b = c().stat_bars[static_cast<std::size_t>(kind - 1)];
        b.steps = 100;
        b.elapsed = 0.0f;
        b.step_s = static_cast<float>(m.value2) * 0.01f;
      }
    }
  }

  // ItemUseNotify: another avatar's item motion (none offline; L6 shows them).
  void item_use_notify(const msg::ItemUseNotify& m) {
    static constexpr int kMotion[10] = {0, 0x13, 0x14, 0x15, 0x16, 0x28, 0x29, 0, 0x2A, 0};
    if (m.object_id == g_.my_object_id) return;
    if (m.item_key < 1 || m.item_key > 9) {
      fc::log::linef("Unknown Item Use Notify. {}", m.item_key);
      return;
    }
    if (kMotion[m.item_key]) app_.avatar_motion(kMotion[m.item_key], m.object_id);
  }

  // ExpiredFunctionNotify {kind, value}.
  void expired_function(const msg::ExpiredFunctionNotify& m) {
    const int kind = m.f0;
    if (kind >= 1 && kind <= 4) {
      set_stat(kind, m.f1);
    } else if (kind == 5 || kind == 6 || kind == 9) {
      if (kind == 5) g_.exp_bonus = 0;
      if (kind == 6) g_.ping_bonus = 0;
      if (kind == 9) c().shoe_bonus = 0;
      set_special(kind, false, static_cast<std::uint32_t>(m.f1));
      const auto& a = c().special.active;
      if (a[0] + a[1] + a[2] == 0) {
        c().special.shown = false;
        app_.ui_broadcast(kUiSpecialItems, 1, 0, 0);
      }
    } else {
      fc::log::line("EXPIRED_FUNCTION_NOTIFY - err");
    }
    // the stat-bar frame stays while any bar runs.
    int steps = 0;
    for (const auto& b : c().stat_bars) steps += b.steps;
    c().stat_frame_shown = steps != 0;
    app_.ui_broadcast(kUiStatBars, steps == 0 ? 1 : 2, 0, 0);
  }

  // ExpiredItemNotify: the list window 0x2082550.
  void expired_items(const msg::ExpiredItemNotify& m) {
    for (const auto& e : m.entries) c().expired_items.emplace_back(e.item_key, e.expire_time);
    if (!m.entries.empty()) app_.ui_broadcast(kUiExpiredItems, 2, 0, 0);
  }

  // FunctionListNotify {kind, expiry} (world entry).
  void function_list(const msg::FunctionListNotify& m) {
    for (const auto& e : m.entries) {
      switch (e.function_id) {
        case 5:
          set_special(5, true, static_cast<std::uint32_t>(e.remaining));
          g_.exp_bonus = 1;
          break;
        case 6:
          set_special(6, true, static_cast<std::uint32_t>(e.remaining));
          g_.ping_bonus = 1;
          break;
        case 9:
          set_special(9, true, static_cast<std::uint32_t>(e.remaining));
          c().shoe_bonus = 1;
          break;
        case 7:
        case 8:
          fc::log::line("FUNCTION_LIST_NOTIFY - err");
          continue;
        default:
          continue;
      }
      c().special.shown = true;
      app_.ui_broadcast(kUiSpecialItems, 2, 0, 0);
    }
  }

  // CharNameCheckReply (the rename window, UI state 6). Its limiter reset passes
  // the opcode 0x26A instead of slot 7 (A-W1-06): slot 7 stays pending until its 4 s pass.
  void name_check(const msg::CharNameCheckReply& m) {
    net_.limiter().reset(0x26A);
    c().name_check_status = m.status;
    if (m.status == 0) fc::log::line("CHAR_CHANGENAME_CHECK_REPLY - FAILED!");
  }

  // CharChangeNameReply (limiter reset with the opcode 0x26C, A-W1-06).
  void change_name(const msg::CharChangeNameReply& m) {
    net_.limiter().reset(0x26C);
    c().rename_status = m.f0;
    switch (m.f0) {
      case 1: {
        const std::uint32_t i = g_.selected_char;
        if (i < kCharSlots) g_.chars[i].name = m.f1;  // sprintf("%s", name)
        g_.player.info.name = m.f1;
        app_.avatar_renamed(m.f1);
        app_.ui_broadcast(kUiRename, 1, 0, 0);
        c().rename_slot = -1;
        app_.ui_broadcast(kUiInfoBox, 2, kTextNameChanged, 0);
        return;
      }
      case 0: fc::log::line("CHAR_CHANGENAME_REPLY - FAILED!"); return;
      case 2: fc::log::line("CHAR_CHANGENAME_REPLY - USED_NEWNAME!"); return;
      case 3: fc::log::line("CHAR_CHANGENAME_REPLY - INVALID_NEWNAME!"); return;
      case 4: fc::log::line("CHAR_CHANGENAME_REPLY - INVALID_ITEMID!"); return;
      case 5: fc::log::line("CHAR_CHANGENAME_REPLY - INVALID_DB_UPDATE!"); return;
      default: return;
    }
  }

  // LuckyBoxUsedStartReply.
  void lucky_start(const msg::LuckyBoxUsedStartReply& m) {
    switch (m.f0) {
      case 1:
        c().lucky_server_value = m.f1;
        c().lucky_panel_shown = true;
        app_.ui_broadcast(kUiLuckyBox, 2, 0, 0);
        c().lucky_box_anim = 1;
        app_.lucky_box_animation(g_.my_object_id, 1);  // "%sevent box_01.i3d", key framer "EventBox_01"
        return;
      case 2: fc::log::line("LUCKYBOX_USED_START_REPLY - INVALID_ITEMID!"); return;
      case 3: fc::log::line("LUCKYBOX_USED_START_REPLY - INVALID_INVEN!"); return;
      case 4:
        say_gamein(app_, kTextNoRoom);  // "Insufficient space in inventory."
        c().bag_use_pending = 0;        // bag-4 window
        return;
      default: fc::log::line("LUCKYBOX_USED_START_REPLY - FAILED!"); return;
    }
  }

  // LuckyBoxUsedStartNotify: another avatar opens a box (L6).
  void lucky_start_notify(const msg::LuckyBoxUsedStartNotify& m) {
    if (m.f0 == g_.my_object_id) return;
    app_.lucky_box_animation(m.f0, 1);
  }

  // LuckyBoxUsedFinishReply.
  void lucky_finish(const msg::LuckyBoxUsedFinishReply& m) {
    c().lucky_box_anim = 0;  // box_01 stops
    app_.lucky_box_animation(g_.my_object_id, 0);
    if (m.status == 0 || m.status > 2) {
      fc::log::line("LUCKYBOX_USED_FINISH_REPLY - FAILED!");
      return;
    }
    set_bag_item(g_, app_, 4, c().lucky_slot, ItemData{});  // the box's slot (panel) is emptied
    const ItemData rec = item_from_wire(m.serial, m.item_key, m.count, m.param_c, m.stat_a, m.stat_b, m.stat_c,
                                        m.stat_d, m.durability);
    if (m.container == 1 || m.container == 2 || m.container == 4) set_bag_item(g_, app_, m.container, m.slot, rec);
    c().lucky_prize = rec;
    c().lucky_prize_container = m.container;
    c().lucky_prize_slot = m.slot;
    c().lucky_prize_line = app_.item_name(m.item_key).value_or(std::string()) + app_.string_data(kStringLuckyPrize);  // "%s%s"
    app_.chat_line(c().lucky_prize_line);
    app_.ui_broadcast(kUiLuckyChat0, 5, 0, 0);
    app_.ui_broadcast(kUiLuckyChat1, 5, 0, 0);
    app_.ui_broadcast(kUiLuckyChat2, 5, 0, 0);
    c().lucky_box_anim = 2;
    app_.lucky_box_animation(g_.my_object_id, 2);  // "%sevent box_02.i3d", "EventBox_02"
  }

  // LuckyBoxUsedFinishNotify: another avatar's box opened (status 2: box_02).
  void lucky_finish_notify(const msg::LuckyBoxUsedFinishNotify& m) {
    if (m.f0 == 0 || m.f0 > 2) {
      fc::log::line("LUCKYBOX_USED_FINISH_NOTIFY - FAILED!");
      return;
    }
    if (m.f1 == g_.my_object_id) return;
    app_.lucky_box_animation(m.f1, m.f0 == 2 ? 2 : 0);
  }

  NetClient& net_;
  GameGlobals& g_;
  ClientApp& app_;
};

}  // namespace

void register_cash_handlers(NetClient& net, GameGlobals& g, ClientApp& app) {
  CashHandlers::register_all(std::make_shared<CashHandlers>(net, g, app));
}

// ---------------------------------------------------------------- senders

SendResult send_cash_refresh(NetClient& net, GameGlobals& g) {
  g.cash.waiting = 1;
  return send_cash_refresh_req(net, msg::CashRefreshReq{});
}

SendResult send_cash_item_buy(NetClient& net, GameGlobals& g, std::int32_t item_key, int column) {
  msg::CashItemBuyReq m;
  m.f0 = item_key;
  m.f1 = static_cast<std::uint8_t>(column);
  g.cash.waiting = 1;
  return send_cash_item_buy_req(net, m);
}

SendResult send_cash_charge_info(NetClient& net) { return send_cash_charge_info_req(net, msg::CashChargeInfoReq{}); }

SendResult send_cash_refresh_game_client(NetClient& net, GameGlobals& g, ClientApp& app) {
  g.cash.waiting = 1;
  const SendResult r = send_cash_refresh_game_client_req(net, msg::CashRefreshGameClientReq{});
  if (r == SendResult::kDropped) app.ui_broadcast(kUiInfoBox, 2, kTextPleaseWait, 0);
  app.ui_broadcast(kUiInfoBox, 2, kTextPleaseWait, 0);
  return r;
}

SendResult send_kinyo_buy(NetClient& net, GameGlobals& g, ClientApp& app, const std::string& name, int avatar,
                          std::int32_t item_key) {
  if (name.empty()) return SendResult::kDropped;  // nothing happens without a name
  msg::CashItemBuyGameClientReq m;
  m.f0 = item_key;  // 0x140001 "Kinyo"
  m.f1 = static_cast<std::uint8_t>(avatar);
  m.f2 = name;
  g.cash.waiting = 1;
  (void)app;  // (the word filter, would show box 6 here: A-G2-07, not ported)
  return send_cash_item_buy_game_client_req(net, m);
}

bool send_item_use(NetClient& net, GameGlobals& g, ClientApp& app, std::int32_t item_key, int container, int slot) {
  const int use = app.item_use_kind(item_key);
  auto refuse = [&](int text) {
    say_gamein(app, text);
    return false;
  };
  const auto& sp = g.cash.special;
  if (use == 5) {  // ExpPower / PingPower: refused while its icon runs
    if (item_key == 0x110014 && sp.active[0]) return refuse(kTextInUse);
    if (item_key == 0x110015 && sp.active[1]) return refuse(kTextInUse);
  } else if (use == 6) {  // Scan: refused while the scan panel is up
    if (g.cash.scan_shown) return refuse(kTextInUse);
  } else if (use == 4) {  // HP items
    if (g.cash.hp_item_cooldown != 0.0f) return refuse(kTextWait10s);
    if (g.player.info.hp == g.player.info.hp_max) return refuse(kTextHpFull);
  } else if (use == 7) {  // Shoestring
    if (item_key == 0x110016 && sp.active[2]) return refuse(kTextInUse);
  }
  if (!g.fishing.seated && use == 6) return refuse(kTextOnlyFishing);  // [I: seated]
  msg::ItemUseReq m;
  m.item_uid = item_key;  // the ITEM key (the generated name says uid: messages.json, A-L5-03)
  m.container = static_cast<std::uint8_t>(container);
  m.slot = static_cast<std::uint8_t>(slot);
  if (send_item_use_req(net, m) != SendResult::kSent) return false;
  if (container == 4) g.cash.bag_use_pending = 1;
  if (container == 6) g.cash.quick_use_pending = 1;
  return true;
}

SendResult send_lucky_box_start(NetClient& net, GameGlobals& g, ClientApp& app, std::int32_t token,
                                std::int32_t item_key, int slot) {
  if (g.fishing.seated) {  // "Menu button can not be accessed while sitting."
    say_gamein(app, kTextSitting);
    return SendResult::kDropped;
  }
  g.cash.lucky_token = token;
  g.cash.lucky_slot = slot;
  msg::LuckyBoxUsedStartReq m;
  m.f0 = token;
  m.f1 = item_key;
  m.f2 = 4;  // always container 4
  m.f3 = static_cast<std::uint8_t>(slot);
  const SendResult r = send_lucky_box_used_start_req(net, m);
  g.cash.bag_use_pending = 1;
  return r;
}

SendResult send_lucky_box_finish(NetClient& net, GameGlobals& g, ClientApp& app) {
  g.cash.lucky_panel_shown = false;
  app.ui_broadcast(kUiLuckyBox, 1, 0, 0);
  msg::LuckyBoxUsedFinishReq m;
  m.f0 = static_cast<std::int32_t>(static_cast<std::uint32_t>(g.cash.lucky_server_value) ^
                                   static_cast<std::uint32_t>(g.cash.lucky_token));
  return send_lucky_box_used_finish_req(net, m);
}

void open_rename_window(GameGlobals& g, ClientApp& app, int slot) {
  g.cash.rename_slot = slot;
  g.cash.name_check_status = -1;
  app.ui_broadcast(kUiRename, 2, 0, 0);            // (outside UI state 6: mode 2)
  app.ui_broadcast(kUiHiddenForRename, 1, 0, 0);   // Broadcast(0x2082145, 1, 0, 0)
}

SendResult send_char_name_check(NetClient& net, const std::string& name) {
  if (name.empty() || name.size() > 12) return SendResult::kDropped;  // > 12 -> invalid mark
  msg::CharNameCheckReq m;
  m.name = name;
  return send_char_name_check_req(net, m);
}

SendResult send_char_change_name(NetClient& net, GameGlobals& g, const std::string& name) {
  msg::CharChangeNameReq m;
  m.f0 = 4;  // push 4
  m.f1 = static_cast<std::uint8_t>(g.cash.rename_slot);
  m.f2 = name;
  return send_char_change_name_req(net, m);
}

void tick_item_cooldown(GameGlobals& g, float dt) {
  g.cash.hp_item_cooldown -= dt;
  if (g.cash.hp_item_cooldown < 0.0f) g.cash.hp_item_cooldown = 0.0f;
}

}  // namespace fc::net
