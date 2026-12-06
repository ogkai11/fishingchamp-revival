#include "fl_network/handlers/aqua_handlers.h"

#include <bit>
#include <ctime>
#include <format>
#include <memory>

#include "engine/core/log.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"

namespace fc::net {
namespace {

constexpr std::uint32_t kUiInfoBox = 0x2089000;  // FL2DUI::Broadcast(0x2089000, 2, text id, 0)
constexpr int kStateAquarium = 5;
constexpr std::int32_t kBasicTankKey = 0xE0009;  // ITEM key listed first [I: tank item]

// GAMEINMESSAGE ids the handlers show.
constexpr int kTextInsufficientPing = 0x0A;  // "Insufficient ping."
constexpr int kTextPurchaseDone = 0x4F;      // "Purchase completed."
constexpr int kTextUpgradeDone = 0x61;       // "Upgrade complete."
constexpr int kTextNoAquarium = 0x62;        // "Aquarium can not be found.  Please check and try again."
constexpr int kTextWaterDone = 0x68;         // "The water has been purified."
constexpr int kTextFed = 0x69;               // "The fish have received food."

// Feed item keys AquaFeedReq carries (immediates).
constexpr std::int32_t kFeedItemA = 0x100001, kFeedItemB = 0x100004, kFeedItemC = 0x100007;

void log_line(std::string_view text) { fc::log::line(text); }

AquaEntry* entry_at(std::vector<AquaEntry>& v, std::int64_t i) {
  if (i < 0 || static_cast<std::size_t>(i) >= v.size()) return nullptr;
  return &v[static_cast<std::size_t>(i)];
}

std::tm local_tm(std::uint32_t t) {
  std::tm out{};
  const std::time_t tt = static_cast<std::time_t>(t);
  localtime_s(&out, &tt);
  return out;
}

class AquaHandlers {
 public:
  AquaHandlers(NetClient& net, GameGlobals& g, AquaGlobals& a, ClientApp& app) : net_(net), g_(g), a_(a), app_(app) {}

  static void register_all(const std::shared_ptr<AquaHandlers>& h) {
    PacketManager& p = h->net_.packets();
    p.replace_handler<msg::AquaListNotify>([h](Connection&, msg::AquaListNotify& m) { h->list(m); });
    p.replace_handler<msg::AquaAddNotify>([h](Connection&, msg::AquaAddNotify& m) { h->add(m); });
    p.replace_handler<msg::AquaSelectReply>([h](Connection&, msg::AquaSelectReply& m) { h->select(m); });
    p.replace_handler<msg::AquaUpgradeReply>([h](Connection&, msg::AquaUpgradeReply& m) { h->upgrade(m); });
    p.replace_handler<msg::AquaStatusReply>([h](Connection&, msg::AquaStatusReply& m) { h->status(m); });
    p.replace_handler<msg::AquaFeedReply>([h](Connection&, msg::AquaFeedReply& m) { h->feed(m); });
    p.replace_handler<msg::AquaReplaceWaterReply>(
        [h](Connection&, msg::AquaReplaceWaterReply& m) { h->replace_water(m); });
    p.replace_handler<msg::AquaRankingListReply>([h](Connection&, msg::AquaRankingListReply& m) { h->ranking(m); });
    p.replace_handler<msg::AquaViewReply>([h](Connection&, msg::AquaViewReply& m) { h->view(m); });
    p.replace_handler<msg::AquaRecommendReply>([h](Connection&, msg::AquaRecommendReply& m) { h->recommend(m); });
    p.replace_handler<msg::AquaRegistFavoriteReply>(
        [h](Connection&, msg::AquaRegistFavoriteReply& m) { h->favourite(m); });
    p.replace_handler<msg::FavoriteAquaListNotify>(
        [h](Connection&, msg::FavoriteAquaListNotify& m) { h->favourite_list(m); });
  }

  // AquaListNotify: the 0xE0009 tanks first, then the others (appends
  // {id, key, name, "", 0, f32}); entering the aquarium (return state 5) clears the return
  // state and, with no aquarium chosen yet (char), selects entry 0.
  void list(const msg::AquaListNotify& m) {
    a_.my_aquariums.clear();
    for (int pass = 0; pass < 2; ++pass) {
      for (const auto& r : m.aquariums) {
        const bool basic = r.owner == kBasicTankKey;
        if ((pass == 0) != basic) continue;
        AquaEntry e;
        e.key = r.id;
        e.v04 = r.owner;
        e.name = r.name;
        e.v24 = std::bit_cast<std::uint32_t>(r.f4);
        a_.my_aquariums.push_back(std::move(e));
      }
    }
    if (app_.return_state() == kStateAquarium) {
      app_.set_return_state(0);
      const std::uint32_t sel = g_.selected_char;
      if (sel < static_cast<std::uint32_t>(kCharSlots) && g_.chars[sel].f60 == -1) send_aqua_select(net_, g_, a_, 0);
    }
  }

  // AquaAddNotify (a new aquarium was bought).
  void add(const msg::AquaAddNotify& m) {
    AquaEntry e;
    e.key = m.f0;
    e.v04 = m.f1;
    e.name = m.f2;
    a_.my_aquariums.push_back(std::move(e));
    app_.ui_broadcast(kUiInfoBox, 2, kTextPurchaseDone, 0);
    a_.ui.waiting = false;
  }

  // AquaSelectReply.
  void select(const msg::AquaSelectReply& m) {
    if (m.status == 0) {
      log_line("FAIELD - AQUA_SELECT_REPLY");
      return;
    }
    if (m.status != 1) return;
    AquaEntry* e = entry_at(a_.my_aquariums, a_.ui.list_index);
    log_line(std::format("{}, SelectAquaOK!!(AQUA_SELECT_REPLY)", e ? e->name : std::string()));
    if (m.f3 == 0xFFFFFFFFu) {
      log_line("AquaSelectReply - nRecommend Fail");
      return;
    }
    a_.ui.recommend = m.f3;
    if (e) e->v20 = m.f3;
  }

  // AquaUpgradeReply.
  void upgrade(const msg::AquaUpgradeReply& m) {
    a_.ui.waiting = false;
    switch (m.f0) {
      case 0: log_line("Reply Fail - AQUA_UP_FAILED"); break;
      case 1:
        log_line("AQUA_UP_SUCCESS");
        a_.events.push_back({AquaUiCall::kUpgradeDone, 0});
        app_.ui_broadcast(kUiInfoBox, 2, kTextUpgradeDone, 0);
        break;
      case 2: log_line("Reply Fail - AQUA_UP_BAD_AQUAID"); break;
      case 3: app_.ui_broadcast(kUiInfoBox, 2, kTextInsufficientPing, 0); break;
      case 4: log_line("Reply Fail - AQUA_UP_PAYMENT_FAIL"); break;
      case 5: log_line("Reply Fail - AQUA_UP_LIMIT"); break;
      case 6: log_line("Reply Fail - AQUA_UP_INVALID_AQUA"); break;
      default: break;
    }
  }

  // AquaStatusReply: water value of the selected aquarium, then the fish records
  // into the aquarium-fish bag and the seven values.
  void status(const msg::AquaStatusReply& m) {
    a_.ui.waiting = false;
    if (m.status == 0) {
      log_line("Reply Fail - AquaStatusReply::FAILED");
      return;
    }
    if (m.status == 2) {
      log_line("Reply Fail - AquaStatusReply::INVALIDKEY");
      return;
    }
    if (m.status != 1) return;
    if (AquaEntry* e = entry_at(a_.my_aquariums, a_.ui.list_index)) e->v24 = std::bit_cast<std::uint32_t>(m.at_10);
    for (const auto& r : m.fish) {
      ++a_.status_records;
      set_bag_fish(r.slot, aqua_date_string(r.caught_time), r.value, r.length_cm, static_cast<std::int32_t>(r.fish_id),
                   r.caught_time);
      AquaFishStats s;
      s.freshness = r.f18;
      s.f1c = r.f1c;
      s.u20 = r.u20;
      s.food = r.f24;
      s.u28 = r.u28;
      s.u29 = r.u29;
      s.u2c = r.u2c;
      set_stats(r.slot, s);
    }
    a_.ui.f4 = 0;
    a_.ui.f8 = 0;
    a_.events.push_back({AquaUiCall::kStatusRefresh, 0});
    a_.events.push_back({AquaUiCall::kShowPage, a_.ui.page});
  }

  // AquaFeedReply.
  void feed(const msg::AquaFeedReply& m) {
    a_.ui.waiting = false;
    switch (m.f0) {
      case 0: log_line("Reply Fail - AquaFeedReply:: FAILED"); return;
      case 1:
        for (const auto& e : m.entries) {
          if (e.f0 < a_.fish_stats.size()) a_.fish_stats[e.f0].food = e.f1;
        }
        a_.events.push_back({AquaUiCall::kFeedRefresh, 0});
        if (a_.ui.page != 6) a_.events.push_back({AquaUiCall::kShowPage, a_.ui.page});
        app_.ui_broadcast(kUiInfoBox, 2, kTextFed, 0);
        return;
      case 2: log_line("Reply Fail - AquaFeedReply::INVALIDKEY"); return;
      case 3: app_.ui_broadcast(kUiInfoBox, 2, kTextInsufficientPing, 0); return;
      case 4: log_line("Reply Fail - AquaFeedReply::INVALIDFEED"); return;
      default: return;
    }
  }

  // AquaReplaceWaterReply.
  void replace_water(const msg::AquaReplaceWaterReply& m) {
    a_.ui.waiting = false;
    if (m.f0 == 0) {
      log_line("Reply Fail - AquaReplaceWaterReply::FAILED");
    } else if (m.f0 == 1) {
      if (AquaEntry* e = entry_at(a_.my_aquariums, a_.ui.list_index)) e->v24 = 0;
      a_.events.push_back({AquaUiCall::kWaterRefresh, 0});
      if (a_.ui.page != 2) a_.events.push_back({AquaUiCall::kShowPage, a_.ui.page});
      app_.ui_broadcast(kUiInfoBox, 2, kTextWaterDone, 0);
    } else if (m.f0 == 2) {
      log_line("Reply Fail - AquaReplaceWaterReply::INVALIDKEY");
    }
  }

  // AquaRankingListReply: 22 entries into the UI's ranking list
  // {record +4, score, name, owner name, record +8 (lists 1 and 3) or (list 2)}. The third
  // list is a ring of 12 read newest first from current_index - 1 (deser).
  template <class Rec>
  static AquaEntry rank_entry(const Rec& r, std::int32_t extra) {
    AquaEntry e;
    e.key = r.owner;
    e.v04 = r.score;
    e.name = r.name;
    e.name2 = r.owner_name;
    e.v20 = static_cast<std::uint32_t>(extra);
    return e;
  }
  void ranking(const msg::AquaRankingListReply& m) {
    auto& out = a_.ui.rankings;
    out.clear();
    for (const auto& r : m.top_a) out.push_back(rank_entry(r, r.i0c));
    for (const auto& r : m.top_b) out.push_back(rank_entry(r, r.i10));
    std::int8_t idx = static_cast<std::int8_t>(m.current_index - 1);
    for (int k = 0; k < 12; ++k) {
      if (idx < 0) idx = 11;
      // An index above 11 reads past the array in the original; we wrap it (A-L1-12).
      const std::size_t i = static_cast<std::size_t>(idx) % 12;
      if (i < m.ranks.size()) out.push_back(rank_entry(m.ranks[i], m.ranks[i].i0c));
      idx = static_cast<std::int8_t>(idx - 1);
    }
  }

  // AquaViewReply: visiting another aquarium shows its fish with the player's
  // aquarium-fish bag (the bag and its values are overwritten).
  void view(const msg::AquaViewReply& m) {
    a_.ui.waiting = false;
    switch (m.f0) {
      case 0:
        log_line("Reply Fail - AquaViewReply::FAILED");
        a_.ui.pending = 0;
        return;
      case 1: {
        if (a_.ui.pending == 100) {
          a_.ui.tank_item = m.f2;
          a_.ui.viewed_key = m.f1;
          a_.ui.recommend = m.f3;
        }
        a_.events.push_back({AquaUiCall::kViewEnter, 0});
        // 0x547 dwords set to -1: every bag array and the seven value arrays.
        for (auto& f : g_.player.aqua_fish) {
          f.fish_id = -1;
          f.length_cm = std::bit_cast<float>(0xFFFFFFFFu);
          f.value = 0xFFFFFFFFu;
          f.caught_time = 0xFFFFFFFFu;
          f.date.clear();
        }
        for (auto& s : a_.fish_stats) {
          s.freshness = std::bit_cast<float>(0xFFFFFFFFu);
          s.f1c = std::bit_cast<float>(0xFFFFFFFFu);
          s.u20 = 0xFFFFFFFFu;
          s.food = std::bit_cast<float>(0xFFFFFFFFu);
          s.u28 = s.u29 = s.u2c = 0xFFFFFFFFu;
        }
        g_.player.aqua_fish_capacity = 0x28;
        int slot = 0;
        for (const auto& r : m.entries) {
          set_bag_fish(slot, std::string(), 0, r.f1, static_cast<std::int32_t>(r.f0), 0, /*keep_date=*/true);
          AquaFishStats s;
          s.freshness = r.f2;
          set_stats(slot, s);
          ++slot;
        }
        a_.ui.pending = 0;
        return;
      }
      case 2:
      case 3:
        app_.ui_broadcast(kUiInfoBox, 2, kTextNoAquarium, 0);
        a_.ui.pending = 0;
        return;
      default:
        a_.ui.pending = 0;
        return;
    }
  }

  // AquaRecommendReply.
  void recommend(const msg::AquaRecommendReply& m) {
    a_.ui.waiting = false;
    switch (m.f0) {
      case 0: log_line("Reply Fail - AquaRecommendReply::FAILED"); break;
      case 1: a_.events.push_back({AquaUiCall::kRecommendDone, 0}); break;
      case 2: log_line("Reply Fail - AquaRecommendReply::INVALIDKEY"); break;
      case 3: log_line("Reply Fail - AquaRecommendReply::ALREADYRECOMMEND"); break;
      default: break;
    }
  }

  // AquaRegistFavoriteReply. pending == 100: a single add from the view screen;
  // otherwise one reply per deleted favourite, the last one refreshes the list.
  void favourite(const msg::AquaRegistFavoriteReply& m) {
    switch (m.f0) {
      case 0: log_line("Reply Fail - AquaRegistFavoriteReply::FAILED"); return;
      case 1:
        if (a_.ui.pending == 100) {
          a_.events.push_back({AquaUiCall::kFavouriteAdded, 0});
          a_.ui.waiting = false;
          a_.ui.pending = 0;
          return;
        }
        a_.ui.pending = static_cast<std::uint16_t>(a_.ui.pending - 1);
        if (a_.ui.pending != 0) return;
        a_.ui.waiting = false;
        a_.events.push_back({AquaUiCall::kFavouritesRefresh, 0});
        return;
      case 2:
      case 3: log_line("Reply Fail - AquaRegistFavoriteReply::INVALIDKEY"); return;
      case 4: log_line("Reply Fail - AquaRegistFavoriteReply::INVALIDNUMBER"); return;
      default: return;
    }
  }

  // FavoriteAquaListNotify -> {record +4, name, owner, +8}.
  void favourite_list(const msg::FavoriteAquaListNotify& m) {
    a_.favourites.clear();
    for (const auto& r : m.entries) {
      AquaEntry e;
      e.key = r.f1;
      e.v04 = r.f6;
      e.name = r.f4;
      e.name2 = r.f5;
      e.v20 = static_cast<std::uint32_t>(r.f2);
      a_.favourites.push_back(std::move(e));
    }
  }

 private:
  // fish id -1 empties the slot. With
  // keep_date (a NULL date pointer) the date is left as it was.
  void set_bag_fish(int slot, const std::string& date, std::uint32_t value, float length, std::int32_t fish_id,
                    std::uint32_t caught, bool keep_date = false) {
    const int s = slot & 0xFF;
    if (s >= PlayerInfo::kBagItems) {
      fc::log::linef("[net] aquarium fish slot {} out of range", s);
      return;
    }
    FishEntry& f = g_.player.aqua_fish[static_cast<std::size_t>(s)];
    if (fish_id == -1) {
      f = FishEntry{};
      f.fish_id = -1;
      f.length_cm = 0.0f;
      f.value = 0;
      f.caught_time = 0;
      return;
    }
    f.fish_id = fish_id;
    f.length_cm = length;
    f.value = value;
    f.caught_time = caught;
    if (!keep_date) f.date = date;
  }
  // an empty bag slot (id -1) gets zeros.
  void set_stats(int slot, const AquaFishStats& s) {
    const int i = slot & 0xFF;
    if (i >= static_cast<int>(a_.fish_stats.size())) return;
    if (g_.player.aqua_fish[static_cast<std::size_t>(i)].fish_id == -1) {
      a_.fish_stats[static_cast<std::size_t>(i)] = AquaFishStats{};
      return;
    }
    a_.fish_stats[static_cast<std::size_t>(i)] = s;
  }

  NetClient& net_;
  GameGlobals& g_;
  AquaGlobals& a_;
  ClientApp& app_;
};

}  // namespace

std::string aqua_date_string(std::uint32_t caught_time) {
  const std::tm t = local_tm(caught_time);
  return std::format("{:4}/{:02}/{:02}", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday);
}

void register_aqua_handlers(NetClient& net, GameGlobals& g, AquaGlobals& aqua, ClientApp& app) {
  AquaHandlers::register_all(std::make_shared<AquaHandlers>(net, g, aqua, app));
}

bool send_aqua_select(NetClient& net, GameGlobals& g, const AquaGlobals& aqua, int index) {
  const std::uint32_t sel = g.selected_char;
  if (sel >= static_cast<std::uint32_t>(kCharSlots)) return false;
  CharSlot& c = g.chars[sel];
  if (c.f60 == index) return false;  // already selected: returns 0
  c.f60 = index;
  if (index < 0 || static_cast<std::size_t>(index) >= aqua.my_aquariums.size()) {
    // range-checks the vector (it throws in the original).
    fc::log::linef("[net] AquaSelectReq: no aquarium at index {}", index);
    return false;
  }
  msg::AquaSelectReq m;
  m.aquarium_id = aqua.my_aquariums[static_cast<std::size_t>(index)].key;
  send_aqua_select_req(net, m);
  return true;
}

SendResult send_aqua_upgrade(NetClient& net, const AquaGlobals& aqua, int index) {
  msg::AquaUpgradeReq m;
  if (index >= 0 && static_cast<std::size_t>(index) < aqua.my_aquariums.size())
    m.f0 = aqua.my_aquariums[static_cast<std::size_t>(index)].key;
  return send_aqua_upgrade_req(net, m);
}

SendResult send_aqua_ranking_list(NetClient& net) { return send_aqua_ranking_list_req(net, msg::AquaRankingListReq{}); }

SendResult send_aqua_view(NetClient& net, std::uint32_t key) {
  msg::AquaViewReq m;
  m.f0 = key;
  return send_aqua_view_req_46d9a0(net, m);
}

SendResult send_aqua_recommend(NetClient& net, std::uint32_t key) {
  msg::AquaRecommendReq m;
  m.f0 = key;
  return send_aqua_recommend_req(net, m);
}

SendResult send_aqua_regist_favorite(NetClient& net, std::uint32_t key, std::uint32_t add) {
  msg::AquaRegistFavoriteReq m;
  m.f0 = add;  // +4 = second argument
  m.f1 = key;  // +8 = first argument
  return send_aqua_regist_favorite_req(net, m);
}

SendResult send_aqua_status(NetClient& net, std::uint32_t key) {
  msg::AquaStatusReq m;
  m.f0 = key;
  return send_aqua_status_req(net, m);
}

SendResult send_aqua_feed(NetClient& net, std::uint32_t key, std::int32_t a, std::int32_t b, std::int32_t c) {
  msg::AquaFeedReq m;
  m.f0 = kFeedItemA;
  m.f1 = static_cast<std::uint32_t>(a);
  m.f2 = kFeedItemB;
  m.f3 = static_cast<std::uint32_t>(b);
  m.f4 = kFeedItemC;
  m.f5 = static_cast<std::uint32_t>(c);
  m.f6 = key;
  return send_aqua_feed_req(net, m);
}

SendResult send_aqua_replace_water(NetClient& net, std::uint32_t key) {
  msg::AquaReplaceWaterReq m;
  m.f0 = key;
  return send_aqua_replace_water_req(net, m);
}

namespace {
std::uint32_t selected_key(const AquaGlobals& aqua) {
  const std::int32_t i = aqua.ui.list_index;
  if (i < 0 || static_cast<std::size_t>(i) >= aqua.my_aquariums.size()) return 0;
  return aqua.my_aquariums[static_cast<std::size_t>(i)].key;
}
}  // namespace

SendResult aqua_confirm_replace_water(NetClient& net, AquaGlobals& aqua) {
  aqua.ui.waiting = true;
  return send_aqua_replace_water(net, selected_key(aqua));
}

SendResult aqua_confirm_feed(NetClient& net, AquaGlobals& aqua) {
  aqua.ui.waiting = true;
  return send_aqua_feed(net, selected_key(aqua), aqua.ui.feed[0], aqua.ui.feed[1], aqua.ui.feed[2]);
}

SendResult aqua_confirm_add_favourite(NetClient& net, AquaGlobals& aqua) {
  aqua.ui.waiting = true;
  aqua.ui.pending = 100;
  return send_aqua_regist_favorite(net, aqua.ui.viewed_key, 1);
}

SendResult aqua_confirm_recommend(NetClient& net, AquaGlobals& aqua) {
  aqua.ui.waiting = true;
  return send_aqua_recommend(net, aqua.ui.viewed_key);
}

}  // namespace fc::net
