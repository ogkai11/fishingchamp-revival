#include "world/fishing.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "engine/assets/flm.h"
#include "engine/assets/vfs.h"
#include "engine/core/log.h"
#include "world/catch_map.h"
#include "world/progression.h"
#include "world/rules.h"

namespace fc::world {

namespace msg = fc::net::msg;

namespace {

template <class... Args>
void flog(std::format_string<Args...> fmt, Args&&... args) {
  fc::log::line("[world] " + std::format(fmt, std::forward<Args>(args)...));
}

const char* phase_name(FishingService::Phase p) {
  switch (p) {
    case FishingService::Phase::kIdle: return "idle";
    case FishingService::Phase::kWaiting: return "waiting";
    case FishingService::Phase::kBite: return "bite";
    case FishingService::Phase::kFight: return "fight";
  }
  return "?";
}

// TakeChairReply statuses the client handles.
constexpr std::uint8_t kChairRefused = 0;  // GAMEIN 0x15 "This seat is already taken."
constexpr std::uint8_t kChairOk = 1;
constexpr std::uint8_t kChairGear = 4;     // the client names the missing bait/float/hook itself

// FightingFinishReply statuses.
constexpr std::uint8_t kFinishCaught = 1;
// A lost fight (A-G4B-01, coordinator decision): 0 = the fish got away, the avatar stays seated
// (fight reset, sounds, LOSE effect 0xD); 2 = the rod broke, the avatar stands up (S7,
// effect 0x18, fish-god count frame 0x2082150 hidden). 0 is also the answer to a finish without
// a fight (the client then only resets its fight state).
constexpr std::uint8_t kFinishEscaped = 0;
constexpr std::uint8_t kFinishRodBroken = 2;
constexpr std::uint8_t kFinishInvalid = 0;

constexpr std::uint8_t kKeepNetContainer = 3;

// FIX7: the cast clips' landing time, (landing frame - clip start frame) / 30, from
// FishingCore (index style + char_type * 4) and the clip ranges of C0x_0001.i3d:
//   C01 PC001 10..262 land 190, PC002 10..300 land 190, PC003 10..261 land 55
//   C02 PC001 620..870 land 764, PC002 620..900 land 200 (*), PC003 10..89 land 45
//   C03 PC001 120..355 land 200, PC002 120..370 land 200, PC003 80..120 land 70 (*)
//   C04 PC001 10..260 land 160, PC002 10..260 land 160, PC003 10..260 land 46
// Motion 11 (PC004, the boss / costume 0x1E cast, style 3 too): C01..C04 PC004 start at 10, land
// at 55 / 45 / 70 / 46.
// (*) a landing frame before the clip's first frame: the client's flag is set at once although
// the cork is still in the air. ASSUMPTION A-FIX7-02: the world then uses the body's PC001 time
// (C02 PC002) or the clip's end (C03 PC003), so the bite still waits for the visible landing.
constexpr double kCastFlight[4][4] = {
    {180.0 / 30, 180.0 / 30, 45.0 / 30, 45.0 / 30},   // C01: motion 8, 9, 10, 11
    {144.0 / 30, 144.0 / 30, 35.0 / 30, 35.0 / 30},   // C02
    {80.0 / 30, 80.0 / 30, 40.0 / 30, 60.0 / 30},     // C03
    {150.0 / 30, 150.0 / 30, 36.0 / 30, 36.0 / 30}};  // C04

}  // namespace

double cast_flight_s(int body, int motion) {
  if (body < 1 || body > 4) body = 1;  // C01 has the longest cast (6 s)
  const auto& row = kCastFlight[body - 1];
  if (motion >= 8 && motion <= 11) return row[motion - 8];
  return std::max(row[0], row[1]);
}

// ASSUMPTION A-FIX7-01 (offline decision, the original server's value is not in the client):
// wait = min + (max - min) * clamp(0.5 u + 0.3 (bait does not attract the fish) + 0.2 (1 - share)).
// With bite_delay_s [5, 15] and the real pools (world.fishing_sim): 6.3-15 s, mean ~9.2 s with a
// matching bait and ~12.3 s without.
double bite_wait_s(const FishingRules& r, double u, bool bait_matched, double share) {
  const double lo = r.bite_delay_min_s, hi = r.bite_delay_max_s;
  const double x = 0.5 * std::clamp(u, 0.0, 1.0) + (bait_matched ? 0.0 : 0.3) + 0.2 * (1.0 - std::clamp(share, 0.0, 1.0));
  return lo + (hi - lo) * std::clamp(x, 0.0, 1.0);
}

SeatSource flm_seat_source(const assets::Vfs& vfs) {
  return [&vfs](int map) -> std::optional<std::vector<SeatInfo>> {
    if (map < 0 || map >= assets::kMapCount) return std::nullopt;
    std::vector<std::uint8_t> bytes;
    std::string error;
    const std::string path = std::string(assets::kMapDir) + assets::kMapFiles[map];
    assets::FlmMap flm;
    if (!vfs.read_loose(path, bytes, error) || !assets::load_flm(bytes, flm, error)) {
      flog("seats of map {}: {}", map, error);
      return std::nullopt;
    }
    std::vector<SeatInfo> seats;
    for (const assets::FlmChair& c : flm.chairs) seats.push_back(SeatInfo{c.seat, c.position.x, c.position.y, c.position.z});
    return seats;
  };
}

GearState InventoryGear::gear(const CharacterRecord& c) const {
  const Inventory& inv = c.inventory;
  GearState g;
  const auto& rod = inv.equipment(kEquipRod);
  const auto& bait = inv.equipment(kEquipBait);
  g.rod = rod.has_value();
  g.rod_durability = rod ? static_cast<int>(rod->durability) : 0;
  g.bait = bait.has_value() && bait->count >= 1;
  g.bait_count = bait ? bait->count : 0;
  g.bait_code = bait ? static_cast<std::int32_t>(bait->key) : 0;
  g.float_ = inv.equipment(kEquipFloat).has_value();
  g.hook = inv.equipment(kEquipHook).has_value();
  return g;
}

void InventoryGear::consume_bait(CharacterRecord& c) {
  auto& bait = c.inventory.equipment(kEquipBait);
  if (!bait || bait->count < 1) return;
  msg::UsedItemNotify n;
  n.container = static_cast<std::uint8_t>(kEquipment);
  n.slot = static_cast<std::uint8_t>(kEquipBait);
  n.uid = static_cast<std::int32_t>(bait->uid);
  n.item_key = static_cast<std::int32_t>(bait->key);
  bait->count = static_cast<std::uint8_t>(bait->count - 1);
  n.qty = bait->count;
  n.status = 0;
  if (bait->count == 0) {
    n.status = 1;  // the handler zeroes the record: the slot is empty
    bait.reset();
  }
  if (send_) send_(n);
}

FishingService::FishingService(const WorldRules& rules, SpeciesTable species, SeatSource seats, std::uint64_t seed,
                               FishingHost host)
    : rules_(rules),
      species_(std::move(species)),
      seat_source_(std::move(seats)),
      rng_(seed),
      host_(std::move(host)),
      starter_(rules.fishing.starter_bait_code) {
  if (!species_.empty()) {
    for (const std::string& p : validate_pools(rules_.fishing, species_)) flog("fishing rules: {}", p);
  }
}

const FishingRules& FishingService::rules_fishing() const { return rules_.fishing; }
const ProgressionRules& FishingService::rules_progression() const { return rules_.progression; }

void FishingService::send(const net::Message& m) const {
  if (host_.send) host_.send(m);
}

int FishingService::keep_net_capacity() const {
  return std::min<int>(rules_.keep_net, 50);  // player info keeps 50 entries
}

const std::optional<std::vector<SeatInfo>>& FishingService::seats_of(int map) {
  auto it = seat_cache_.find(map);
  if (it == seat_cache_.end()) {
    std::optional<std::vector<SeatInfo>> seats;
    if (seat_source_) seats = seat_source_(map);
    if (seats) {
      flog("map {}: {} fishing seats", map, seats->size());
    } else {
      flog("map {}: no seat data, seats 0..{} accepted (A-W4-01)", map, rules_.fishing.fallback_seat_count - 1);
    }
    it = seat_cache_.emplace(map, std::move(seats)).first;
  }
  return it->second;
}

float FishingService::hour_now() const {
  if (hour_override_) return *hour_override_;
  const std::time_t t = host_.now ? host_.now() : std::time(nullptr);
  std::tm tm{};
  localtime_s(&tm, &t);
  return static_cast<float>(tm.tm_hour) + static_cast<float>(tm.tm_min) / 60.0f +
         static_cast<float>(tm.tm_sec) / 3600.0f;
}

void FishingService::enter_zone(int map, std::int32_t object_id) {
  leave_zone();
  s_ = Session{};
  s_.map = map;
  s_.object_id = object_id;
  if (available()) (void)seats_of(map);
}

void FishingService::free_seat() {
  if (s_.map >= 0 && s_.map < kFishingMaps && s_.seat >= 0) {
    auto& occ = occupied_[static_cast<std::size_t>(s_.map)];
    auto it = occ.find(s_.seat);
    if (it != occ.end() && it->second == s_.object_id) occ.erase(it);
  }
  s_.seat = -1;
  s_.ready = false;
}

// L6 (world/bots.*): the NPC fishers use the same registry, so a bot's chair refuses the player
// (status 0, "This seat is already taken.") and the player's chair is never given to a bot.
std::int32_t FishingService::seat_holder(int map, int seat) const {
  if (map < 0 || map >= kFishingMaps) return 0;
  const auto& occ = occupied_[static_cast<std::size_t>(map)];
  auto it = occ.find(seat);
  return it == occ.end() ? 0 : it->second;
}

bool FishingService::claim_seat(int map, int seat, std::int32_t object_id) {
  if (map < 0 || map >= kFishingMaps || object_id == 0) return false;
  auto& occ = occupied_[static_cast<std::size_t>(map)];
  auto it = occ.find(seat);
  if (it != occ.end()) return it->second == object_id;
  occ[seat] = object_id;
  return true;
}

void FishingService::release_seat(int map, int seat, std::int32_t object_id) {
  if (map < 0 || map >= kFishingMaps) return;
  auto& occ = occupied_[static_cast<std::size_t>(map)];
  auto it = occ.find(seat);
  if (it != occ.end() && it->second == object_id) occ.erase(it);
}

void FishingService::leave_zone() {
  free_seat();
  reset_cast();
  s_.map = -1;
}

void FishingService::reset_cast() {
  s_.phase = Phase::kIdle;
  s_.timer = 0;
  s_.flight_s = s_.wait_s = s_.since_cast_s = 0;
  s_.cast_motion_seen = false;
  s_.bite.reset();
  s_.fight = FightParams{};
}

// --------------------------------------------------------------------------- seat

// TakeChairReq {seat}: the seat must exist on this map, be free and allowed for the level
// (slot 0 seat 0x33 needs level > 99); a rod is needed (else 0, the client's own
// check shows GAMEIN 0x14 first), and bait/float/hook (else 4: the client names the missing one).
void FishingService::on_take_chair(const msg::TakeChairReq& m) {
  msg::TakeChairReply r;
  r.status = kChairRefused;
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  const int seat = m.seat_index;
  auto refuse = [&](std::string_view why) {
    flog("TakeChair {} refused: {}", seat, why);
    send(r);
  };
  if (!available()) return refuse("fishing is not available (no FISH table)");
  if (!c || s_.map < 0) return refuse("not in a zone");
  if (s_.seat >= 0) {
    if (s_.seat == seat) {
      r.status = kChairOk;  // the same seat again: still seated
      send(r);
      return;
    }
    return refuse(std::format("already on seat {}", s_.seat));
  }
  const auto& seats = seats_of(s_.map);
  const int count = seats ? static_cast<int>(seats->size()) : rules_.fishing.fallback_seat_count;
  if (seat < 0 || seat >= count) return refuse(std::format("no seat {} on map {} ({} seats)", seat, s_.map, count));
  const auto& occ = occupied_[static_cast<std::size_t>(s_.map)];
  if (auto it = occ.find(seat); it != occ.end() && it->second != s_.object_id) return refuse("seat taken");
  const int min_level = rules_.fishing.seat_min_level(s_.map, seat);
  if (c->level < min_level) return refuse(std::format("level {} below {}", c->level, min_level));
  const GearState g = gear_->gear(*c);
  if (!g.rod) return refuse("no fishing rod");
  if (!g.bait || !g.float_ || !g.hook) {
    r.status = kChairGear;
    flog("TakeChair {}: bait/float/hook missing (status 4)", seat);
    send(r);
    return;
  }
  occupied_[static_cast<std::size_t>(s_.map)][seat] = s_.object_id;
  s_.seat = seat;
  s_.ready = false;
  reset_cast();
  r.status = kChairOk;
  send(r);
  flog("object {} sits on seat {} of map {}", s_.object_id, seat, s_.map);
}

// RiseChairReq -> RiseChairNotify {object id, seat}; the handler finds the
// chair whose seat number is the notify's byte and stands the avatar there (A-G3-06).
void FishingService::on_rise_chair() {
  const int seat = s_.seat;
  if (seat >= 0) flog("object {} rises from seat {}", s_.object_id, seat);
  free_seat();
  reset_cast();
  msg::RiseChairNotify n;
  n.object_id = s_.object_id;
  n.flag = static_cast<std::uint8_t>(seat >= 0 ? seat : 0);
  send(n);
}

// FishingReadyReq (sent by S2 begin) -> FishingReadyNotify {object id}, or
// ErrorNotify {0} "tools not ready" when the kit is incomplete or the rod is broken.
void FishingService::on_fishing_ready() {
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  bool ok = available() && c && s_.seat >= 0;
  if (ok) {
    const GearState g = gear_->gear(*c);
    ok = g.complete() && g.rod_durability > 0;
  }
  if (!ok) {
    flog("FishingReady refused (seat {}, kit incomplete or not seated)", s_.seat);
    msg::ErrorNotify e;
    e.error_code = 0;
    send(e);
    return;
  }
  s_.ready = true;
  msg::FishingReadyNotify n;
  n.object_id = s_.object_id;
  send(n);
}

// --------------------------------------------------------------------------- cast and bite

// ThrowCorkReq {x, z, power}: seated and ready, no cast running, sane numbers, the cork within
// reach of the seat, room in the keep-net (GAMEIN 0x1E), a usable rod and bait. Nothing is used
// yet; the bite (species, length, delay) is decided now from the map pool, the bait and the hour.
void FishingService::on_throw_cork(const msg::ThrowCorkReq& m) {
  msg::ThrowCorkReply r;
  r.status = 0;  // the client does nothing on other statuses
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  auto refuse = [&](std::string_view why) {
    flog("ThrowCork refused: {}", why);
    send(r);
  };
  if (!available() || !c) return refuse("no character / fishing unavailable");
  if (s_.seat < 0) return refuse("not seated");
  if (!s_.ready) return refuse("not ready (no FishingReadyReq)");
  if (s_.phase != Phase::kIdle) return refuse(std::format("a cast is running ({})", phase_name(s_.phase)));
  if (!std::isfinite(m.cast_x) || !std::isfinite(m.cast_z) || !std::isfinite(m.power) || !(m.power > 0.0f)) {
    return refuse("bad cast values");
  }
  const auto& seats = seats_of(s_.map);
  if (seats && s_.seat < static_cast<int>(seats->size())) {
    const SeatInfo& si = (*seats)[static_cast<std::size_t>(s_.seat)];
    const double d = std::hypot(static_cast<double>(m.cast_x) - si.x, static_cast<double>(m.cast_z) - si.z);
    if (d > rules_.fishing.max_cast_distance) return refuse(std::format("cork {:.1f} from the seat", d));
  }
  if (host_.check_cast) {  // W3: kit, rod durability, keep-net room (order)
    if (const int why = host_.check_cast(); why != 0) return refuse(std::format("check_cast: GAMEIN 0x{:X}", why));
  }
  if (c->inventory.keep_net_count() >= keep_net_capacity()) return refuse("keep-net full (GAMEIN 0x1E)");
  const GearState g = gear_->gear(*c);
  if (!g.complete() || g.rod_durability < 1 || g.bait_count == 0) return refuse("rod broken or no bait");
  const float hour = hour_now();
  auto bite = roll_bite(rules_.fishing, species_, s_.map, c->level, g.bait_code, hour, rng_);
  if (!bite) return refuse(std::format("no fish bites on map {} (empty pool)", s_.map));
  s_.bite = bite;
  s_.phase = Phase::kWaiting;
  // FIX7: the bite comes after the cork has landed (the cast clip's flight, fixed by the cast
  // motion the client sends next) plus a wait that depends on the bait and the pool (A-FIX7-01).
  {
    const auto weights = pool_weights(rules_.fishing, species_, s_.map, c->level, g.bait_code, hour);
    double total = 0, mine = 0;
    for (const auto& [id, w] : weights) {
      total += w;
      if (id == bite->fish_id) mine += w;
    }
    bool matched = false;
    for (const BaitRule& b : rules_.fishing.bait_rules) {
      if (g.bait_code == 0 || !(b.multiplier > 1.0)) continue;
      if (std::find(b.bait_codes.begin(), b.bait_codes.end(), g.bait_code) == b.bait_codes.end()) continue;
      if (std::find(b.fish.begin(), b.fish.end(), bite->fish_id) != b.fish.end()) matched = true;
    }
    const double span = rules_.fishing.bite_delay_max_s - rules_.fishing.bite_delay_min_s;
    const double u = span > 0.0 ? (bite->delay_s - rules_.fishing.bite_delay_min_s) / span : 0.0;
    s_.wait_s = bite_wait_s(rules_.fishing, u, matched, total > 0.0 ? mine / total : 1.0);
    s_.body = c->slot;
    s_.flight_s = cast_flight_s(s_.body, 0);
    s_.cast_motion_seen = false;
    s_.since_cast_s = 0;
    s_.timer = s_.flight_s + s_.wait_s;
    flog("cast: fish {} ({}), cork flight {:.2f} s + wait {:.2f} s (bait {}, share {:.2f})", bite->fish_id,
         matched ? "bait match" : "no bait match", s_.flight_s, s_.wait_s, g.bait_code, total > 0.0 ? mine / total : 1.0);
  }
  s_.cast_x = m.cast_x;
  s_.cast_z = m.cast_z;
  s_.level_at_bite = c->level;
  r.status = 1;
  send(r);
  if (rules_.fishing.consume_bait) gear_->consume_bait(*c);  // A-W4-10: one bait per cast
}

void FishingService::on_motion(int motion) {
  if (s_.phase != Phase::kWaiting || s_.cast_motion_seen || motion < 8 || motion > 11) return;
  s_.cast_motion_seen = true;
  s_.flight_s = cast_flight_s(s_.body, motion);
  s_.timer = s_.flight_s + s_.wait_s - s_.since_cast_s;
}

void FishingService::tick(float dt) {
  regen_hp(dt);  // FIX5
  if (s_.phase == Phase::kWaiting) {
    s_.since_cast_s += dt;
    s_.timer = s_.flight_s + s_.wait_s - s_.since_cast_s;
    if (s_.timer <= 0.0 && s_.bite) {
      flog("bite after {:.2f} s (cork flight {:.2f} s + wait {:.2f} s)", s_.since_cast_s, s_.flight_s, s_.wait_s);
      msg::BiteFishNotify b;
      b.object_id = s_.object_id;
      b.bite_pattern_u32 = 0;  // `a`: not used
      b.fish_id = s_.bite->fish_id;
      b.size_factor_f32 = s_.bite->length_cm;  // the length in cm
      send(b);
      s_.phase = Phase::kBite;
      s_.timer = rules_.fishing.bite_window_s;
    }
  } else if (s_.phase == Phase::kFight) {
    s_.fight_s += dt;  // FIX4: the fight length for the log
  } else if (s_.phase == Phase::kBite) {
    s_.timer -= dt;
    if (s_.timer <= 0.0) {
      flog("bite of fish {} expired without a strike", s_.bite ? s_.bite->fish_id : 0u);
      reset_cast();
    }
  }
}

// StrikeFishTrade {object id, flag}: sends flag 1 for a hook set (result 2) and flag 0
// for a miss or a late strike (result 3; the client returns to S2 by itself). Without a bite it
// is ignored (PLAN W4).
void FishingService::on_strike(const msg::StrikeFishTrade& m) {
  if (m.object_id != s_.object_id) {
    flog("StrikeFishTrade for object {} ignored (mine is {})", m.object_id, s_.object_id);
    return;
  }
  if (s_.phase != Phase::kBite || !s_.bite) {
    flog("StrikeFishTrade without a bite ignored ({})", phase_name(s_.phase));
    return;
  }
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (!c) return;
  if (m.strike_flag == 0) {
    ++c->fishing.strikes_missed;
    flog("strike missed (fish {})", s_.bite->fish_id);
    reset_cast();
    if (host_.save) host_.save();
    return;
  }
  const SpeciesInfo& sp = *species_.find(s_.bite->fish_id);
  s_.fight = fight_params(rules_.fishing, sp, s_.bite->length_cm, c->level, c->hp);
  s_.phase = Phase::kFight;
  s_.fight_s = 0;
  msg::StrikeFishReply r;
  r.fish_id = s_.bite->fish_id;
  r.size_factor_f32 = s_.bite->length_cm;
  r.gauge_a_u16 = static_cast<std::int16_t>(s_.fight.gauge_a);
  r.gauge_b_i32 = s_.fight.gauge_b;
  r.p0 = static_cast<std::int16_t>(s_.fight.p0);  // the handler reads p0..p3 as u16
  r.p1 = static_cast<std::int16_t>(s_.fight.p1);
  r.p2 = static_cast<std::int16_t>(s_.fight.p2);
  r.p3 = static_cast<std::int16_t>(s_.fight.p3);
  r.p4 = static_cast<std::uint16_t>(s_.fight.p4);
  r.flag = s_.fight.flag;
  send(r);
}

// FIX5 (A-FIX5-03): the client's HP regeneration (FLMyAvatar update with no fight
// running: +1 HP per 0.4 s, the residual dropped at every step), mirrored while the character is
// in a zone, so StrikeFishReply's p4 matches the HP the client shows.
void FishingService::regen_hp(float dt) {
  if (s_.map < 0 || s_.phase == Phase::kFight) return;
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (!c) return;
  hp_regen_t_ += dt;
  if (kHpRegenPeriodS <= hp_regen_t_) {
    hp_regen_t_ = 0;
    if (c->hp < c->hp_max) c->hp = std::min(c->hp + kHpRegenAmount, c->hp_max);
  }
}

// --------------------------------------------------------------------------- result

void FishingService::on_fighting_finish(const msg::FightingFinishReq& m) {
  msg::FightingFinishReply r;
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  if (!c || s_.phase != Phase::kFight || !s_.bite) {
    flog("FightingFinishReq without a fight ({})", phase_name(s_.phase));
    r.status = kFinishInvalid;
    send(r);
    return;
  }
  const BiteDecision bite = *s_.bite;
  // FIX4: the fight length (world tick time since StrikeFishReply, so it includes the client's hook
  // clip S5 before the fight HUD) and the parameters, to measure the balance (A-FIX4-01).
  flog("fight finished (fish {} {:.2f}cm, level {}): result {} after {:.2f} s (StrikeFishReply -> FightingFinishReq); "
       "p0 {} p1 {} p2 {} p3 {} p4 {}, client distance {:.0f}, gains {}",
       bite.fish_id, bite.length_cm, c->level, m.result, s_.fight_s, s_.fight.p0, s_.fight.p1, s_.fight.p2,
       s_.fight.p3, s_.fight.p4, s_.fight.distance, m.ftol_u32);
  // The 5 stats and their xor are only an integrity check.
  const auto xr = static_cast<std::int16_t>(m.s0 ^ m.s1 ^ m.s2 ^ m.s3 ^ static_cast<std::int16_t>(m.s4));
  if (xr != m.xor_checksum) flog("FightingFinishReq checksum {} != {} (ignored)", m.xor_checksum, xr);
  // L5 (A-L5-04): the fight drains HP on the client; its HP becomes the server's,
  // so HP items see the same number the client checks ("HP is already full").
  // FIX5 (A-FIX5-01): the line HP is the HP, so a lost fight can report 0 (the line snapped,
  // sets the HP to the empty slot 4). A won fight always leaves HP > 0; a 0 there is a
  // rule test's all-zero stats and is ignored.
  if (m.s4 > 0 || m.result != 1) c->hp = std::clamp<int>(static_cast<std::int16_t>(m.s4), 0, c->hp_max);
  hp_regen_t_ = 0;
  const bool same_fish = m.fish_or_monster_id == bite.fish_id;
  if (m.result != 1 || !same_fish) {
    if (!same_fish) flog("FightingFinishReq for fish {} but fish {} was on the hook: lost", m.fish_or_monster_id, bite.fish_id);
    ++c->fishing.fights_lost;
    reset_cast();
    // G4b (A-G4B-01): the strain wears the rod; only a rod that breaks now makes the avatar stand.
    const int wear = rules_.rod_wear_per_lost_fight;
    const int dur = host_.rod_durability ? host_.rod_durability() : -1;
    const bool broken = wear > 0 && dur > 0 && dur <= wear;
    if (host_.save) host_.save();
    r.status = broken ? kFinishRodBroken : kFinishEscaped;
    send(r);
    flog("fight lost (fish {}): {}", bite.fish_id, broken ? "the rod broke, status 2" : "the fish got away, status 0");
    if (host_.wear_rod && wear > 0 && dur > 0) host_.wear_rod(wear);
    return;
  }

  // A catch.
  const SpeciesInfo& sp = *species_.find(bite.fish_id);
  const std::time_t now = host_.now ? host_.now() : std::time(nullptr);
  FishingProgress& fp = c->fishing;
  const auto caught_time = static_cast<std::uint32_t>(now);
  // L11 (A-L11-01): the record carries the map of the catch; the sell price (catch_value) is
  // computed again when the fish is sold. It is only used here for the "catch_gold" switch.
  const std::uint32_t value = catch_value(rules_.fishing, sp, bite.length_cm);
  const std::int32_t caught_map = s_.map >= 0 && s_.map < kFishingMaps ? s_.map : 0;
  // W3's keep-net (container 3); a full keep-net cannot happen here: the cast was refused.
  int slot = -1;
  if (host_.add_fish) {
    slot = host_.add_fish(bite.fish_id, bite.length_cm, caught_time, caught_map);
  } else {
    FishInstance fi;
    fi.uid = fp.catches + 1;
    fi.fish_id = bite.fish_id;
    fi.length_cm = bite.length_cm;
    fi.caught_time = caught_time;
    fi.caught_map = caught_map;
    slot = c->inventory.add_fish(fi, keep_net_capacity());
  }
  ++fp.catches;
  SpeciesRecord& rec = fp.species[bite.fish_id];
  const bool first_catch = rec.count == 0;
  if (first_catch) rec.first_caught = caught_time;
  ++rec.count;
  if (bite.length_cm > rec.best_length_cm) {
    rec.best_length_cm = bite.length_cm;
    rec.best_time = caught_time;
  }
  if (!fp.best_fish || bite.length_cm > fp.best_fish->length_cm) {
    fp.best_fish = BestFish{bite.fish_id, bite.length_cm, caught_time};
  }

  if (rules_.fishing.catch_gold_value) c->gold += static_cast<std::int32_t>(value);  // A-W4-03 switch
  std::uint32_t exp = fish_catch_exp(sp.f5105, sp.f5107, bite.length_cm, exp_bonus_);  // = the client's line
  if (first_catch) exp += rules_.fishing.first_catch_bonus_exp;
  const ExpGain g = add_exp(rules_.progression, c->exp, c->level, exp);
  c->exp = g.new_exp;
  c->level = g.new_level;
  c->exp_progress = g.progress;
  gear_->on_catch(*c);
  reset_cast();
  if (host_.save) host_.save();
  flog("caught fish {} ({}) {:.2f}cm on map {}: value {}, exp +{} -> {} (level {}){}", bite.fish_id, sp.name,
       bite.length_cm, caught_map, value, exp, c->exp, c->level, first_catch ? ", first catch" : "");

  r.status = kFinishCaught;
  r.at_0c = bite.fish_id;              // fish id
  r.at_10 = bite.length_cm;            // length cm
  r.at_14 = caught_time;
  r.at_18 = static_cast<std::uint32_t>(caught_map);  // map of the catch (keep-net, A-L11-01)
  r.at_1c = slot >= 0 ? kKeepNetContainer : 0;  // 3 = keep-net (adds it)
  r.at_1d = static_cast<std::uint8_t>(slot < 0 ? 0 : slot);
  r.has_item = 0;                      // reward item key: no popup
  r.item_key = 0;
  send(r);

  msg::UpdateGoldNotify gold;  // unchanged unless catch_gold = "value" (A-W4-03)
  gold.gold = c->gold;
  gold.second_currency = c->second_currency;
  send(gold);

  msg::UpdateExpNotify e;  // kind 0: total, bar
  e.kind_0_exp_1_grade_exp = 0;
  e.f1 = 0;
  e.value = c->exp;
  e.progress_f32 = exp_bar_percent(c->exp_progress);  // percent on the wire (A-O1-04)
  send(e);

  for (int lv : g.levels_reached) {  // kind 0: sound 6, level, effects 8/9
    msg::LevelUpNotify l;
    l.kind_0_level_1_grade = 0;
    l.object_id = s_.object_id;
    l.new_level = static_cast<std::int16_t>(lv);
    send(l);
    flog("level up: {}", lv);
  }
  // W3: the rod wears per catch (ChangeDurabilityNotify, A-W3-08), after the rewards.
  if (host_.wear_rod && rules_.rod_wear_per_catch > 0) host_.wear_rod(rules_.rod_wear_per_catch);
}

// CatalogUpdateReq (from the keep-net UI): {fish id, length, u32, u32, container 3,
// slot}. The fish leaves the keep-net and becomes the species' catalog entry (replacing an older
// one, the client asked first). Reply 1 -> clears the keep-net slot and shows
// the catalog UI 0x2082109.
void FishingService::on_catalog_update(const msg::CatalogUpdateReq& m) {
  msg::CatalogUpdateReply r;
  r.status = 0;
  CharacterRecord* c = host_.character ? host_.character() : nullptr;
  std::vector<std::optional<FishInstance>>* net = c ? &c->inventory.keep_net() : nullptr;
  const FishInstance* f = net && m.f5 < net->size() && (*net)[m.f5] ? &*(*net)[m.f5] : nullptr;
  if (!c || m.f4 != kKeepNetContainer || !f || f->fish_id != m.fish_id) {
    flog("CatalogUpdate refused: container {} slot {} fish {}", m.f4, m.f5, m.fish_id);
    send(r);
    return;
  }
  const FishInstance fish = *f;
  (*net)[m.f5].reset();
  CatalogEntry& e = c->fishing.catalog[fish.fish_id];
  e.fish_id = fish.fish_id;
  e.length_cm = fish.length_cm;
  e.time = fish.caught_time;
  e.caught_map = fish.caught_map;  // catalog (L11)
  if (host_.save) host_.save();
  r.status = 1;
  send(r);
}

// --------------------------------------------------------------------------- pushes and state

msg::CatalogListNotify FishingService::catalog_list(const CharacterRecord& c) const {
  msg::CatalogListNotify l;
  for (const auto& [id, e] : c.fishing.catalog) {
    msg::CatalogListNotify::EntriesEntry r;
    r.fish_id = e.fish_id;
    r.f1 = e.length_cm;
    r.f2 = e.time;
    r.f3 = catch_map_wire(e.caught_map);  // catalog:MapName index (A-L11-01)
    l.entries.push_back(r);
  }
  return l;
}

nlohmann::json FishingService::state_json() const {
  using nlohmann::json;
  json j{{"available", available()},
         {"map", s_.map},
         {"seat", s_.seat},
         {"ready", s_.ready},
         {"phase", phase_name(s_.phase)},
         {"timer", s_.timer},
         {"flight_s", s_.flight_s},
         {"wait_s", s_.wait_s},
         {"since_cast_s", s_.since_cast_s}};
  if (s_.bite) {
    j["bite"] = {{"fish_id", s_.bite->fish_id}, {"length_cm", s_.bite->length_cm}, {"factor", s_.bite->factor}};
  } else {
    j["bite"] = nullptr;
  }
  if (s_.phase == Phase::kFight) {
    j["fight"] = {{"p", json::array({s_.fight.p0, s_.fight.p1, s_.fight.p2, s_.fight.p3, s_.fight.p4})},
                  {"distance", s_.fight.distance}};
  }
  return j;
}

}  // namespace fc::world
