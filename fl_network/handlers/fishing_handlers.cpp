#include "fl_network/handlers/fishing_handlers.h"
#include "fl_network/handlers/catch_list.h"

#include <cstdio>
#include <ctime>
#include <limits>
#include <memory>

#include "engine/core/log.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/player_items.h"

namespace fc::net {
namespace {

constexpr const char* kHandlersCpp = "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_NETWORK\\TCPacketHandlers.cpp";

constexpr std::int32_t kBossFish = 0x5E;    // 94 "8thFishGod"
constexpr std::int32_t kEventFish = 0x2B7;  // 695 event item

constexpr std::uint32_t kUiSeated = 0x2082102;       // case 1
constexpr std::uint32_t kUiLostPanel = 0x2082150;    // case 2: FLCFGCountFrame (fish-god timer) hidden
constexpr std::uint32_t kUiRewardPopup = 0x2082104;  // reward item
constexpr std::uint32_t kUiCatalogReward = 0x2082109;  // case 1

// GAMEINMESSAGE pointer table -> 0x15, /F0/F4 -> 0x16/0x17/0x18.
constexpr int kTextSeatTaken = 0x15;
constexpr int kTextNoBait = 0x16;
constexpr int kTextNoFloat = 0x17;
constexpr int kTextNoHook = 0x18;

// MSVC _ftol (truncation toward zero; out of range -> 0x80000000).
std::int32_t ftol(float v) {
  if (!(v > -2147483648.0f && v < 2147483648.0f)) return std::numeric_limits<std::int32_t>::min();
  return static_cast<std::int32_t>(v);
}

std::string date_of(std::uint32_t t) {
  // "%4d-%2d-%2d" of localtime.
  std::tm tm{};
  const std::time_t tt = static_cast<std::time_t>(t);
  localtime_s(&tm, &tt);
  char buf[64];
  std::snprintf(buf, sizeof buf, "%4d-%2d-%2d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
  return buf;
}

void say(ClientApp& app, const std::string& text) {
  fc::log::line("[chat] " + text);
  app.chat_line(text);
}

class FishingHandlers {
 public:
  FishingHandlers(NetClient& net, GameGlobals& g, ClientApp& app) : net_(net), g_(g), app_(app) {}

  static void register_all(const std::shared_ptr<FishingHandlers>& h) {
    PacketManager& p = h->net_.packets();
    p.replace_handler<msg::TakeChairReply>([h](Connection&, msg::TakeChairReply& m) { h->take_chair_reply(m); });
    p.replace_handler<msg::RiseChairNotify>([h](Connection&, msg::RiseChairNotify& m) { h->rise_chair(m); });
    p.replace_handler<msg::FishingReadyNotify>([h](Connection&, msg::FishingReadyNotify& m) { h->ready(m); });
    p.replace_handler<msg::ThrowCorkReply>([h](Connection&, msg::ThrowCorkReply& m) { h->throw_cork_reply(m); });
    p.replace_handler<msg::BiteFishNotify>([h](Connection&, msg::BiteFishNotify& m) { h->bite(m); });
    p.replace_handler<msg::StrikeFishReply>([h](Connection&, msg::StrikeFishReply& m) { h->strike_reply(m); });
    p.replace_handler<msg::FightingFinishReply>(
        [h](Connection&, msg::FightingFinishReply& m) { h->finish_reply(m); });
    p.replace_handler<msg::LevelUpNotify>([h](Connection&, msg::LevelUpNotify& m) { h->level_up(m); });
    p.replace_handler<msg::UpdateExpNotify>([h](Connection&, msg::UpdateExpNotify& m) { h->update_exp(m); });
    // the best-fish handler is a no-op.
    p.replace_handler<msg::UpdateBestfishNotify>([](Connection&, msg::UpdateBestfishNotify&) {});
    p.replace_handler<msg::CatalogListNotify>([h](Connection&, msg::CatalogListNotify& m) { h->catalog_list(m); });
    p.replace_handler<msg::CatalogUpdateReply>(
        [h](Connection&, msg::CatalogUpdateReply& m) { h->catalog_update_reply(m); });
    p.replace_handler<msg::UsedItemNotify>([h](Connection&, msg::UsedItemNotify& m) { h->used_item(m); });
  }

 private:
  bool is_me(std::int32_t object_id) const { return object_id == g_.my_object_id; }

  // TakeChairReply (local player).
  void take_chair_reply(const msg::TakeChairReply& m) {
    FishingClient& f = g_.fishing;
    f.take_chair_status = m.status;
    // on the avatar first, for every status (G3).
    app_.fishing_event(FishingEvent::kTakeChairReply, g_.my_object_id, m.status);
    switch (m.status) {
      case 0:
        app_.fishing_event(FishingEvent::kSeatRefused, g_.my_object_id, 0);
        say(app_, app_.gamein_text(kTextSeatTaken));
        return;
      case 1:
        f.seated = true;
        app_.fishing_event(FishingEvent::kSeated, g_.my_object_id, 0);
        app_.ui_broadcast(kUiSeated, 2, 0, 0);
        return;  // (cleared, camera, G3)
      case 4: {
        // equipment item key of slots 10, 11, 12 (bait, float, hook).
        const int texts[3] = {kTextNoBait, kTextNoFloat, kTextNoHook};
        for (int i = 0; i < 3; ++i) {
          if (g_.player.equipment[static_cast<std::size_t>(10 + i)].item_key == 0) {
            say(app_, app_.gamein_text(texts[i]));
            return;
          }
        }
        return;
      }
      default:
        return;
    }
  }

  // RiseChairNotify -> (other avatars), then the local stand-up.
  void rise_chair(const msg::RiseChairNotify& m) {
    if (g_.fishing.event_flag != 0) {  // the event-fish line is printed once more
      g_.fishing.event_flag = 0;
    }
    if (is_me(m.object_id)) g_.fishing.seated = false;
    app_.fishing_event(FishingEvent::kRiseChair, m.object_id, m.flag);
  }

  // the avatar with that object id plays the ready motion.
  void ready(const msg::FishingReadyNotify& m) {
    if (is_me(m.object_id)) ++g_.fishing.ready_count;
    app_.fishing_event(FishingEvent::kReady, m.object_id, 0);
  }

  // ThrowCorkReply: status 1 lands the cork; below level 11, at night, without a
  // chemilight the hint is shown. Other statuses: nothing.
  void throw_cork_reply(const msg::ThrowCorkReply& m) {
    if (m.status != 1) return;
    ++g_.fishing.cork_landed;
    app_.fishing_event(FishingEvent::kCorkLanded, g_.my_object_id, 0);
    if (g_.player.info.level < 0xB && app_.chemilight_count() < 1) {
      const float h = app_.clock_hour().value_or(static_cast<float>(g_.game_hour) + g_.game_minute / 60.0f);
      if ((21.5f <= h && h <= 24.0f) || (0.0f <= h && h < 5.25f)) {
        ++g_.fishing.night_hint;
        app_.fishing_event(FishingEvent::kNightHint, g_.my_object_id, 8);
      }
    }
  }

  // the fish on the line, its size buckets and the fight distance.
  void bite(const msg::BiteFishNotify& m) {
    if (!is_me(m.object_id)) {
      app_.fishing_event(FishingEvent::kBite, m.object_id, static_cast<std::int32_t>(m.fish_id));
      return;
    }
    FishingClient& f = g_.fishing;
    const auto fish = static_cast<std::int32_t>(m.fish_id);
    const float size = m.size_factor_f32;
    set_size(size);
    f.fish_id = fish;
    const auto info = app_.fish_info(m.fish_id);
    f.fish_category = info ? info->category : 0;
    f.bite_a = m.bite_pattern_u32;
    f.bite_size_raw = size;
    if (fish != kBossFish) {
      float d = size * (info ? info->f5106 : 0.0f);
      if (g_.player.info.level < 0xB) d = d * 0.15f;
      f.distance = d;
    }
    ++f.bite_count;
    app_.fishing_event(FishingEvent::kBite, m.object_id, fish);
  }

  // size buckets of the fish on the line.
  void set_size(float s) {
    FishingClient& f = g_.fishing;
    f.bite_size = s;
    f.size_group = s < 15.0f ? 1 : s < 50.0f ? 2 : s < 100.0f ? 3 : s < 300.0f ? 4 : 5;
    static constexpr float kTen[9] = {20, 40, 50, 60, 75, 90, 110, 130, 150};
    int c = 1;
    for (float t : kTen) {
      if (t <= s) ++c;
    }
    f.size_class10 = c;
    f.size_class3 = s < 50.0f ? 1 : s < 200.0f ? 2 : 3;
  }

  // StrikeFishReply: (fight start), then the 50 x 5 fight table at
  // fisher (value * 100 >> 2), and for category != 0 the HUD gauges and flag.
  void strike_reply(const msg::StrikeFishReply& m) {
    FishingClient& f = g_.fishing;
    f.strike_fish_id = m.fish_id;
    f.strike_size = m.size_factor_f32;
    if (static_cast<std::int32_t>(m.fish_id) == kBossFish) {
      // boss path: distance = (float)(uint)gauge_b.
      f.distance = static_cast<float>(static_cast<std::uint32_t>(m.gauge_b_i32));
    }
    const std::int32_t v0 = static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint16_t>(m.p0)) * 100u) >> 2;
    const std::int32_t v1 = static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint16_t>(m.p1)) * 100u) >> 2;
    const std::int32_t v2 = static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint16_t>(m.p2)) * 100u) >> 2;
    const std::int32_t v3 = static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint16_t>(m.p3)) * 100u) >> 2;
    const std::int32_t v4 = (static_cast<std::int32_t>(static_cast<std::int16_t>(m.p4)) * 100) >> 2;
    for (auto& row : f.fight_table) row = {v0, v1, v2, v3, v4};
    f.strike_p_raw = {static_cast<std::uint16_t>(m.p0), static_cast<std::uint16_t>(m.p1),
                      static_cast<std::uint16_t>(m.p2), static_cast<std::uint16_t>(m.p3),
                      static_cast<std::int16_t>(m.p4)};
    f.strike_flag_raw = static_cast<std::uint8_t>(m.flag);
    f.fight_table_built = true;
    const auto info = app_.fish_info(m.fish_id);
    if (info && info->category != 0) {
      f.gauge_a = static_cast<std::uint16_t>(m.gauge_a_u16);
      f.gauge_b = m.gauge_b_i32;
      if (m.flag == 0) f.fisher_flag_1034 = 0;
      else if (m.flag == 1) f.fisher_flag_1034 = 1;
    }
    app_.fishing_event(FishingEvent::kFightStart, g_.my_object_id, static_cast<std::int32_t>(m.fish_id));
  }

  // FightingFinishReply.
  void finish_reply(const msg::FightingFinishReply& m) {
    FishingClient& f = g_.fishing;
    f.finish_status = m.status;
    if (m.status == 2) {
      ++f.lost_count;
      f.fish_id = -1;  // the hooked fish is cleared and the avatar leaves the fight
      app_.fishing_event(FishingEvent::kLost, g_.my_object_id, 0);
      app_.ui_broadcast(kUiLostPanel, 1, 0, 0);
      return;
    }
    if (m.status == 1) {
      FinishRecord r;
      r.fish_id = m.at_0c;
      r.length_cm = m.at_10;
      r.caught_time = m.at_14;
      r.value = m.at_18;
      r.category = m.at_1c;
      r.slot = m.at_1d;
      r.reward_item_key = m.item_key;
      f.last_catch = r;
      ++f.caught_count;
      const auto info = app_.fish_info(r.fish_id);
      if (!info || info->category == 0) {
        if (static_cast<std::int32_t>(r.fish_id) == kEventFish) {
          f.event_flag = 1;
        } else {
          // the catch goes into the Fish viewer's list (FIX3)
          catch_list_add(g_, static_cast<std::int32_t>(r.fish_id), static_cast<std::int32_t>(r.slot));
        }
        catch_line_and_keep_net(r);
      }
      app_.fishing_event(FishingEvent::kCaught, g_.my_object_id, static_cast<std::int32_t>(r.fish_id));
      if (r.reward_item_key != 0) app_.ui_broadcast(kUiRewardPopup, 1, 0, 0);
      f.fish_id = -1;
      return;
    }
    // Status 0 skips the switch: the fish got away, no log line. Other
    // values log 0x1AB first. Both end in the reset (G4b, A-G4B-01).
    if (m.status != 0) {
      fc::log::linef("{}({}): ERROR: {}", kHandlersCpp, 0x1AB, static_cast<int>(m.status));
    } else {
      ++f.lost_count;
    }
    f.fish_id = -1;
    app_.fishing_event(FishingEvent::kFinishError, g_.my_object_id, m.status);
  }

  // keep-net entry (container 3) and the catch line.
  void catch_line_and_keep_net(const FinishRecord& r) {
    const std::string date = date_of(r.caught_time);
    if (r.category == 3) {
      keep_net_set(g_, r.slot, date, r.value, r.length_cm, static_cast<std::int32_t>(r.fish_id), r.caught_time);
    }
    if (static_cast<std::int32_t>(r.fish_id) == kEventFish) return;  // path (event item)
    const auto info = app_.fish_info(r.fish_id);
    const int exp = catch_line_exp(r.length_cm, info ? info->f5105 : 0.0f, info ? info->f5107 : 0.0f,
                                   g_.exp_bonus != 0);
    g_.fishing.last_exp_display = exp;
    g_.fishing.last_catch_line =
        catch_line(info ? info->name : std::string(), r.length_cm, app_.string_data(0x3A), exp, app_.string_data(0x3E));
    say(app_, g_.fishing.last_catch_line);
  }

  // LevelUpNotify.
  void level_up(const msg::LevelUpNotify& m) {
    if (!is_me(m.object_id)) {
      app_.fishing_event(FishingEvent::kLevelUp, m.object_id, m.new_level);  // effect 8 on that object
      return;
    }
    if (m.kind_0_level_1_grade == 0) {
      app_.play_sound(6);
      g_.player.info.level = static_cast<std::uint8_t>(m.new_level);
    } else if (m.kind_0_level_1_grade == 1) {
      app_.play_sound(0xB);
      g_.player.info.grade = static_cast<std::uint8_t>(m.new_level);
    }
    g_.ui_exp_dirty = 1;
    app_.refresh_player_panel();  // the UI refresh
    ++g_.fishing.level_ups;
    // effects 8 and 9 on my object; G6u.
    app_.fishing_event(FishingEvent::kLevelUp, m.object_id, m.new_level);
  }

  // UpdateExpNotify.
  void update_exp(const msg::UpdateExpNotify& m) {
    CharSlot& p = g_.player.info;
    if (m.kind_0_exp_1_grade_exp == 0) {
      p.exp = m.value;
      p.exp_progress = m.progress_f32;
    } else if (m.kind_0_exp_1_grade_exp == 1) {
      const auto old = static_cast<std::int32_t>(p.grade_exp);
      p.grade_exp = m.value;
      const auto now = static_cast<std::int32_t>(m.value);
      const bool gained = old < now;
      char line[128];
      std::snprintf(line, sizeof line, "%s %s %d\n", app_.string_data(0x3B).c_str(),
                    app_.string_data(gained ? 0x3C : 0x3D).c_str(), gained ? now - old : old - now);
      say(app_, line);
    }
    app_.refresh_player_panel();  // (Q1: the exp % lagged a catch)
    g_.ui_exp_dirty = 1;
  }

  // CatalogListNotify: each entry goes to catalog slot (FISH catalog no - 1).
  void catalog_list(const msg::CatalogListNotify& m) {
    // another character -> re-creates the slots (fish -1, the rest 0) (L11)
    if (g_.catalog_owner != g_.selected_char) {
      g_.catalog_owner = g_.selected_char;
      g_.catalog.fill(CatalogSlot{});
    }
    for (const auto& e : m.entries) {
      const auto info = app_.fish_info(e.fish_id);
      if (!info || info->catalog_no == 0 || info->catalog_no > kCatalogSlots) {
        fc::log::linef("[net] CatalogListNotify: fish {} has no catalog number (the original writes out of bounds)",
                       e.fish_id);
        continue;
      }
      CatalogSlot& c = g_.catalog[static_cast<std::size_t>(info->catalog_no - 1)];
      c.registered = 1;
      c.fish_id = static_cast<std::int32_t>(e.fish_id);
      c.length_cm = e.f1;
      c.caught_map = static_cast<std::int32_t>(e.f3);  // the map of the catch (A-L11-01)
      c.date = date_of(e.f2);
    }
  }

  // CatalogUpdateReply: status 1 registers the fish of the current keep-net item
  // clears its keep-net slot and shows the catalog reward UI.
  void catalog_update_reply(const msg::CatalogUpdateReply& m) {
    net_.limiter().reset(3);  // CatalogUpdateReq slot
    if (m.status != 1) {
      fc::log::linef("[net] CatalogUpdateReply status {}", static_cast<int>(m.status));
      return;
    }
    const int slot = g_.fishing.catalog_pending_slot;
    if (slot < 0 || slot >= PlayerInfo::kBagItems) return;
    const FishEntry fe = g_.player.keep_net[static_cast<std::size_t>(slot)];
    const auto info = fe.fish_id >= 0 ? app_.fish_info(static_cast<std::uint32_t>(fe.fish_id)) : std::nullopt;
    if (!info || info->catalog_no == 0 || info->catalog_no > kCatalogSlots) return;
    CatalogSlot& c = g_.catalog[static_cast<std::size_t>(info->catalog_no - 1)];
    c.registered = 1;
    c.fish_id = fe.fish_id;
    c.length_cm = fe.length_cm;
    c.caught_map = static_cast<std::int32_t>(fe.value);  // keep-net: the catch map
    c.date = date_of(fe.caught_time);
    keep_net_set(g_, slot, std::string(), 0, 0.0f, -1, 0);
    catch_list_remove_slot(g_, slot);
    g_.fishing.catalog_pending_slot = -1;
    app_.refresh_album();  // an open album shows the new entry (L11)
    app_.ui_broadcast(kUiCatalogReward, 1, 0, 0);
    app_.fishing_event(FishingEvent::kCatalogRegistered, g_.my_object_id, fe.fish_id);
    char line[160];  // "%s%s No.%d%s"
    std::snprintf(line, sizeof line, "%s%s No.%d%s", info->name.c_str(), app_.string_data(0x4A).c_str(),
                  static_cast<int>(info->catalog_no), app_.string_data(0x4C).c_str());
    say(app_, line);
  }

  // UsedItemNotify: an item's count after use (W4: the bait of equip slot 10 after
  // a cast). Status 0 fills the record {key, count, serial}; any other status
  // leaves it zero, which clears the slot. Container 4 bag, 5 equipment (wear 1; slots 11/12 ->
  // box GAMEIN 0xE4 "You lost your float." / 0xE5 "You lost your Hook."), 6 quick slot.
  void used_item(const msg::UsedItemNotify& m) {
    ItemData rec;
    if (m.status == 0) {
      rec.item_key = m.item_key;
      rec.serial = m.uid;
      rec.count = m.qty;
      rec.param_c = 0;            // not on the wire
    }
    switch (m.container) {
      case 4:
        set_bag_item(g_, app_, 4, m.slot, rec);
        break;
      case 5:
        set_equipment_item(g_, app_, m.slot, rec, true);
        if (m.slot == 11) app_.ui_broadcast(0x2089000, 2, 0xE4, 0);
        if (m.slot == 12) app_.ui_broadcast(0x2089000, 2, 0xE5, 0);
        break;
      case 6:
        set_quick_slot(g_, m.slot, rec);
        break;
      default:
        break;
    }
    // (two UI refreshes follow: inventory window and the quick-slot bar)
    // L5: the tail clears the "use pending" flags of the bag-4 window
    // the quick slots that ItemUseReq set.
    g_.cash.bag_use_pending = 0;
    g_.cash.quick_use_pending = 0;
  }

  NetClient& net_;
  GameGlobals& g_;
  ClientApp& app_;
};

}  // namespace

int catch_line_exp(float length_cm, float f5105, float f5107, bool exp_bonus) {
  volatile float v = length_cm * 0.1f;
  v = v * f5107;
  v = v * f5105;
  std::int32_t n = ftol(v);
  if (exp_bonus) {
    volatile float b = static_cast<float>(n) * 0.2f;
    n += ftol(b);
  }
  return n;
}

std::string catch_line(const std::string& fish_name, float length_cm, const std::string& added_text, int exp,
                       const std::string& exp_text) {
  char buf[256];  // in the original; names are short
  std::snprintf(buf, sizeof buf, "%s %.2fcm%s You earned %d %s", fish_name.c_str(),
                static_cast<double>(length_cm), added_text.c_str(), exp, exp_text.c_str());
  return buf;
}

void keep_net_set(GameGlobals& g, int slot, const std::string& date, std::uint32_t value, float length_cm,
                  std::int32_t fish_id, std::uint32_t time) {
  set_fish(g.player.keep_net, slot, date, value, length_cm, fish_id, time);  // W3's port
}

SendResult send_take_chair(NetClient& net, int seat) {
  msg::TakeChairReq m;
  m.seat_index = static_cast<std::uint8_t>(seat);
  return send_take_chair_req(net, m);
}

SendResult send_rise_chair(NetClient& net) { return send_rise_chair_req(net, msg::RiseChairReq{}); }

SendResult send_fishing_ready(NetClient& net) { return send_fishing_ready_req(net, msg::FishingReadyReq{}); }

SendResult send_throw_cork(NetClient& net, float x, float z, float power) {
  msg::ThrowCorkReq m;
  m.cast_x = x;
  m.cast_z = z;
  m.power = power;
  return send_throw_cork_req(net, m);
}

SendResult send_strike(NetClient& net, const GameGlobals& g, bool hooked) {
  msg::StrikeFishTrade m;
  m.object_id = g.my_object_id;
  m.strike_flag = hooked ? 1 : 0;
  return send_strike_fish_trade(net, m);
}

SendResult send_fighting_finish(NetClient& net, const GameGlobals& g, bool won, std::uint32_t fish_id, float score) {
  const CharSlot& p = g.player.info;
  msg::FightingFinishReq m;
  m.result = won ? 1 : 0;
  m.total_ability = p.luck + p.focus_power + p.strength;
  m.fish_or_monster_id = fish_id;
  m.ftol_u32 = static_cast<std::uint32_t>(ftol(score));
  m.flag = 0;  // 1 only in the tutorial with (FLApp tutorial step)
  m.s0 = static_cast<std::int16_t>(p.strength);
  m.s1 = static_cast<std::int16_t>(p.luck);
  m.s2 = static_cast<std::int16_t>(p.focus_power);
  m.s3 = static_cast<std::int16_t>(p.focus_rate);
  m.s4 = static_cast<std::uint16_t>(p.hp);
  m.xor_checksum = static_cast<std::int16_t>(static_cast<std::uint16_t>(m.s4) ^ static_cast<std::uint16_t>(m.s3) ^
                                             static_cast<std::uint16_t>(m.s2) ^ static_cast<std::uint16_t>(m.s1) ^
                                             static_cast<std::uint16_t>(m.s0));
  return send_fighting_finish_req(net, m);
}

SendResult send_catalog_update(NetClient& net, GameGlobals& g, int keep_net_slot) {
  msg::CatalogUpdateReq m;
  if (keep_net_slot >= 0 && keep_net_slot < PlayerInfo::kBagItems) {
    const FishEntry& f = g.player.keep_net[static_cast<std::size_t>(keep_net_slot)];
    m.fish_id = static_cast<std::uint32_t>(f.fish_id);
    m.f32_best = f.length_cm;
    m.f2 = f.caught_time;
    m.f3 = f.value;
  }
  m.f4 = 3;  // container: keep-net
  m.f5 = static_cast<std::uint8_t>(keep_net_slot);
  g.fishing.catalog_pending_slot = keep_net_slot;
  return send_catalog_update_req(net, m);
}

void register_fishing_handlers(NetClient& net, GameGlobals& g, ClientApp& app) {
  FishingHandlers::register_all(std::make_shared<FishingHandlers>(net, g, app));
}

}  // namespace fc::net
