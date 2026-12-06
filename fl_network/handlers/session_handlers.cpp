#include "fl_network/handlers/session_handlers.h"
#include "fl_network/handlers/catch_list.h"

#include <ctime>
#include <memory>
#include <format>
#include <string>

#include "engine/core/log.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/player_items.h"

namespace fc::net {
namespace {

constexpr const char* kHandlersCpp = "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_NETWORK\\TCPacketHandlers.cpp";

// LeCLogger::PrintErrTag(file, line) + Print(msg), written as one line (like fl_main/load_map).
void log_error(int line, std::string_view message) {
  fc::log::linef("{}({}): ERROR: {}", kHandlersCpp, line, message);
}

// FLApp states the handlers request (FLApp::State in fl_main).
constexpr int kStateServerChoice = 2;
constexpr int kStateCharChoice = 4;
constexpr int kStateAquarium = 5;
constexpr int kStateTutorial = 6;
constexpr int kStateMainGame = 7;
constexpr int kStateQuit = 8;

// UI message ids (FL2DUI::Broadcast).
constexpr std::uint32_t kUiInfoBox = 0x2089000;     // a = 2, b = GAMEINMESSAGE id
constexpr std::uint32_t kUiBackToLogin = 0x2081000;  // failure paths

std::tm local_tm(std::uint32_t t) {
  std::tm out{};
  const std::time_t tt = static_cast<std::time_t>(t);
  localtime_s(&out, &tt);
  return out;
}

class SessionHandlers {
 public:
  SessionHandlers(NetClient& net, GameGlobals& g, ClientApp& app) : net_(net), g_(g), app_(app) {}

  static void register_all(const std::shared_ptr<SessionHandlers>& h) {
    PacketManager& p = h->net_.packets();
    p.replace_handler<msg::LoginConnectedNotify>([h](Connection&, msg::LoginConnectedNotify&) { h->login_connected(); });
    p.replace_handler<msg::LoginReply>([h](Connection&, msg::LoginReply& m) { h->login_reply(m); });
    p.replace_handler<msg::ServerListNotify>([h](Connection&, msg::ServerListNotify& m) { h->server_list(m); });
    p.replace_handler<msg::CheckInReply>([h](Connection&, msg::CheckInReply& m) { h->check_in_reply(m); });
    p.replace_handler<msg::GameConnectedNotify>([h](Connection&, msg::GameConnectedNotify&) { h->game_connected(); });
    p.replace_handler<msg::GSLoginReply>([h](Connection&, msg::GSLoginReply& m) { h->gs_login_reply(m); });
    p.replace_handler<msg::ChannelListReply>([h](Connection&, msg::ChannelListReply& m) { h->channel_list(m); });
    p.replace_handler<msg::ZoneListReply>([h](Connection&, msg::ZoneListReply& m) { h->zone_list(m); });
    p.replace_handler<msg::MyCharListNotify>([h](Connection&, msg::MyCharListNotify& m) { h->my_char_list(m); });
    p.replace_handler<msg::CharCreateReply>([h](Connection&, msg::CharCreateReply& m) { h->char_create_reply(m); });
    p.replace_handler<msg::CharCreateNotify>([h](Connection&, msg::CharCreateNotify& m) { h->char_create_notify(m); });
    p.replace_handler<msg::CharSelectReply>([h](Connection&, msg::CharSelectReply& m) { h->char_select_reply(m); });
    p.replace_handler<msg::ZoneJoinReply>([h](Connection&, msg::ZoneJoinReply& m) { h->zone_join_reply(m); });
    p.replace_handler<msg::GameTimeNotify>([h](Connection&, msg::GameTimeNotify& m) { h->game_time(m); });
    p.replace_handler<msg::WeatherNotify>([h](Connection&, msg::WeatherNotify& m) { h->weather(m); });
    p.replace_handler<msg::UpdateAbilityNotify>([h](Connection&, msg::UpdateAbilityNotify& m) { h->update_ability(m); });
    p.replace_handler<msg::UpdateGoldNotify>([h](Connection&, msg::UpdateGoldNotify& m) { h->update_gold(m); });
    p.replace_handler<msg::ItemListNotify>([h](Connection&, msg::ItemListNotify& m) { h->item_list(m); });
    p.replace_handler<msg::FishListNotify>([h](Connection&, msg::FishListNotify& m) { h->fish_list(m); });
    p.replace_handler<msg::InvenSizeNotify>([h](Connection&, msg::InvenSizeNotify& m) { h->inven_size(m); });
    // FIX2: the way back from character select / the zone / the aquarium.
    p.replace_handler<msg::CheckOutReply>([h](Connection&, msg::CheckOutReply& m) { h->check_out_reply(m); });
    p.replace_handler<msg::ZoneExitReply>([h](Connection&, msg::ZoneExitReply& m) { h->zone_exit_reply(m); });
  }

 private:
  // LoginConnectedNotify: first packet on the login connection.
  void login_connected() {
    app_.set_login_expected(true);
    app_.set_game_expected(false);
    send_login_req_from_globals(net_, g_);
    g_.d51508 = 0;
  }

  // LoginReply.
  void login_reply(const msg::LoginReply& m) {
    int text = 0;
    switch (m.status) {
      case 1:
        g_.gs_key = m.gs_key;
        g_.login_reply_u32 = m.unknown_u32;
        fc::log::linef("Receive GS Key: {}", static_cast<std::int32_t>(m.gs_key));
        return;
      case 2:
      case 3:
        return;
      case 4:
        text = 0x3B;  // "Duplicate account has logged in"
        break;
      case 5:
        text = 0x01;  // "This ID is suspended"
        break;
      case 6:
        app_.ui_broadcast(kUiInfoBox, 2, 0x6A, 0);  // "Your IP has been blocked"
        app_.ui_broadcast(kUiBackToLogin, 1, 0, 0);
        [[fallthrough]];
      default:
        text = 0x3A;  // "You have been disconnected from the server."
    }
    app_.ui_broadcast(kUiInfoBox, 2, text, 0);
    app_.ui_broadcast(kUiBackToLogin, 1, 0, 0);
  }

  // ServerListNotify: the 11 Map Select slots, the server time, then CheckInReq.
  void server_list(const msg::ServerListNotify& m) {
    for (ServerEntry& e : g_.servers) e = ServerEntry{};  // 0x510 dwords
    const std::tm t = local_tm(m.trailing_u32);           // localtime(msg + 8)
    app_.start_clock(t.tm_hour, t.tm_min);
    for (const auto& r : m.servers) {
      // Jump table: server id 10..20 -> Map Select slot.
      static constexpr int kSlotOfId[11] = {4, 2, 1, 3, 5, 0, 6, 7, 8, 9, 10};
      const int id = static_cast<std::int32_t>(r.id);
      int slot = id % 10;
      if (id >= 10 && id <= 20) {
        slot = kSlotOfId[id - 10];
      } else {
        fc::log::line("No server");
      }
      if (slot < 0 || slot >= kServerSlots) continue;  // the original writes out of bounds
      ServerEntry& e = g_.servers[static_cast<std::size_t>(slot)];
      e.id = r.id;
      e.port = r.port;
      e.u16s = {static_cast<std::uint16_t>(r.u16_a), static_cast<std::uint16_t>(r.u16_b),
                static_cast<std::uint16_t>(r.u16_c), static_cast<std::uint16_t>(r.u16_d)};
      e.host = r.host;
      e.name = r.name;
    }
    send_check_in(net_);
  }

  // CheckInReply.
  void check_in_reply(const msg::CheckInReply& m) {
    if (m.status == 0) {
      log_error(0x224, "Check In Reply FAILED!");
    } else if (m.status == 1) {
      g_.db2e94 = 0;
      app_.set_state(kStateServerChoice);
      g_.checked_in = 1;
    }
  }

  // CheckOutReply (FIX2). The reply to CheckOutReq (select screen
  // "Back", the system menus' map move): the limiter slot of CheckOutReq is freed; on
  // status 1 the client waits 1.5 s, stops watching both links and connects the login server
  // again. LoginConnectedNotify -> LoginReq -> ServerListNotify -> CheckInReq -> CheckInReply
  // then brings it to state 2 (Map Select).
  void check_out_reply(const msg::CheckOutReply& m) {
    net_.limiter().reset(2);
    if (m.status == 0) {
      log_error(0x2DF, "CheckOutReply Reply FAILED!");
      return;
    }
    if (m.status != 1) return;
    app_.block_ms(0x5DC);           // Sleep(1500)
    // FLApp (every proc Init sets it back to 1; nothing in the port reads it)
    app_.set_login_expected(false);
    app_.set_game_expected(false);
    if (!app_.connect_login()) {     // 127.0.0.1:4000
      log_error(0x2EC, "Connect To LogIn Server FAILED!");
      g_.d51508 = 0;                 // failure path
    }
  }

  // ZoneExitReply (FIX2). Status 1 with a return state other than 0, 1, 2 (set by
  // the system menu: 4 character select, 5 aquarium): the selected slot gets the player info
  // back, its equipment preview is rebuilt from the worn
  // items 1..13 ((sel * 0x17 + i) * 0x80), then that state, return
  // state 0 and the exp / ping bonuses cleared.
  void zone_exit_reply(const msg::ZoneExitReply& m) {
    if (m.status == 0) {
      log_error(0x2FE, "CheckOutReply Reply FAILED!");  // the original reuses that string
      return;
    }
    const int ret = app_.return_state();
    if (m.status != 1 || ret == 0 || ret == 1 || ret == 2) return;
    const std::uint32_t sel = g_.selected_char;
    if (sel < static_cast<std::uint32_t>(kCharSlots)) {  // the original indexes with 0xFF too
      g_.chars[sel] = g_.player.info;
      auto& eq = g_.char_equipment[sel];
      for (EquipSlot& e : eq) e = EquipSlot{};  // rep stos 0x2E0 dwords
      for (int i = 1; i <= 13; ++i) eq[static_cast<std::size_t>(i)].item = g_.player.equipment[static_cast<std::size_t>(i)];
    }
    app_.set_state(ret);
    catch_list_clear(g_);  // the catch list (FIX3)
    app_.set_return_state(0);
    g_.ping_bonus = 0;
    g_.exp_bonus = 0;
  }

  // GameConnectedNotify: first packet on the game connection.
  void game_connected() {
    app_.set_game_expected(true);
    app_.set_login_expected(false);
    send_gs_login(net_, g_.login_name, g_.gs_key);
  }

  // GSLoginReply.
  void gs_login_reply(const msg::GSLoginReply& m) {
    if (m.ok_flag == 0) log_error(0x23A, "GSLogin Reply FAILED!");
  }

  // ChannelListReply: the channel rows, then state 4 (or 6 with the tutorial flag).
  void channel_list(const msg::ChannelListReply& m) {
    for (ChannelRow& r : g_.channels) r = ChannelRow{};  // 0xC3 dwords set to -1
    g_.channel_count = 0;
    for (const auto& c : m.channels) {
      if (g_.channel_count >= kChannelRows) {
        fc::log::line("[net] ChannelListReply: more than 15 rows (the original overflows)");
        break;
      }
      ChannelRow& r = g_.channels[static_cast<std::size_t>(g_.channel_count)];
      // The handler reads the record as u16s (zero-extended).
      r.channel_id = static_cast<std::uint16_t>(c.channel_id);
      r.map_index = static_cast<std::uint16_t>(c.map_index);
      r.load_a = static_cast<std::uint16_t>(c.load_a);
      r.load_b = static_cast<std::uint16_t>(c.load_b);
      r.load_c = static_cast<std::uint16_t>(c.load_c);
      r.name = c.name;
      ++g_.channel_count;
    }
    app_.set_state(g_.tutorial != 0 ? kStateTutorial : kStateCharChoice);
  }

  // ZoneListReply: zone table indexed by zone id.
  void zone_list(const msg::ZoneListReply& m) {
    g_.zone_count = 0;
    for (ZoneEntry& z : g_.zones) z = ZoneEntry{};
    for (const auto& r : m.zones) {
      const int id = static_cast<std::uint16_t>(r.id);
      if (id >= kZoneEntries) {
        fc::log::linef("[net] ZoneListReply: zone id {} past the table (the original overflows)", id);
        continue;
      }
      ZoneEntry& z = g_.zones[static_cast<std::size_t>(id)];
      z.id = id;
      z.f2 = static_cast<std::uint16_t>(r.f2);
      z.name = r.name;
      ++g_.zone_count;
      fc::log::linef("Zone List Index : {}", id);
      fc::log::linef("Zone List Map Name : {}", z.name);
    }
    // The map list UI (FlCZoneSelectFrame OnShow) is refreshed here.
    app_.zone_list_refreshed();
    fc::log::line("Zone List Reply Success!");
  }

  // MyCharListNotify: the 4 character slots.
  void my_char_list(const msg::MyCharListNotify& m) {
    g_.selected_char = 0;  // 0x2042 dwords zeroed
    g_.char_list_focus = 0;
    for (CharSlot& c : g_.chars) c = CharSlot{};
    for (CharSlot& c : g_.chars) c.f60 = 0;
    // ServerChoice proc. The original has no null check,
    // so this message must arrive while FLApp is in state 2 (docs/server_rules.md §2).
    if (app_.state() == kStateServerChoice) {
      app_.server_choice_set_char_list_flag();
    } else {
      fc::log::linef("[net] MyCharListNotify in state {}: the original dereferences a null proc here",
                     app_.state());
    }
    const std::uint8_t sel = m.selected_slot_1based;
    if (sel == 0 || sel > 4) {
      g_.selected_char = 0xFF;
      fc::log::linef("{} - Last CharID", sel);
    } else {
      g_.selected_char = sel - 1u;
    }
    g_.char_list_focus = m.focus_i32;
    for (const auto& r : m.chars) {
      const int idx = static_cast<int>(r.slot) - 1;
      if (idx < 0 || idx >= kCharSlots) {
        fc::log::linef("[net] MyCharListNotify: slot {} out of range (the original overflows)", r.slot);
        continue;
      }
      CharSlot& c = g_.chars[static_cast<std::size_t>(idx)];
      c.char_id = r.char_id;
      c.slot = r.slot;
      c.level = static_cast<std::uint8_t>(r.level_a);         // (u8) rec
      c.grade = static_cast<std::uint8_t>(r.level_d);         // (u8) rec
      c.gold = r.gold_e;
      c.grade_exp = r.exp_c;
      c.exp_progress = r.exp_progress_f32;
      c.hp = static_cast<std::int32_t>(r.f8);
      c.hp_max = static_cast<std::int32_t>(r.g);
      c.name = r.name;
      c.f60 = -1;
      c.items_cleared = true;
      fc::log::line("MYCHAR_LIST_NOTIFY");
      fc::log::linef("Name {}", c.name);
    }
    if (g_.selected_char != 0xFF && g_.chars[g_.selected_char].level == 0) g_.selected_char = 0xFF;
  }

  // CharCreateReply.
  void char_create_reply(const msg::CharCreateReply& m) {
    net_.limiter().reset(1);  // CharCreateReq slot
    int text = 0;
    switch (m.status) {
      case 0:
      case 4:
        text = 6;  // "Invalid character name"
        break;
      case 1:
        if (app_.state() == kStateCharChoice) app_.char_choice_refresh();
        app_.ui_broadcast(0x2082603, 1, 0, 0);
        return;
      case 2:
        text = 0x51;  // "Character already exists"
        break;
      case 5:
        text = 7;  // "This name is already in use"
        break;
      default:
        return;
    }
    app_.ui_broadcast(kUiInfoBox, 2, text, 0);
  }

  // CharCreateNotify: fills the new character's slot.
  void char_create_notify(const msg::CharCreateNotify& m) {
    app_.ui_broadcast(kUiInfoBox, 2, 8, 0);  // "Character created"
    int idx = 0;
    switch (m.slot_1to4) {
      case 2: idx = 1; break;
      case 3: idx = 2; break;
      case 4: idx = 3; break;
      default: idx = 0; break;  // 1 and anything else -> slot 0
    }
    CharSlot& c = g_.chars[static_cast<std::size_t>(idx)];
    c.char_id = m.char_id;
    c.slot = m.slot_1to4;
    c.level = static_cast<std::uint8_t>(m.level_a);
    c.grade = static_cast<std::uint8_t>(m.level_b);
    c.name = m.name;
    c.grade_exp = 0;
    c.exp_progress = 0;
    c.f34 = 0;
    c.hp = static_cast<std::int32_t>(m.c);
    c.hp_max = static_cast<std::int32_t>(m.d);
    c.f60 = -1;
    c.items_cleared = true;
  }

  // CharSelectReply.
  void char_select_reply(const msg::CharSelectReply& m) {
    if (m.status == 0) {
      app_.ui_broadcast(kUiInfoBox, 2, 2, 0);
      log_error(0x61A, "Character Select Reply FAILED!");
      return;
    }
    const ChannelRow& row = g_.channels[static_cast<std::size_t>(g_.channel_row)];
    if (m.status == 1) {
      rebuild_player_info(g_, app_);
      if (app_.return_state() == kStateAquarium) {  // back from the aquarium: no zone join
        app_.set_state(kStateAquarium);
        fc::log::line("Character Selected OK!");
        return;
      }
      send_zone_join(net_, row.channel_id, g_.zone_id);
      fc::log::linef("SELECT_PC_SUCCESS Select : {} ChaIndex : {} ZoneID: {}", g_.channel_row, row.channel_id,
                     g_.zone_id);
      fc::log::line("Character Selected OK!");
      return;
    }
    if (m.status == 3) {  // already selected (re-entry)
      for (auto& bag : g_.player.bags) bag.fill(ItemData{});
      if (app_.return_state() == kStateAquarium) {
        // then state 5; when the slot has no aquarium.
        app_.set_state(kStateAquarium);
        fc::log::line("Character Selected Before!");
        return;
      }
      send_zone_join(net_, row.channel_id, g_.zone_id);
      fc::log::linef("SELECT_PC_ALREADY Select : {} ChaIndex : {} ZoneID: {}", g_.channel_row, row.channel_id,
                     g_.zone_id);
      fc::log::line("Character Selected Before!");
    }
  }

  // ZoneJoinReply.
  void zone_join_reply(const msg::ZoneJoinReply& m) {
    int text = 0;
    switch (m.status) {
      case 1: {
        g_.zone_char_slot = m.char_slot_1to4;
        g_.selected_char = static_cast<std::uint32_t>(m.char_slot_1to4) - 1u;
        g_.spawn_x = m.spawn_x;
        g_.spawn_z = m.spawn_z;
        g_.my_object_id = m.my_object_id;
        // object (a reset in an object reached through) [?]
        // exp progress 0 and level 1 -> new player flag.
        g_.new_player = (g_.player.info.exp_progress == 0.0f && g_.player.info.level == 1) ? 1u : 0u;
        app_.set_state(kStateMainGame);
        app_.state_tick();  // the switch to state 7 happens inside the handler
        if (app_.load_avatar_shop(static_cast<int>(g_.zone_char_slot) - 1)) return;
        app_.disconnect_all();
        app_.set_state(kStateQuit);
        log_error(0x2BF, "Read Shop Data Fail!!");
        return;
      }
      case 2:
        text = 0x38;  // "capacity exceeded"
        break;
      case 5:
      case 6:
        text = 0x4E;  // "Invalid level"
        break;
      default:
        return;
    }
    app_.ui_broadcast(kUiInfoBox, 2, text, 0);
  }

  void game_time(const msg::GameTimeNotify& m) {
    g_.game_hour = m.hour;      // FLApp
    g_.game_minute = m.minute;  // FLApp
    if (app_.state() == kStateMainGame) app_.game_time_changed(m.hour, m.minute);
    g_.game_time_received = 1;
  }

  // WeatherNotify: kind 1 -> type 7, kind 3 -> type 4, others ignored.
  void weather(const msg::WeatherNotify& m) {
    int type = 0;
    if (m.kind_1_or_3 == 1) {
      type = 7;
    } else if (m.kind_1_or_3 == 3) {
      type = 4;
    } else {
      return;
    }
    g_.weather_type = type;
    g_.weather_value = m.value;
    app_.weather_changed(type, m.value);
  }

  // UpdateAbilityNotify.
  void update_ability(const msg::UpdateAbilityNotify& m) {
    const auto s16 = [](std::uint16_t v) { return static_cast<std::int32_t>(static_cast<std::int16_t>(v)); };
    if (app_.state() == kStateMainGame) {
      CharSlot& p = g_.player.info;  // copy of player-info
      if (p.slot != m.char_slot) return;
      p.strength = s16(m.strength);
      p.luck = s16(m.luck);
      p.focus_power = s16(m.focus_power);
      p.focus_rate = s16(m.focus_rate);
      p.equip_capacity = s16(m.equip_capacity);
      p.hp_max = s16(m.hp_max);
      p.hp = s16(m.hp);                          // clamped to hp_max
      if (p.hp_max <= p.hp) p.hp = p.hp_max;
      g_.ability_received = 1;
      return;
    }
    // Outside the game: (slot - 1).
    const int idx = static_cast<int>(m.char_slot) - 1;
    if (idx < 0 || idx >= kCharSlots) return;  // slot 0 writes before the array in the original
    CharSlot& c = g_.chars[static_cast<std::size_t>(idx)];
    c.strength = s16(m.strength);
    c.luck = s16(m.luck);
    c.focus_power = s16(m.focus_power);
    c.focus_rate = s16(m.focus_rate);
    c.equip_capacity = s16(m.equip_capacity);
    c.hp = s16(m.hp);
    c.hp_max = s16(m.hp_max);
  }

  // UpdateGoldNotify. Its "+N ping" chat line depends on a byte that is not
  // on the wire (stale heap); the port never prints it.
  void update_gold(const msg::UpdateGoldNotify& m) {
    g_.player.info.gold = m.gold;
    g_.player.info.second_currency = m.second_currency;
  }

  // ItemListNotify.
  void item_list(const msg::ItemListNotify& m) {
    for (const auto& r : m.items) {
      ++g_.item_list_records;
      const ItemData d = item_from_wire(r.serial, r.item_key, r.count_or_flag, r.param_c, r.stat_a, r.stat_b,
                                        r.stat_c, r.stat_d, r.durability);
      switch (r.container) {
        case 1:
        case 2:
        case 4:
          set_bag_item(g_, app_, r.container, r.slot, d);
          break;
        case 5: {  // equipment of character (char_slot - 1)
          const int ci = static_cast<int>(m.char_slot) - 1;
          if (ci < 0 || ci >= kCharSlots || r.slot >= kEquipSlotsPerChar) {
            fc::log::linef("[net] ItemListNotify: equipment {}/{} out of range", m.char_slot, r.slot);
            break;
          }
          EquipSlot& e = g_.char_equipment[static_cast<std::size_t>(ci)][r.slot];
          e.item.item_key = r.item_key;
          e.item.serial = r.serial;
          e.item.count = r.count_or_flag;
          e.item.param_c = r.param_c;
          e.item.stat_a = d.stat_a;
          e.item.stat_b = d.stat_b;
          e.item.stat_c = d.stat_c;
          e.item.stat_d = d.stat_d;
          e.item.durability = d.durability;
          e.container = r.container;
          e.slot = r.slot;
          break;
        }
        case 6:  // quick slot. The original passes a stale stack slot here [?]; the
                 // record's slot is used (docs/assumptions.md A-W2-12).
          if (r.slot < g_.player.quick_slots.size()) g_.player.quick_slots[r.slot] = d;
          break;
        case 7:  // cash / event bag (same stack quirk as case 6)
          if (r.slot < CashBag::kItems) g_.cash_bag.items[r.slot] = d;
          break;
        default:
          break;
      }
    }
  }

  // FishListNotify.
  void fish_list(const msg::FishListNotify& m) {
    for (const auto& r : m.fish) {
      ++g_.fish_list_records;
      const std::tm t = local_tm(r.caught_time);
      const std::string date = std::format("{:4}-{:02}-{:02}", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
      if (r.category == 3) {
        set_fish(g_.player.keep_net, r.slot, date, r.value, r.length_cm, static_cast<std::int32_t>(r.fish_id),
                 r.caught_time);
      } else if (r.category == 10) {
        set_fish(g_.player.aqua_fish, r.slot, date, r.value, r.length_cm, static_cast<std::int32_t>(r.fish_id),
                 r.caught_time);  // (+ the aquarium stats: phase L1)
      }
    }
  }

  // InvenSizeNotify: container capacities (a 0 byte leaves a capacity alone).
  void inven_size(const msg::InvenSizeNotify& m) {
    const std::uint8_t b4 = m.bag1, b5 = m.bag2, b6 = m.bag3, b7 = m.fishbag, b8 = m.aquabag, b9 = m.f5;
    if (b4 != 0) set_bag_capacity(g_, app_, 1, b4);
    if (b5 != 0) set_bag_capacity(g_, app_, 2, b5);
    if (b6 != 0) g_.player.keep_net_capacity = b6;
    if (b7 != 0) {                                    // (at most 0x32)
      std::uint8_t v = b7;
      if (v > 0x32) {
        fc::log::linef("[net] aquarium fish bag size {} > 50", v);
        v = 0x32;
      }
      g_.player.aqua_fish_capacity = v;
    }
    if (b8 != 0) set_bag_capacity(g_, app_, 4, b8);
    if (b9 != 0) g_.player.f952c = b9;
  }

  NetClient& net_;
  GameGlobals& g_;
  ClientApp& app_;
};

}  // namespace

// status 1, the player-info rebuild (the
// tail copy, for equipment slots 1..13).
void rebuild_player_info(GameGlobals& g, ClientApp& app) {
  g.player = PlayerInfo{};  // 0x2FF6 dwords cleared
  const std::uint32_t sel = g.selected_char;
  if (sel >= static_cast<std::uint32_t>(kCharSlots)) {
    fc::log::linef("[net] CharSelectReply with no selected character ({:#x})", sel);
    return;
  }
  for (int slot = 1; slot < 0xE; ++slot) {
    set_equipment_item(g, app, slot, g.char_equipment[sel][static_cast<std::size_t>(slot)].item, /*wear=*/false);
  }
  g.player.info = g.chars[sel];
}

SendResult send_login_req_from_globals(NetClient& net, const GameGlobals& g) {
  msg::LoginReq m;
  m.account_id = g.account_id;
  m.password = g.login_name;
  m.u32_a = g.login_u32_a;
  m.str_c = g.login_str_c;
  m.u32_b = g.login_u32_b;
  m.u32_c = g.login_u32_c;
  return send_login_req(net, m);
}

SendResult send_check_in(NetClient& net) {
  msg::CheckInReq m;
  m.ignored_garbage = 0;  // uninitialised stack in the original
  return send_check_in_req(net, m);
}

SendResult send_gs_login(NetClient& net, const std::string& name, std::uint32_t gs_key) {
  msg::GSLoginReq m;
  m.login_name = name;
  m.gs_key = gs_key;
  return send_gs_login_req(net, m);
}

SendResult send_zone_join(NetClient& net, int channel_id, int zone_id) {
  msg::ZoneJoinReq m;
  m.channel_id = static_cast<std::int16_t>(channel_id);
  m.sub_id = static_cast<std::int16_t>(zone_id);
  return send_zone_join_req(net, m);
}

void register_session_handlers(NetClient& net, GameGlobals& g, ClientApp& app) {
  // The handlers share one state object; the PacketManager's handler functions keep it alive.
  SessionHandlers::register_all(std::make_shared<SessionHandlers>(net, g, app));
}

}  // namespace fc::net
