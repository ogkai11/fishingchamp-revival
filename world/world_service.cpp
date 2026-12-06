#include "world/world_service.h"

#include <algorithm>
#include <cctype>
#include <format>

#include "engine/core/log.h"
#include "engine/core/text.h"
#include "fl_data/game_data.h"
#include "fl_network/generated/messages.h"
#include "fl_network/handlers/register.h"
#include "fl_network/net_clock.h"
#include "world/catch_map.h"
#include "world/progression.h"

namespace fc::world {

namespace msg = fc::net::msg;

namespace {

void wlog(std::string_view text) { fc::log::line(std::string("[world] ") + std::string(text)); }

template <class... Args>
void wlogf(std::format_string<Args...> fmt, Args&&... args) {
  wlog(std::format(fmt, std::forward<Args>(args)...));
}

// The ordinal used by _stricmp (matches names this way).
bool same_name(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    const auto x = static_cast<unsigned char>(a[i]), y = static_cast<unsigned char>(b[i]);
    if (std::tolower(x) != std::tolower(y)) return false;
  }
  return true;
}

}  // namespace

// CharCreateReply status values the client handles.
enum CreateStatus : int { kCreateInvalidName = 0, kCreateOk = 1, kCreateSlotTaken = 2, kCreateNameTaken = 5 };

WorldService::WorldService(WorldConfig config)
    : config_(std::move(config)),
      login_link_("login", config_.link_clock ? *config_.link_clock : net::SystemClock::instance()),
      game_link_("game", config_.link_clock ? *config_.link_clock : net::SystemClock::instance()),
      login_conn_("world-login", packets_),
      game_conn_("world-game", packets_) {
  net::register_server_packets(packets_);
  // W4: the fishing service (species from FISH.FOB + FISHMENU when the tables are loaded).
  FishingHost fh;
  fh.character = [this] { return selected(); };
  fh.send = [this](const net::Message& m) {
    send(game_conn_, m);
    on_fishing_sent(m);  // L6: the others see it (world/presence_world.cpp)
    if (tournament_) tournament_->on_fishing_sent(m);  // L4: a catch scores in a running tournament
  };
  fh.save = [this] { save(); };
  fh.now = [this] { return now(); };
  fh.check_cast = [this] { return check_cast(); };  // W3
  fh.add_fish = [this](std::uint32_t id, float len, std::uint32_t t, std::int32_t v) {
    const int slot = add_fish_to_keep_net(id, len, t, v);
    if (slot >= 0 && quests_) quests_->on_keep_net_changed();  // L2: quest progress from the catch
    return slot;
  };
  fh.wear_rod = [this](int n) { wear_rod(n); };
  fh.rod_durability = [this]() -> int {  // G4b: the lost-fight status (A-G4B-01)
    CharacterRecord* c = selected();
    if (!c) return -1;
    const auto& rod = c->inventory.equipment(kEquipRod);
    return rod ? static_cast<int>(rod->durability) : -1;
  };
  fishing_ = std::make_unique<FishingService>(
      config_.rules, config_.data ? SpeciesTable::from_game_data(*config_.data) : SpeciesTable{}, config_.seats,
      config_.seed, std::move(fh));
  // L2: quests (QUESTDATA / REWARDATA from the tables).
  QuestHost qh;
  qh.character = [this] { return selected(); };
  qh.send = [this](const net::Message& m) { send(game_conn_, m); };
  qh.save = [this] { save(); };
  qh.now = [this] { return now(); };
  qh.map_index = [this] { return session_.in_zone ? session_.map_index : -1; };
  qh.object_id = [this] { return session_.object_id; };
  qh.next_uid = [this] { return next_item_uid(); };
  quests_ = std::make_unique<QuestService>(config_.rules, config_.data, std::move(qh));
  fishing_gear_ = std::make_unique<InventoryGear>([this](const net::Message& m) { send(game_conn_, m); });
  fishing_->set_gear(fishing_gear_.get());  // W4 rules over W3's equipment
  init_cash();                              // L5 (world_cash.cpp)
  // L1b: the aquarium (world/aquarium.cpp); ages with the real clock, not the fixed hour.
  AquariumHost ah;
  ah.character = [this] { return selected(); };
  ah.characters = [this] {
    std::vector<CharacterRecord*> v;
    for (auto& oc : profile_.chars)
      if (oc) v.push_back(&*oc);
    return v;
  };
  ah.send = [this](const net::Message& m) { send(game_conn_, m); };
  ah.save = [this] { save(); };
  ah.now = [this] { return config_.now ? config_.now() : std::time(nullptr); };
  aquarium_ = std::make_unique<AquariumService>(config_.rules, config_.data, std::move(ah));
  create_cook_services();                   // L3 (world_cooking.cpp)
  // L6: presence (player + bots) and the NPC fishers over the same seat registry.
  presence_ = std::make_unique<Presence>();
  bots_ = std::make_unique<BotDirector>(config_.rules, *fishing_, *presence_, config_.bot_maps, config_.seed);
  // L4: tournaments against bots (world/tournament.cpp).
  TournamentHost th;
  th.character = [this] { return selected(); };
  th.send = [this](const net::Message& m) { send(game_conn_, m); };
  th.save = [this] { save(); };
  th.now = [this] { return now(); };
  th.map = [this] { return session_.in_zone ? session_.map_index : -1; };
  th.send_gold = [this](const CharacterRecord& c) { send_gold(c); };
  tournament_ = std::make_unique<TournamentService>(config_.rules, config_.data, *bots_, config_.seed, std::move(th));
  register_handlers();
  login_conn_.attach(&login_link_.server());
  game_conn_.attach(&game_link_.server());
  // The server greets each connection as soon as it is accepted.
  login_link_.server().on_connected = [this] {
    wlog("login connection accepted");
    send(login_conn_, msg::LoginConnectedNotify{});
  };
  game_link_.server().on_connected = [this] {
    wlogf("game connection accepted (map server slot {})", session_.game_slot);
    send(game_conn_, msg::GameConnectedNotify{});
  };
  persist_ = !config_.save_file.empty();
}

WorldService::~WorldService() {
  login_link_.server().on_connected = nullptr;
  game_link_.server().on_connected = nullptr;
}

bool WorldService::load(std::string& error) {
  if (!persist_) return true;
  std::string e;
  switch (load_profile(config_.save_file, profile_, e)) {
    case LoadResult::kLoaded: {
      wlogf("profile loaded: {} character(s)",
            std::count_if(profile_.chars.begin(), profile_.chars.end(), [](const auto& c) { return c.has_value(); }));
      bool kit = false;  // W3: a W2 save has no items yet (A-W3-01)
      for (auto& c : profile_.chars) {
        if (c && !c->has_inventory) {
          give_starter_kit(*c);
          kit = true;
        }
      }
      // L11 (A-L11-01): fish records of a pre-L11 save held the sell price where the client reads
      // the map of the catch; they get the species' first pool map.
      int migrated = 0;
      for (auto& c : profile_.chars) {
        if (c) migrated += migrate_catch_maps(*c, config_.rules.fishing);
      }
      if (migrated > 0) wlogf("profile: {} fish record(s) without a catch map got their species' first pool map", migrated);
      // FIX5 (A-FIX5-02): the line HP of a fight is the character's HP, so its maximum is a fishing
      // rule now; a save made with a smaller maximum gets the difference (a full character stays full).
      int raised = 0;
      for (auto& c : profile_.chars) {
        if (c && c->hp_max < config_.rules.start.hp_max) {
          c->hp = std::min(c->hp + (config_.rules.start.hp_max - c->hp_max), config_.rules.start.hp_max);
          c->hp_max = config_.rules.start.hp_max;
          ++raised;
        }
      }
      if (raised > 0) wlogf("profile: {} character(s) raised to the maximum HP {}", raised, config_.rules.start.hp_max);
      if (kit || migrated > 0 || raised > 0) save();
      cash_->ensure_account();  // L5: an older save gets the free offline cash once
      return true;
    }
    case LoadResult::kMissing:
      wlog("profile: new (no save file yet)");
      profile_ = ProfileData{};
      cash_->ensure_account();  // L5
      return true;
    case LoadResult::kError:
    default:
      error = "profile " + config_.save_file.string() + ": " + e;
      wlog(error + " - running without saving");
      profile_ = ProfileData{};
      persist_ = false;  // never overwrite a file we could not read
      return false;
  }
}

void WorldService::save() {
  if (!persist_) return;
  std::string error;
  if (save_profile(config_.save_file, profile_, error)) {
    ++saves_;
  } else {
    wlog("profile save failed: " + error);
  }
}

std::time_t WorldService::now() const {
  std::time_t t = config_.now ? config_.now() : std::time(nullptr);
  if (config_.rules.fixed_time) {
    std::tm tm{};
    localtime_s(&tm, &t);
    tm.tm_hour = config_.rules.fixed_hour;
    tm.tm_min = config_.rules.fixed_minute;
    tm.tm_sec = 0;
    t = std::mktime(&tm);
  }
  return t;
}

std::string WorldService::map_name(int index) const {
  // TXTDATA ;MapName[slot] is what the client prints for a slot; the server's name
  // fields carry the same text (A-W2-07).
  if (config_.data) {
    const auto& names = config_.data->txt.list(data::TxtList::MapName);
    if (index >= 0 && index < static_cast<int>(names.size())) return names[static_cast<std::size_t>(index)];
  }
  const MapRule* m = config_.rules.map(index);
  return m ? m->name : std::string();
}

const CharacterRecord* WorldService::selected() const {
  if (session_.selected_slot < 1 || session_.selected_slot > 4) return nullptr;
  const auto& c = profile_.chars[static_cast<std::size_t>(session_.selected_slot - 1)];
  return c ? &*c : nullptr;
}

CharacterRecord* WorldService::selected() {
  return const_cast<CharacterRecord*>(static_cast<const WorldService*>(this)->selected());
}

// --------------------------------------------------------------------------- links

// A connect replaces the client's login socket (mode 1 -> opens a new one):
// a link that is still up from the first login is closed first, so the server greets the new
// connection again (LoginConnectedNotify). That is the way back to Map Select after CheckOut.
bool WorldService::connect_login() {
  if (login_link_.connected()) {
    login_link_.disconnect();
    session_.logged_in = false;
    session_.checked_in = false;
  }
  login_link_.connect();
  return true;
}

bool WorldService::connect_game(const std::string& host, std::uint32_t port) {
  for (const MapRule& m : config_.rules.maps) {
    if (!m.enabled) continue;
    if (config_.rules.port_of_slot(m.index) == port && host == config_.rules.server_host) {
      if (game_link_.connected()) game_link_.disconnect();
      presence_leave();  // L6
      tournament_->leave_zone();  // L4
      session_ = Session{session_.logged_in, session_.checked_in, session_.account};
      fishing_->leave_zone();  // W4: a new map server session frees the seat
      cook_leave_zone();       // L3
      session_.game_slot = m.index;
      game_link_.connect();
      return true;
    }
  }
  wlogf("connect_game: no map server at {}:{}", host, port);
  return false;
}

void WorldService::disconnect_all() {
  login_link_.disconnect();
  game_link_.disconnect();
  presence_leave();  // L6
  tournament_->leave_zone();  // L4
  session_ = Session{};
  fishing_->leave_zone();
  cook_leave_zone();  // L3
}

void WorldService::tick(float dt) {
  login_conn_.pump();
  game_conn_.pump();
  fishing_->tick(dt);  // W4: bite timers
  cash_->tick(dt);     // L5: effect and rental expiry
  cook_tick(dt);       // L3: bait collection / cooking timers
  bots_->tick(dt);     // L6: NPC fishers
  tournament_->tick(dt);  // L4: rooms, bots joining, the clock of a running tournament
  tournament_->flush();   // L4: rank notifies after the catch messages of this frame
}

void WorldService::send(net::Connection& c, const net::Message& m) {
  // Q1 (A-Q1-03): UpdateGoldNotify +8 is the client's cash balance. The
  // offline cash is the profile's account (L5), so every UpdateGoldNotify carries it - the
  // catch, quest and aquarium senders filled in the character's unused second_currency (0),
  // which reset the shop's "My Cash" to 0 until the next shop reply.
  if (const auto* g = dynamic_cast<const msg::UpdateGoldNotify*>(&m); g && g->second_currency != cash_balance()) {
    msg::UpdateGoldNotify fixed = *g;
    fixed.second_currency = cash_balance();
    send(c, fixed);
    return;
  }
  std::vector<std::uint8_t> frame;
  if (!net::encode_frame(m, frame)) {
    wlogf("cannot encode {}", m.get_name());
    return;
  }
  if (!c.endpoint() || !c.endpoint()->send(frame)) {
    wlogf("{} not sent: {} is not connected", m.get_name(), c.name());
    return;
  }
  if (frame_tap_) frame_tap_(&c == &login_conn_ ? "login" : "game", frame);
}

// --------------------------------------------------------------------------- dispatch

void WorldService::register_handlers() {
  using net::Connection;
  auto on_login = [this](Connection& c) {
    if (&c == &login_conn_) return true;
    wlog("request on the wrong connection ignored");
    return false;
  };
  auto on_game = [this](Connection& c) {
    if (&c == &game_conn_) return true;
    wlog("request on the wrong connection ignored");
    return false;
  };
  register_chat_handler();  // HUD (world/chat.cpp)
  packets_.replace_handler<msg::LoginReq>([this, on_login](Connection& c, msg::LoginReq& m) {
    if (on_login(c)) on_login_req(m);
  });
  packets_.replace_handler<msg::CheckInReq>([this, on_login](Connection& c, msg::CheckInReq&) {
    if (on_login(c)) on_check_in_req();
  });
  packets_.replace_handler<msg::GSLoginReq>([this, on_game](Connection& c, msg::GSLoginReq& m) {
    if (on_game(c)) on_gs_login_req(m);
  });
  packets_.replace_handler<msg::ZoneListReq>([this, on_game](Connection& c, msg::ZoneListReq&) {
    if (on_game(c)) on_zone_list_req();
  });
  packets_.replace_handler<msg::CharCreateReq>([this, on_game](Connection& c, msg::CharCreateReq& m) {
    if (on_game(c)) on_char_create_req(m);
  });
  packets_.replace_handler<msg::CharDeleteReq>([this, on_game](Connection& c, msg::CharDeleteReq& m) {
    if (on_game(c)) on_char_delete_req(m);
  });
  packets_.replace_handler<msg::CharSelectReq>([this, on_game](Connection& c, msg::CharSelectReq& m) {
    if (on_game(c)) on_char_select_req(m);
  });
  packets_.replace_handler<msg::ZoneJoinReq>([this, on_game](Connection& c, msg::ZoneJoinReq& m) {
    if (on_game(c)) on_zone_join_req(m);
  });
  packets_.replace_handler<msg::ZoneExitReq>([this, on_game](Connection& c, msg::ZoneExitReq&) {
    if (on_game(c)) on_zone_exit_req();
  });
  packets_.replace_handler<msg::CheckOutReq>([this, on_game](Connection& c, msg::CheckOutReq&) {
    if (on_game(c)) on_check_out_req();  // FIX2
  });
  // Walking (oracle O1-BUG-3). The original client walks locally and needs no answer (it sent
  // 33 MoveReq/MoveCompleteReq pairs to a world that never replied and kept walking), so the
  // world only records where the player is. Wire order (proven by the oracle frames): MoveReq =
  // start (x, z, height) then target (x, z, height) then a mode byte; MoveCompleteReq = arrival
  // (x, z, height) + mode. The generated field names (to_*/from_*, x/y/z) follow report 03 and
  // do not match that meaning: the 1st/2nd float of each triple are x and z (A-O1-05).
  packets_.replace_handler<msg::MoveReq>([this, on_game](Connection& c, msg::MoveReq&) {
    (void)on_game(c);  // nothing to answer; the arrival is reported by MoveCompleteReq
  });
  packets_.replace_handler<msg::MoveCompleteReq>([this, on_game](Connection& c, msg::MoveCompleteReq& m) {
    if (!on_game(c) || !session_.in_zone) return;
    session_.pos_x = m.x;  // wire float 1 = x
    session_.pos_z = m.y;  // wire float 2 = z (float 3 is the height)
  });
  register_item_handlers();  // W3 (world_items.cpp)
  register_cash_handlers();  // L5 (world_cash.cpp)
  // W4: fishing (world/fishing.cpp); only while in a zone. Registered after the items, so
  // ThrowCorkReq replaces W3's stand-in (it calls check_cast() first, world/fishing.cpp).
  auto in_zone = [this, on_game](Connection& c) {
    if (!on_game(c)) return false;
    if (session_.in_zone) return true;
    wlog("fishing request outside a zone ignored");
    return false;
  };
  packets_.replace_handler<msg::TakeChairReq>([this, in_zone](Connection& c, msg::TakeChairReq& m) {
    if (in_zone(c)) fishing_->on_take_chair(m);
  });
  packets_.replace_handler<msg::RiseChairReq>([this, in_zone](Connection& c, msg::RiseChairReq&) {
    if (in_zone(c)) fishing_->on_rise_chair();
  });
  packets_.replace_handler<msg::FishingReadyReq>([this, in_zone](Connection& c, msg::FishingReadyReq&) {
    if (in_zone(c)) fishing_->on_fishing_ready();
  });
  packets_.replace_handler<msg::ThrowCorkReq>([this, in_zone](Connection& c, msg::ThrowCorkReq& m) {
    if (in_zone(c)) fishing_->on_throw_cork(m);
  });
  packets_.replace_handler<msg::StrikeFishTrade>([this, in_zone](Connection& c, msg::StrikeFishTrade& m) {
    if (in_zone(c)) fishing_->on_strike(m);
  });
  packets_.replace_handler<msg::FightingFinishReq>([this, in_zone](Connection& c, msg::FightingFinishReq& m) {
    if (in_zone(c)) fishing_->on_fighting_finish(m);
  });
  packets_.replace_handler<msg::CatalogUpdateReq>([this, in_zone](Connection& c, msg::CatalogUpdateReq& m) {
    if (in_zone(c)) fishing_->on_catalog_update(m);
  });
  // L2: quests (world/quests.cpp); only while in a zone.
  packets_.replace_handler<msg::StartQuestReq>([this, in_zone](Connection& c, msg::StartQuestReq& m) {
    if (in_zone(c)) quests_->on_start(m);
  });
  packets_.replace_handler<msg::FinishQuestReq>([this, in_zone](Connection& c, msg::FinishQuestReq& m) {
    if (in_zone(c)) quests_->on_finish(m);
  });
  packets_.replace_handler<msg::FailQuestReq>([this, in_zone](Connection& c, msg::FailQuestReq& m) {
    if (in_zone(c)) quests_->on_fail(m);
  });
  // Sent every 3 s during a boss fight; the boss is not enabled (PLAN W4): no reply.
  packets_.replace_handler<msg::UpdateMonsterHpReq>([](Connection&, msg::UpdateMonsterHpReq&) {});
  // Motion broadcasts for other players (0xD7/0xD8): nobody else is in an offline zone.
  packets_.replace_handler<msg::FightingStartTrade>([](Connection&, msg::FightingStartTrade&) {});
  packets_.replace_handler<msg::FightingMotionTrade>([](Connection&, msg::FightingMotionTrade&) {});
  // L1b: the Aqua* requests; keep-net <-> aquarium moves and AQUASHOP purchases go to the
  // aquarium first (they come in state 5, outside a zone), everything else to W3.
  aquarium_->register_handlers(packets_, on_game);
  packets_.replace_handler<msg::ItemMoveReq>([this, on_game](Connection& c, msg::ItemMoveReq& m) {
    if (on_game(c) && !aquarium_->on_item_move(m)) on_item_move_req(m);
  });
  packets_.replace_handler<msg::ItemBuyReq>([this, on_game](Connection& c, msg::ItemBuyReq& m) {
    if (on_game(c) && !aquarium_->on_item_buy(m)) on_item_buy_req(m);
  });
  packets_.replace_handler<msg::RepaireItemReq>([this, on_game](Connection& c, msg::RepaireItemReq& m) {
    if (on_game(c)) on_repair_item_req(m);  // FIX2 (world_items.cpp)
  });
  packets_.replace_handler<msg::LogoutReq>([this](Connection&, msg::LogoutReq&) {
    // FIX2: GAME EXIT's OK (text 0x37). The client closes both links right
    // after; the world keeps the save and ends the session (no reply exists).
    wlog("logout");
    if (session_.gs_logged_in) save();
  });
  register_cook_handlers();  // L3: bait collection, cooking (world_cooking.cpp)
  register_presence_handlers();  // L6: Move*, and the relays of the requests above (presence_world.cpp)
  tournament_->register_handlers(packets_, on_game);  // L4: TMT* (world/tournament.cpp)
}

// --------------------------------------------------------------------------- login connection

// LoginReq (ser) -> LoginReply 1 + ServerListNotify. Offline every login succeeds
// (A-W2-03); the client sends whatever its (empty) login globals hold.
void WorldService::on_login_req(const net::Message& base) {
  const auto& m = static_cast<const msg::LoginReq&>(base);
  session_.logged_in = true;
  session_.account = m.account_id.empty() ? profile_.account : m.account_id;
  msg::LoginReply r;
  r.status = 1;
  r.gs_key = config_.rules.gs_key;
  r.unknown_u32 = config_.rules.login_reply_u32;
  send(login_conn_, r);
  send_server_list();
}

// ServerListNotify (handler): one record per enabled map, id 10..20, the slot's
// host/port, the map name; the trailing u32 is the server time (localtime -> clock start).
void WorldService::send_server_list() {
  msg::ServerListNotify s;
  for (const MapRule& m : config_.rules.maps) {
    if (!m.enabled) continue;  // no record: the slot stays zero = disabled
    msg::ServerListNotify::ServersEntry e;
    e.id = m.server_id;
    e.name = map_name(m.index);
    e.host = config_.rules.server_host;
    e.port = config_.rules.port_of_slot(m.index);
    e.u16_a = config_.rules.server_record_u16[0];
    e.u16_b = config_.rules.server_record_u16[1];
    e.u16_c = config_.rules.server_record_u16[2];
    e.u16_d = config_.rules.server_record_u16[3];
    s.servers.push_back(std::move(e));
  }
  s.trailing_u32 = static_cast<std::uint32_t>(now());
  send(login_conn_, s);
}

// CheckInReq (its u32 is stack garbage and is ignored) -> CheckInReply 1.
void WorldService::on_check_in_req() {
  session_.checked_in = session_.logged_in;
  msg::CheckInReply r;
  r.status = session_.logged_in ? 1 : 0;
  send(login_conn_, r);
}

// --------------------------------------------------------------------------- game connection

// GSLoginReq {name, gs_key} -> GSLoginReply, then the character list and the map server's
// channel list. MyCharListNotify must reach the client while it is still in state 2
// (dereferences the ServerChoice proc), and ChannelListReply moves it to state 4, so
// the channel list goes last (docs/server_rules.md §2, A-W2-01).
// No ZoneListReply here: the original handler calls the character-select UI
// after filling the zone table; in state 2 that
// object does not exist, the handler throws and the client drops the rest of its receive
// buffer, ChannelListReply included (oracle O1-BUG-1, A-W2-18). The zone list is sent only as
// the answer to ZoneListReq, which the client sends from the select screen.
void WorldService::on_gs_login_req(const net::Message& base) {
  const auto& m = static_cast<const msg::GSLoginReq&>(base);
  const bool ok = session_.logged_in && m.gs_key == config_.rules.gs_key && session_.game_slot >= 0;
  msg::GSLoginReply r;
  r.ok_flag = ok ? 1u : 0u;
  send(game_conn_, r);
  if (!ok) {
    wlogf("GSLogin refused (logged in {}, key {} vs {})", session_.logged_in, m.gs_key, config_.rules.gs_key);
    return;
  }
  session_.gs_logged_in = true;
  send_char_list();
  send_channel_list();
}

// MyCharListNotify + per character UpdateAbilityNotify (outside state 7
// writes the stats into the slot) and ItemListNotify container 5 = equipment preview,
// Equipment is empty until the inventory phase (W3).
void WorldService::send_char_list() {
  msg::MyCharListNotify l;
  const int last = profile_.last_selected_slot;
  l.selected_slot_1based = static_cast<std::uint8_t>(last >= 1 && last <= 4 && profile_.chars[last - 1] ? last : 0);
  l.focus_i32 = 0;
  for (const auto& oc : profile_.chars) {
    if (!oc) continue;
    const CharacterRecord& c = *oc;
    msg::MyCharListNotify::CharsEntry e;
    e.char_id = c.char_id;
    e.slot = static_cast<std::uint8_t>(c.slot);
    e.name = c.name;
    e.level_a = static_cast<std::int16_t>(c.level);
    e.exp_progress_f32 = exp_bar_percent(c.exp_progress);  // percent (A-O1-04)
    e.exp_c = c.grade_exp;
    e.level_d = static_cast<std::int16_t>(c.grade);
    e.gold_e = c.gold;
    e.f8 = static_cast<std::uint32_t>(c.hp);
    e.g = static_cast<std::uint32_t>(c.hp_max);
    l.chars.push_back(std::move(e));
  }
  send(game_conn_, l);
  for (const auto& oc : profile_.chars) {
    if (!oc) continue;
    send_char_ability(*oc);
    send_item_list(*oc, /*equipment_only=*/true);  // container 5 records of this character (W3)
  }
}

void WorldService::send_char_ability(const CharacterRecord& c) {
  msg::UpdateAbilityNotify a;
  a.char_slot = static_cast<std::uint8_t>(c.slot);
  a.strength = static_cast<std::uint16_t>(c.strength);
  a.luck = static_cast<std::uint16_t>(c.luck);
  a.focus_power = static_cast<std::uint16_t>(c.focus_power);
  a.focus_rate = static_cast<std::uint16_t>(c.focus_rate);
  a.equip_capacity = static_cast<std::uint16_t>(c.equip_capacity);
  a.hp = static_cast<std::uint16_t>(c.hp);
  a.hp_max = static_cast<std::uint16_t>(c.hp_max);
  send(game_conn_, a);
}

// ZoneListReply: zone table by id; ids = map indexes (A-W2-07).
void WorldService::send_zone_list() {
  msg::ZoneListReply z;
  for (const MapRule& m : config_.rules.maps) {
    if (!m.enabled) continue;
    msg::ZoneListReply::ZonesEntry e;
    e.id = static_cast<std::int16_t>(m.index);
    e.name = map_name(m.index);
    e.f2 = config_.rules.zone_list_f2;
    z.zones.push_back(std::move(e));
  }
  send(game_conn_, z);
}

void WorldService::on_zone_list_req() { send_zone_list(); }

// ChannelListReply: the channels of THIS map server. The client always loads the map
// of row 0 (MainGame init reads [* 13] and is only ever 0),
// so row 0 carries the slot's map index (A4b §6, A-map-1).
void WorldService::send_channel_list() {
  msg::ChannelListReply c;
  const int map = session_.game_slot;
  for (int i = 0; i < config_.rules.channels_per_map; ++i) {
    msg::ChannelListReply::ChannelsEntry e;
    e.channel_id = static_cast<std::int16_t>(WorldRules::channel_id_of(map) + i);
    e.map_index = static_cast<std::int16_t>(map);
    e.name = map_name(map);
    e.load_a = config_.rules.channel_load[0];
    e.load_b = config_.rules.channel_load[1];
    e.load_c = config_.rules.channel_load[2];
    c.channels.push_back(std::move(e));
  }
  send(game_conn_, c);
}

// 0 = valid; else the CharCreateReply status (A-W2-08).
int WorldService::validate_new_name(const std::string& name) const {
  const int n = static_cast<int>(name.size());
  if (n < config_.rules.name_min_bytes || n > config_.rules.name_max_bytes) return kCreateInvalidName;
  for (const char ch : name) {
    const auto b = static_cast<unsigned char>(ch);
    // ASCII letters and digits, or cp949 double-byte characters (lead/trail bytes >= 0x80
    // are accepted; trail bytes 0x41..0x5A/0x61..0x7A are letters anyway).
    if (b >= 0x80) continue;
    if (!std::isalnum(b)) return kCreateInvalidName;
  }
  for (const auto& c : profile_.chars) {
    if (c && same_name(c->name, name)) return kCreateNameTaken;
  }
  return -1;
}

int WorldService::check_new_character(int slot, const std::string& name) const {
  const auto& avatars = config_.rules.playable_avatars;
  bool avatar_ok = std::find(avatars.begin(), avatars.end(), slot) != avatars.end() && slot >= 1 && slot <= 4;
  if (avatar_ok && config_.data && config_.data->items.characters.find(static_cast<std::uint16_t>(slot)) == nullptr)
    avatar_ok = false;  // CHARACTER.FOB must know the avatar
  if (!session_.gs_logged_in || !avatar_ok) return kCreateInvalidName;  // no "bad avatar" text; 0 = msg 6
  if (profile_.chars[static_cast<std::size_t>(slot - 1)]) return kCreateSlotTaken;  // msg 0x51
  return validate_new_name(name);
}

// CharCreateReq {avatar slot 1..4, name, string} (sent with limiter slot 1).
void WorldService::on_char_create_req(const net::Message& base) {
  const auto& m = static_cast<const msg::CharCreateReq&>(base);
  const int slot = m.avatar_slot_1to4;
  int status = check_new_character(slot, m.name);
  // L5 (A-L5-06): an avatar with a cash unlock needs it first (the Kinyo frame's purchase).
  if (status < 0 && !cash_->avatar_creatable(slot)) status = kCreateInvalidName;
  if (status < 0) status = kCreateOk;
  msg::CharCreateReply r;
  r.status = static_cast<std::uint8_t>(status);
  send(game_conn_, r);
  if (status != kCreateOk) {
    wlogf("CharCreate refused: slot {}, status {}", slot, status);
    return;
  }
  make_character(slot, m.name);
}

void WorldService::make_character(int slot, const std::string& name) {
  const StartCharacter& st = config_.rules.start;
  CharacterRecord c;
  c.char_id = profile_.next_char_id++;
  c.slot = slot;
  c.name = name;
  c.level = st.level;
  c.grade = st.grade;
  c.exp = st.exp;
  c.exp_progress = 0.0f;
  c.grade_exp = st.grade_exp;
  c.gold = st.gold;
  c.second_currency = st.second_currency;
  c.strength = st.strength;
  c.luck = st.luck;
  c.focus_power = st.focus_power;
  c.focus_rate = st.focus_rate;
  c.equip_capacity = st.equip_capacity;
  c.hp = st.hp;
  c.hp_max = st.hp_max;
  c.created = static_cast<std::uint32_t>(now());
  give_starter_kit(c);  // W3, A-W3-01
  profile_.chars[static_cast<std::size_t>(slot - 1)] = c;
  save();
  wlogf("character created: '{}' slot {} id {}", text::cp949_to_utf8(c.name), c.slot, c.char_id);

  msg::CharCreateNotify n;
  n.char_id = c.char_id;
  n.slot_1to4 = static_cast<std::uint8_t>(c.slot);
  n.name = c.name;
  n.level_a = static_cast<std::int16_t>(c.level);
  n.level_b = static_cast<std::int16_t>(c.grade);
  n.c = static_cast<std::uint32_t>(c.hp);
  n.d = static_cast<std::uint32_t>(c.hp_max);
  send(game_conn_, n);
  send_char_ability(c);
  send_item_list(c, /*equipment_only=*/true);  // W3: the new character's worn starter kit (A-W3-01)
}

// CharDeleteReq {name} -> CharDeleteReply {1, name} (handler matches by _stricmp).
void WorldService::on_char_delete_req(const net::Message& base) {
  const auto& m = static_cast<const msg::CharDeleteReq&>(base);
  msg::CharDeleteReply r;
  r.status = 0;
  r.name = m.name;
  for (auto& c : profile_.chars) {
    if (c && same_name(c->name, m.name)) {
      if (profile_.last_selected_slot == c->slot) profile_.last_selected_slot = 0;
      wlogf("character deleted: '{}' slot {}", text::cp949_to_utf8(c->name), c->slot);
      c.reset();
      r.status = 1;
      save();
      break;
    }
  }
  send(game_conn_, r);
}

// CharSelectReq {name} -> CharSelectReply {1, name}; the client then sends ZoneJoinReq itself.
void WorldService::on_char_select_req(const net::Message& base) {
  const auto& m = static_cast<const msg::CharSelectReq&>(base);
  msg::CharSelectReply r;
  r.status = 0;
  r.name = m.name;
  if (session_.gs_logged_in) {
    for (const auto& c : profile_.chars) {
      if (c && same_name(c->name, m.name)) {
        session_.selected_slot = c->slot;
        profile_.last_selected_slot = c->slot;
        r.status = 1;
        r.name = c->name;
        save();
        break;
      }
    }
  }
  send(game_conn_, r);
  if (r.status == 1) aquarium_->on_char_selected();  // L1b: AquaListNotify (docs/aquarium_rules.md §2)
}

// ZoneJoinReq {channel_id, zone id} -> ZoneJoinReply {1, object id, spawn x, z, char slot},
// then the world-entry pushes (R03 §5 step 21).
void WorldService::on_zone_join_req(const net::Message& base) {
  const auto& m = static_cast<const msg::ZoneJoinReq&>(base);
  CharacterRecord* c = selected();
  const int map = WorldRules::map_of_channel(m.channel_id);
  const MapRule* rule = config_.rules.map(map);
  msg::ZoneJoinReply r;
  if (!c || !rule || !rule->enabled || map != session_.game_slot) {
    r.status = 0;  // the client ignores other statuses (default case)
    wlogf("ZoneJoin refused: channel {} (map {}), selected slot {}", m.channel_id, map, session_.selected_slot);
    send(game_conn_, r);
    return;
  }
  if (config_.rules.enforce_map_min_level && c->level < rule->min_level) {
    r.status = 5;  // "Invalid level" (msg 0x4E)
    wlogf("ZoneJoin refused: level {} below {} on map {}", c->level, rule->min_level, map);
    send(game_conn_, r);
    return;
  }
  session_.in_zone = true;
  session_.map_index = map;
  session_.object_id = config_.rules.object_id_base + static_cast<std::int32_t>(c->char_id);
  session_.pos_x = rule->spawn_x;
  session_.pos_z = rule->spawn_z;
  c->last_map = map;
  cash_->enter_zone();  // L5: effects/rentals that ended offline, the exp bonus
  save();
  r.status = 1;
  r.my_object_id = session_.object_id;
  r.spawn_x = rule->spawn_x;
  r.spawn_z = rule->spawn_z;
  r.char_slot_1to4 = static_cast<std::uint8_t>(c->slot);
  send(game_conn_, r);
  fishing_->enter_zone(map, session_.object_id);  // W4
  wlogf("'{}' joined map {} ({}) as object {}", text::cp949_to_utf8(c->name), map, map_name(map), session_.object_id);
  send_world_entry(*c);
  cook_enter_zone(*c);  // L3: map data for the range checks; a pending reward is shown again
  presence_enter(*c);  // L6: AddPC of the bots / other players (after the world-entry pushes)
  tournament_->enter_zone(map);  // L4: the hosted room of a tournament map is announced
}

// The pushes after ZoneJoinReply (none of them has a request class, R03 §5).
void WorldService::send_world_entry(const CharacterRecord& c) {
  const std::time_t t = now();
  std::tm tm{};
  localtime_s(&tm, &t);
  msg::GameTimeNotify gt;
  gt.hour = static_cast<std::uint8_t>(tm.tm_hour);
  gt.minute = static_cast<std::uint8_t>(tm.tm_min);
  send(game_conn_, gt);

  msg::WeatherNotify w;
  w.kind_1_or_3 = config_.rules.weather_kind;
  w.value = config_.rules.weather_value;
  send(game_conn_, w);

  send_char_ability(c);  // in state 7: player stats and HP (the only source of HP)

  msg::InvenSizeNotify inv;
  inv.bag1 = config_.rules.bag1;
  inv.bag2 = config_.rules.bag2;
  inv.bag3 = config_.rules.keep_net;
  inv.fishbag = config_.rules.aqua_fish;
  inv.aquabag = config_.rules.bag4;
  inv.f5 = config_.rules.f952c;
  send(game_conn_, inv);

  send_item_list(c, /*equipment_only=*/false);  // containers 1, 2, 4, 5, 6, 7 (W3)
  send_fish_list(c);                            // keep-net (3); aquarium fish (10) later
  send(game_conn_, cash_->function_list(c));    // timed effects (L5)
  send(game_conn_, quests_->quest_list(c));     // (L2: {id, start, state} per quest)
  send(game_conn_, fishing_->catalog_list(c));  // (W4: registered catalog entries)

  send_gold(c);  // CharCreateNotify carries no gold (A-W2-02)
}

// ZoneExitReq -> ZoneExitReply 1 (handler is ported with the aquarium/G3 phases).
void WorldService::on_zone_exit_req() {
  msg::ZoneExitReply r;
  r.status = session_.in_zone ? 1 : 0;
  presence_leave();  // L6
  tournament_->leave_zone();  // L4
  session_.in_zone = false;
  fishing_->leave_zone();
  cook_leave_zone();  // L3
  send(game_conn_, r);
}

// CheckOutReq (no body) -> CheckOutReply {1} (FIX2; client handler). The
// client leaves this map server for Map Select (select screen "Back", the system menus' MAP
// MOVE in states 4, 5 and 7): the session on this server ends - zone, seat, presence,
// tournament room, bait/cooking - and the character list is sent again on the next GSLogin.
// The game link stays up: the original client does not close it either (only frees
// the limiter slot); its next Map Select tile replaces it (connect_game). Status 0 when the
// client never logged in on this server (A-FIX2-02).
void WorldService::on_check_out_req() {
  msg::CheckOutReply r;
  r.status = session_.gs_logged_in ? 1 : 0;
  const int slot = session_.game_slot;
  presence_leave();           // L6
  tournament_->leave_zone();  // L4
  fishing_->leave_zone();     // W4
  cook_leave_zone();          // L3
  if (session_.gs_logged_in) save();
  session_ = Session{session_.logged_in, session_.checked_in, session_.account};
  send(game_conn_, r);
  wlogf("CheckOut from map server slot {}: status {}", slot, r.status);
}

// --------------------------------------------------------------------------- state

nlohmann::json WorldService::state_json() const {
  using nlohmann::json;
  json chars = json::array();
  for (const auto& c : profile_.chars) {
    if (c) chars.push_back(c->to_json());
  }
  const CharacterRecord* sel = selected();
  json j;
  j["session"] = {{"logged_in", session_.logged_in},       {"checked_in", session_.checked_in},
                  {"game_slot", session_.game_slot},       {"map_index", session_.map_index},
                  {"gs_logged_in", session_.gs_logged_in}, {"selected_slot", session_.selected_slot},
                  {"in_zone", session_.in_zone},           {"object_id", session_.object_id}};
  j["char"] = sel ? sel->to_json() : json(nullptr);
  j["fishing"] = fishing_->state_json();                                      // W4
  j["cash"] = cash_->state_json();                                            // L5
  j["aquarium"] = aquarium_->state_json();                                    // L1b
  j["presence"] = presence_->state_json();                                    // L6
  j["bots"] = bots_->state_json();                                            // L6
  j["quests"] = quests_->state_json();                                        // L2
  j["cooking"] = cook_state_json();                                           // L3
  j["tournament"] = tournament_->state_json();                                // L4
  j["chars"] = chars;
  j["player"] = {{"map", session_.map_index}, {"pos", json::array({session_.pos_x, session_.pos_z})}};
  j["profile"] = {{"file", text::wide_to_utf8(config_.save_file.wstring())}, {"saves", saves_}};
  return j;
}

}  // namespace fc::world
