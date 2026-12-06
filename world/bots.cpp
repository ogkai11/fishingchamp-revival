#include "world/bots.h"

#include <algorithm>
#include <cmath>
#include <format>

#include <nlohmann/json.hpp>

#include "engine/assets/flm.h"
#include "engine/assets/vfs.h"
#include "engine/core/log.h"
#include "world/fishing.h"
#include "world/presence.h"
#include "world/rules.h"

namespace fc::world {

namespace {

template <class... Args>
void blog(std::format_string<Args...> fmt, Args&&... args) {
  fc::log::line("[bots] " + std::format(fmt, std::forward<Args>(args)...));
}

// FightingMotionTrade motions the original client sends (senders):
constexpr std::uint8_t kMotionSeatedIdle = 6;    // back in S2 after anim 0x13..0x1A
constexpr std::uint8_t kMotionCastStyle1 = 8;    // aim| > 0.35
constexpr std::uint8_t kMotionCastStyle2 = 9;    // aim| <= 0.35
constexpr std::uint8_t kMotionFloatBob = 0x0D;   // S3 wait, 30% every 15 +- 2 s
constexpr std::uint8_t kMotionReelIn = 0x11;     // cork reeled in without a bite
// the aim angle is clamped to +-0.61 rad (0x3F1C28F6); cast style.
constexpr float kAimLimit = 0.61f;
constexpr double kStyleThreshold = 0.3499999940395355;
// the float-bob timer period 15 + rand() * (1/32767) * 4 - 2.
constexpr double kBobPeriod = 15.0, kBobJitter = 2.0, kBobChance = 0.3;
// A bot that gets no bite (empty pool) reels in after this long (A-L6-07).
constexpr double kNoBiteReelIn = 20.0;

double dist_xz(float ax, float az, float bx, float bz) {
  return std::hypot(static_cast<double>(ax) - bx, static_cast<double>(az) - bz);
}

bool get_range(const nlohmann::json& j, const char* key, BotRange& r, std::string& error) {
  if (!j.contains(key)) return true;
  const auto& v = j.at(key);
  if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number()) {
    error = std::string("rules: bots.") + key + " must be [lo, hi]";
    return false;
  }
  r.lo = v[0].get<double>();
  r.hi = v[1].get<double>();
  if (!(r.lo >= 0 && r.hi >= r.lo)) {
    error = std::string("rules: bots.") + key + " needs 0 <= lo <= hi";
    return false;
  }
  return true;
}

template <class T>
void get(const nlohmann::json& j, const char* key, T& v) {
  if (j.contains(key)) v = j.at(key).get<T>();
}

}  // namespace

bool parse_bot_rules(const nlohmann::json& j, BotRules& r, std::string& error) {
  try {
    get(j, "enabled", r.enabled);
    if (j.contains("count_per_map")) {
      const auto& c = j.at("count_per_map");
      if (!c.is_array() || c.size() != r.count.size()) {
        error = "rules: bots.count_per_map needs 11 numbers (map indexes 0..10)";
        return false;
      }
      for (std::size_t i = 0; i < r.count.size(); ++i) {
        r.count[i] = c[i].get<int>();
        if (r.count[i] < 0 || r.count[i] > 64) {
          error = "rules: bots.count_per_map entries must be 0..64";
          return false;
        }
      }
    }
    get(j, "object_id_base", r.object_id_base);
    get(j, "names", r.names);
    get(j, "avatars", r.avatars);
    get(j, "level_min", r.level_min);
    get(j, "level_max", r.level_max);
    if (j.contains("bait")) r.bait_code = static_cast<std::int32_t>(std::stoul(j.at("bait").get<std::string>(), nullptr, 16));
    get(j, "prewarm_s", r.prewarm_s);
    get(j, "arrival_interval_s", r.arrival_interval_s);
    get(j, "spawn_radius", r.spawn_radius);
    get(j, "keep_free_near_spawn", r.keep_free_near_spawn);
    get(j, "seat_choice", r.seat_choice);
    get(j, "walk_speed", r.walk_speed);
    get(j, "strike_success", r.strike_success);
    get(j, "fight_win", r.fight_win);
    get(j, "fight_base_s", r.fight_base_s);
    get(j, "fight_s_per_cm", r.fight_s_per_cm);
    get(j, "leave_chance", r.leave_chance);
    get(j, "fishup_min_factor", r.fishup_min_factor);
    for (auto [key, range] : {std::pair{"think_s", &r.think_s}, std::pair{"aim_s", &r.aim_s},
                              std::pair{"strike_reaction_s", &r.strike_reaction_s}, std::pair{"fight_s", &r.fight_s},
                              std::pair{"after_catch_s", &r.after_catch_s}, std::pair{"after_lost_s", &r.after_lost_s},
                              std::pair{"after_miss_s", &r.after_miss_s}, std::pair{"casts_per_seat", &r.casts_per_seat},
                              std::pair{"respawn_s", &r.respawn_s}, std::pair{"cast_distance", &r.cast_distance},
                              std::pair{"wander_s", &r.wander_s}}) {
      if (!get_range(j, key, *range, error)) return false;
    }
    if (j.contains("equipment")) {
      r.equipment.clear();
      for (const auto& e : j.at("equipment")) {
        BotRules::Equip q;
        q.slot = e.at("slot").get<int>();
        q.key = static_cast<std::uint32_t>(std::stoul(e.at("key").get<std::string>(), nullptr, 16));
        get(e, "avatar_byte", q.avatar_byte);
        if (q.slot < 1 || q.slot > 13) {
          error = "rules: bots.equipment slot must be 1..13";
          return false;
        }
        r.equipment.push_back(q);
      }
    }
    for (int a : r.avatars) {
      if (a < 1 || a > 4) {
        error = "rules: bots.avatars must be 1..4 (AddPCNotify avatar slot, 0x497FB0)";
        return false;
      }
    }
    if (r.avatars.empty() || r.level_min < 1 || r.level_max < r.level_min || !(r.walk_speed > 0) ||
        r.strike_success < 0 || r.strike_success > 1 || r.fight_win < 0 || r.fight_win > 1 || r.leave_chance < 0 ||
        r.leave_chance > 1 || r.arrival_interval_s < 0 || r.prewarm_s < 0 || r.seat_choice < 1) {
      error = "rules: bots values out of range";
      return false;
    }
    for (const std::string& n : r.names) {
      if (n.empty() || n.size() > 12) {
        error = "rules: bots.names must be 1..12 bytes (A-W2-08)";
        return false;
      }
    }
  } catch (const std::exception& e) {
    error = std::string("rules: bots: ") + e.what();
    return false;
  }
  return true;
}

BotMapSource flm_bot_map_source(const assets::Vfs& vfs) {
  return [&vfs](int map) -> std::shared_ptr<const BotMapInfo> {
    if (map < 0 || map >= assets::kMapCount) return nullptr;
    std::vector<std::uint8_t> bytes;
    std::string error;
    auto flm = std::make_shared<assets::FlmMap>();
    const std::string path = std::string(assets::kMapDir) + assets::kMapFiles[map];
    if (!vfs.read_loose(path, bytes, error) || !assets::load_flm(bytes, *flm, error)) {
      blog("map {}: {}", map, error);
      return nullptr;
    }
    auto info = std::make_shared<BotMapInfo>();
    for (const assets::FlmChair& c : flm->chairs) {
      BotChair b;
      b.seat = c.seat;
      b.x = c.position.x;
      b.h = c.position.y;
      b.z = c.position.z;
      const double len = std::hypot(static_cast<double>(c.look.x), static_cast<double>(c.look.z));
      if (len > 1e-6) {
        b.look_x = static_cast<float>(c.look.x / len);
        b.look_z = static_cast<float>(c.look.z / len);
      }
      info->chairs.push_back(b);
    }
    double sum = 0;
    std::size_t n = 0;
    for (const assets::FlmWater& w : flm->terrain.water) {
      for (const auto& v : w.vertices) sum += v.pos[1];
      n += w.vertices.size();
    }
    if (n > 0) {
      info->has_water = true;
      info->water_level = static_cast<float>(sum / static_cast<double>(n));
    }
    info->height = [flm](float x, float z) { return assets::terrain_height(flm->terrain, x, z); };
    return info;
  };
}

// --------------------------------------------------------------------------------- director

const char* BotDirector::phase_name(Phase p) {
  switch (p) {
    case Phase::kAbsent: return "absent";
    case Phase::kIdle: return "idle";
    case Phase::kWalkSeat: return "walk_seat";
    case Phase::kWalkWander: return "wander";
    case Phase::kWalkOut: return "walk_out";
    case Phase::kSeated: return "seated";
    case Phase::kWaiting: return "waiting";
    case Phase::kBite: return "bite";
    case Phase::kFight: return "fight";
    case Phase::kAfter: return "after";
    case Phase::kGone: return "gone";
  }
  return "?";
}

BotDirector::BotDirector(const WorldRules& rules, FishingService& fishing, Presence& presence, BotMapSource maps,
                         std::uint64_t seed)
    : rules_(rules),
      fishing_(fishing),
      presence_(presence),
      source_(std::move(maps)),
      seed_(seed),
      next_id_(rules.bots.object_id_base) {}

bool BotDirector::available(int map) const {
  return rules_.bots.enabled && source_ && map >= 0 && map < static_cast<int>(rules_.bots.count.size()) &&
         rules_.bots.count[static_cast<std::size_t>(map)] > 0;
}

double BotDirector::draw(MapState& ms, const BotRange& r) { return ms.rng.uniform(r.lo, r.hi); }

float BotDirector::height(const MapState& ms, float x, float z) const {
  if (!ms.info || !ms.info->height) return 0.0f;
  const float h = ms.info->height(x, z);
  return h >= assets::kNoHeight ? 0.0f : h;
}

bool BotDirector::prepare(int map, MapState& ms) {
  if (ms.info) return true;
  if (!source_) return false;
  ms.info = source_(map);
  if (!ms.info || ms.info->chairs.empty()) {
    blog("map {}: no chairs, no bots", map);
    ms.info.reset();
    return false;
  }
  // ASSUMPTION A-L6-01: one generator per map, from --seed and the map index.
  ms.rng.seed(seed_ * 0x9E3779B97F4A7C15ull ^ (0xB07Full + static_cast<std::uint64_t>(map) * 0x100000001B3ull));
  // ASSUMPTION A-L6-05: the chairs nearest the spawn point stay free for arriving players.
  const MapRule* mr = rules_.map(map);
  const float sx = mr ? mr->spawn_x : 0.0f, sz = mr ? mr->spawn_z : 0.0f;
  std::vector<std::pair<double, int>> by_dist;
  for (const BotChair& c : ms.info->chairs) by_dist.emplace_back(dist_xz(c.x, c.z, sx, sz), c.seat);
  std::sort(by_dist.begin(), by_dist.end());
  for (int i = 0; i < rules_.bots.keep_free_near_spawn && i < static_cast<int>(by_dist.size()); ++i) {
    ms.reserved_near_spawn.push_back(by_dist[static_cast<std::size_t>(i)].second);
  }
  return true;
}

void BotDirector::activate(int map) {
  if (!available(map)) return;
  MapState& ms = maps_[map];
  if (ms.active) return;
  if (!prepare(map, ms)) return;
  ms.active = true;
  blog("map {}: {} bot(s), {} chairs, prewarm {:.0f} s", map, rules_.bots.count[static_cast<std::size_t>(map)],
       ms.info->chairs.size(), rules_.bots.prewarm_s);
  // Prewarm without observers (the player enters right after this).
  const double step = 0.1;
  for (double t = 0; t < rules_.bots.prewarm_s; t += step) tick_map(map, ms, static_cast<float>(step));
}

std::int32_t BotDirector::enlist(int map, const std::string& name, int level, int grade, std::uint8_t avatar) {
  if (map < 0 || map >= static_cast<int>(rules_.bots.count.size())) return 0;
  MapState& ms = maps_[map];
  if (!prepare(map, ms)) return 0;
  ms.active = true;  // ticks from now on (a map with count 0 only has enlisted bots)
  Enlist e{name, level, grade, avatar};
  spawn(map, ms, &e);
  return ms.bots.back().id;
}

void BotDirector::dismiss(std::int32_t id) {
  for (auto& [map, ms] : maps_) {
    for (Bot& b : ms.bots) {
      if (b.id != id || b.phase == Phase::kGone || b.phase == Phase::kAbsent || b.phase == Phase::kWalkOut) continue;
      b.tournament = true;  // no replacement
      if (b.seat >= 0) {
        presence_.rise(b.id);
        fishing_.release_seat(b.map, b.seat, b.id);
        ++stats_.rises;
        b.seat = -1;
      }
      b.bite.reset();
      const MapRule* mr = rules_.map(b.map);
      b.leaving = true;
      walk_to(ms, b, mr ? mr->spawn_x : b.x, mr ? mr->spawn_z : b.z, Phase::kWalkOut);
      blog("bot {} '{}' dismissed from map {}", b.id, b.name, b.map);
      return;
    }
  }
}

void BotDirector::tick(float dt) {
  for (auto& [map, ms] : maps_) {
    if (ms.active) tick_map(map, ms, dt);
  }
}

void BotDirector::tick_map(int map, MapState& ms, float dt) {
  ms.clock += dt;
  const int want = rules_.bots.count[static_cast<std::size_t>(map)];
  while (ms.arrived < want && ms.clock >= ms.arrived * rules_.bots.arrival_interval_s) {
    ++ms.arrived;
    spawn(map, ms);
  }
  // Index loop: a respawn appends to the vector.
  for (std::size_t i = 0; i < ms.bots.size(); ++i) tick_bot(ms, ms.bots[i], dt);
  ms.bots.erase(std::remove_if(ms.bots.begin(), ms.bots.end(), [](const Bot& b) { return b.phase == Phase::kAbsent; }),
                ms.bots.end());
}

void BotDirector::spawn(int map, MapState& ms, const Enlist* enlist) {
  const BotRules& br = rules_.bots;
  Bot b;
  b.id = next_id_++;
  b.map = map;
  if (br.names.empty()) {
    b.name = std::format("Fisher{}", next_name_ + 1);
  } else {
    const std::size_t n = br.names.size();
    const std::size_t k = static_cast<std::size_t>(next_name_);
    b.name = br.names[k % n];
    if (k >= n) b.name = b.name.substr(0, 10) + std::to_string(k / n + 1);
  }
  if (enlist) {
    b.name = enlist->name;  // L4: a tournament participant keeps its room name
  } else {
    ++next_name_;
  }
  b.avatar = static_cast<std::uint8_t>(br.avatars[static_cast<std::size_t>(ms.rng.next_u64() % br.avatars.size())]);
  const MapRule* mr = rules_.map(map);
  const int lo = std::max(br.level_min, mr ? mr->min_level : 1);
  const int hi = std::max(br.level_max, lo);
  b.level = lo + static_cast<int>(ms.rng.next_u64() % static_cast<std::uint64_t>(hi - lo + 1));
  if (enlist) {
    b.avatar = enlist->avatar;
    b.level = enlist->level;
    b.grade = enlist->grade;
    b.tournament = true;
  }
  const double ang = ms.rng.uniform(0.0, 6.283185307179586);
  const double rad = ms.rng.uniform(0.0, br.spawn_radius);
  b.x = static_cast<float>((mr ? mr->spawn_x : 0.0f) + std::cos(ang) * rad);
  b.z = static_cast<float>((mr ? mr->spawn_z : 0.0f) + std::sin(ang) * rad);
  b.h = height(ms, b.x, b.z);
  b.tx = b.x, b.tz = b.z, b.th = b.h;
  b.phase = Phase::kIdle;
  b.timer = draw(ms, br.think_s);

  PcRecord pc;
  pc.object_id = b.id;
  pc.map = map;
  pc.bot = true;
  pc.avatar_slot = b.avatar;
  pc.name = b.name;
  pc.level = static_cast<std::int16_t>(b.level);
  pc.grade = static_cast<std::int16_t>(b.grade);
  pc.x = b.x, pc.z = b.z, pc.h = b.h;
  pc.tx = b.x, pc.tz = b.z, pc.th = b.h;
  for (const BotRules::Equip& e : br.equipment) {
    std::uint32_t key = e.key;
    if (e.avatar_byte) key = (key & 0xFF00FFu) | (static_cast<std::uint32_t>(b.avatar) << 8);
    pc.equipment.emplace_back(static_cast<std::uint8_t>(e.slot), static_cast<std::int32_t>(key));
  }
  presence_.enter(pc, nullptr);
  ++stats_.spawned;
  blog("bot {} '{}' (avatar {}, level {}) arrives on map {}", b.id, b.name, b.avatar, b.level, map);
  ms.bots.push_back(std::move(b));
}

void BotDirector::current_pos(const Bot& b, float& x, float& z) const {
  if (b.walk_total <= 0 || b.timer <= 0) {
    x = b.tx;
    z = b.tz;
    return;
  }
  const double t = std::clamp(1.0 - b.timer / b.walk_total, 0.0, 1.0);
  x = static_cast<float>(b.x + (b.tx - b.x) * t);
  z = static_cast<float>(b.z + (b.tz - b.z) * t);
}

void BotDirector::walk_to(MapState& ms, Bot& b, float x, float z, Phase phase) {
  float cx = 0, cz = 0;
  current_pos(b, cx, cz);
  b.x = cx;
  b.z = cz;
  b.h = height(ms, cx, cz);
  b.tx = x;
  b.tz = z;
  b.th = height(ms, x, z);
  b.walk_total = dist_xz(cx, cz, x, z) / rules_.bots.walk_speed;
  b.timer = b.walk_total;
  b.phase = phase;
  // MoveReq relayed as MoveNotify {from (x, z, h), to (x, z, h), mode 1 = walk}.
  presence_.move(b.id, {b.x, b.z, b.h}, {b.tx, b.tz, b.th}, 1);
}

bool BotDirector::choose_seat(MapState& ms, Bot& b, int exclude_seat) {
  float cx = 0, cz = 0;
  current_pos(b, cx, cz);
  std::vector<std::pair<double, const BotChair*>> free;
  for (const BotChair& c : ms.info->chairs) {
    if (c.seat == exclude_seat) continue;                    // the chair just given to the player
    if (fishing_.seat_holder(b.map, c.seat) != 0) continue;  // the player or another bot
    if (std::find(ms.reserved_near_spawn.begin(), ms.reserved_near_spawn.end(), c.seat) != ms.reserved_near_spawn.end()) continue;
    if (rules_.fishing.seat_min_level(b.map, c.seat) > b.level) continue;
    if (ms.player_target && dist_xz(c.x, c.z, ms.player_target->first, ms.player_target->second) < 0.5) continue;
    free.emplace_back(dist_xz(c.x, c.z, cx, cz), &c);
  }
  if (free.empty()) return false;
  std::sort(free.begin(), free.end(), [](const auto& a, const auto& c) {
    return a.first != c.first ? a.first < c.first : a.second->seat < c.second->seat;
  });
  const std::size_t n = std::min<std::size_t>(free.size(), static_cast<std::size_t>(rules_.bots.seat_choice));
  const BotChair* chair = free[static_cast<std::size_t>(ms.rng.next_u64() % n)].second;
  if (!fishing_.claim_seat(b.map, chair->seat, b.id)) return false;
  b.seat = chair->seat;
  // The original client walks to the chair's own position (MoveReq target == chair translation,
  // oracle run4 #41) and sends TakeChairReq on arrival.
  walk_to(ms, b, chair->x, chair->z, Phase::kWalkSeat);
  return true;
}

void BotDirector::arrive(MapState& ms, Bot& b) {
  const BotChair* chair = nullptr;
  for (const BotChair& c : ms.info->chairs) {
    if (c.seat == b.seat) chair = &c;
  }
  if (!chair) return;
  b.x = b.tx = chair->x;
  b.z = b.tz = chair->z;
  b.h = b.th = chair->h;
  b.walk_total = 0;
  // The original client's order on arrival: TakeChairReq, MoveCompleteReq (oracle run4 #42/#43),
  // then FishingReadyReq from S2 begin once TakeChairReply arrives.
  presence_.take_chair(b.id, b.seat);
  presence_.move_complete(b.id, {chair->x, chair->z, chair->h}, 0);
  presence_.fishing_ready(b.id);
  b.casts_left = static_cast<int>(std::lround(draw(ms, rules_.bots.casts_per_seat)));
  if (b.casts_left < 1) b.casts_left = 1;
  b.phase = Phase::kSeated;
  b.timer = draw(ms, rules_.bots.aim_s);
  ++stats_.seated;
  blog("bot {} sits on seat {} of map {}", b.id, b.seat, b.map);
}

void BotDirector::cast(MapState& ms, Bot& b) {
  const BotRules& br = rules_.bots;
  const BotChair* chair = nullptr;
  for (const BotChair& c : ms.info->chairs) {
    if (c.seat == b.seat) chair = &c;
  }
  if (!chair) return;
  // Aim (clamp) and the cast style.
  const float aim = static_cast<float>(ms.rng.uniform(-kAimLimit, kAimLimit));
  const std::uint8_t motion = std::fabs(aim) > kStyleThreshold ? kMotionCastStyle1 : kMotionCastStyle2;
  const double ca = std::cos(aim), sa = std::sin(aim);
  const double dx = chair->look_x * ca - chair->look_z * sa;
  const double dz = chair->look_x * sa + chair->look_z * ca;
  double d = draw(ms, br.cast_distance);
  float cx = static_cast<float>(chair->x + dx * d), cz = static_cast<float>(chair->z + dz * d);
  // ASSUMPTION A-L6-06: the cork must land on water (terrain below the water level); else the
  // throw goes further, up to the W4 limit.
  if (ms.info->has_water) {
    for (int i = 0; i < 12 && height(ms, cx, cz) > ms.info->water_level - 0.05f; ++i) {
      d += 2.0;
      if (d > rules_.fishing.max_cast_distance) break;
      cx = static_cast<float>(chair->x + dx * d);
      cz = static_cast<float>(chair->z + dz * d);
    }
  }
  b.cork_x = cx;
  b.cork_z = cz;
  // The same bite rules as the player's cast (W4): pool of the map, level, bait, hour.
  b.bite = roll_bite(rules_.fishing, fishing_.species(), b.map, b.level, br.bait_code, fishing_.hour_now(), ms.rng);
  // ThrowCorkReq -> ThrowCorkNotify; ThrowCorkReply -> S3 begin sends the cast motion.
  presence_.throw_cork(b.id, cx, cz);
  presence_.motion(b.id, motion);
  ++stats_.casts;
  b.phase = Phase::kWaiting;
  b.timer = b.bite ? b.bite->delay_s : kNoBiteReelIn;
  b.motion_clock = 0;
  b.motion_period = kBobPeriod + ms.rng.uniform(-kBobJitter, kBobJitter);
}

void BotDirector::stand_up(MapState& ms, Bot& b) {
  presence_.rise(b.id);
  fishing_.release_seat(b.map, b.seat, b.id);
  ++stats_.rises;
  blog("bot {} rises from seat {} of map {}", b.id, b.seat, b.map);
  b.seat = -1;
  if (!b.tournament && ms.rng.uniform01() < rules_.bots.leave_chance) {
    const MapRule* mr = rules_.map(b.map);
    b.leaving = true;
    walk_to(ms, b, mr ? mr->spawn_x : b.x, mr ? mr->spawn_z : b.z, Phase::kWalkOut);
  } else {
    b.phase = Phase::kIdle;
    b.timer = draw(ms, rules_.bots.think_s);
  }
}

void BotDirector::tick_bot(MapState& ms, Bot& b, float dt) {
  const BotRules& br = rules_.bots;
  if (b.phase == Phase::kWaiting) {
    // the float-bob animation, 30% each period of 15 +- 2 s.
    b.motion_clock += dt;
    if (b.motion_clock > b.motion_period) {
      b.motion_clock = 0;
      b.motion_period = kBobPeriod + ms.rng.uniform(-kBobJitter, kBobJitter);
      if (ms.rng.uniform01() < kBobChance) presence_.motion(b.id, kMotionFloatBob);
    }
  }
  b.timer -= dt;
  if (b.timer > 0) return;
  switch (b.phase) {
    case Phase::kAbsent:
      break;
    case Phase::kIdle:
      if (!choose_seat(ms, b)) {
        // No free chair: stroll near the spawn point and try again (A-L6-05).
        const MapRule* mr = rules_.map(b.map);
        const double ang = ms.rng.uniform(0.0, 6.283185307179586);
        const double rad = ms.rng.uniform(1.0, 3.0 * br.spawn_radius + 1.0);
        walk_to(ms, b, static_cast<float>((mr ? mr->spawn_x : b.x) + std::cos(ang) * rad),
                static_cast<float>((mr ? mr->spawn_z : b.z) + std::sin(ang) * rad), Phase::kWalkWander);
      }
      break;
    case Phase::kWalkSeat:
      arrive(ms, b);
      break;
    case Phase::kWalkWander:
      b.x = b.tx, b.z = b.tz, b.h = b.th;
      b.walk_total = 0;
      presence_.move_complete(b.id, {b.x, b.z, b.h}, 0);
      b.phase = Phase::kIdle;
      b.timer = draw(ms, br.wander_s);
      break;
    case Phase::kWalkOut:
      b.x = b.tx, b.z = b.tz, b.h = b.th;
      b.walk_total = 0;
      presence_.move_complete(b.id, {b.x, b.z, b.h}, 0);
      presence_.leave(b.id);
      ++stats_.left;
      blog("bot {} '{}' leaves map {}", b.id, b.name, b.map);
      b.phase = Phase::kGone;
      b.timer = draw(ms, br.respawn_s);
      break;
    case Phase::kGone:
      b.phase = Phase::kAbsent;  // dropped after this tick; a new bot (new id) replaces it
      if (b.tournament) return;  // L4: a dismissed participant is not replaced
      spawn(b.map, ms);
      return;  // `b` may be invalid now (vector growth)
    case Phase::kSeated:
      cast(ms, b);
      break;
    case Phase::kWaiting:
      if (!b.bite) {
        // No fish in this pool: the client's reel-in (anim 0x11, FSM -> S2).
        presence_.motion(b.id, kMotionReelIn);
        ++stats_.reel_ins;
        b.after_from = Phase::kWaiting;
        b.after_motion6 = false;
        b.phase = Phase::kAfter;
        b.timer = draw(ms, br.after_miss_s);
        break;
      }
      presence_.bite(b.id, b.bite->fish_id, b.bite->length_cm);
      ++stats_.bites;
      b.hook = ms.rng.uniform01() < br.strike_success;
      b.phase = Phase::kBite;
      b.timer = draw(ms, br.strike_reaction_s);
      break;
    case Phase::kBite:
      presence_.strike(b.id, b.hook);
      if (!b.hook) {
        ++stats_.misses;
        b.after_from = Phase::kBite;
        b.after_motion6 = true;  // anim 0x13 -> back in S2: SetAnimation(6) + motion 6
        b.phase = Phase::kAfter;
        b.timer = draw(ms, br.after_miss_s);
        break;
      }
      presence_.fight_start(b.id);  // S5 begin sends FightingStartTrade {id, fish}
      ++stats_.fights;
      b.win = ms.rng.uniform01() < br.fight_win;
      b.phase = Phase::kFight;
      b.timer = std::clamp(br.fight_base_s + br.fight_s_per_cm * b.bite->length_cm, br.fight_s.lo, br.fight_s.hi);
      break;
    case Phase::kFight: {
      const BiteDecision bite = *b.bite;
      presence_.fight_finish(b.id, b.win, bite.fish_id, bite.length_cm);
      if (b.win) {
        ++stats_.catches;
        if (catch_listener_) catch_listener_(b.id, bite);  // L4: tournament scoring
        const SpeciesInfo* sp = fishing_.species().find(bite.fish_id);
        blog("bot {} caught fish {} ({}) {:.2f}cm on map {}", b.id, bite.fish_id, sp ? sp->name : std::string("?"),
             bite.length_cm, b.map);
        if (bite.factor >= br.fishup_min_factor) {
          presence_.fish_up(b.id, bite.fish_id, bite.length_cm);
          ++stats_.fish_ups;
        }
      } else {
        ++stats_.lost;
      }
      b.after_from = Phase::kFight;
      b.after_motion6 = !b.win;  // lost: anim 0x1A ends -> 6 + motion 6
      b.phase = Phase::kAfter;
      b.timer = draw(ms, b.win ? br.after_catch_s : br.after_lost_s);
      b.bite.reset();
      break;
    }
    case Phase::kAfter:
      // Back in S2: S2 begin sends FishingReadyReq again.
      presence_.fishing_ready(b.id);
      if (b.after_motion6) presence_.motion(b.id, kMotionSeatedIdle);
      b.bite.reset();
      if (--b.casts_left <= 0) {
        stand_up(ms, b);
      } else {
        b.phase = Phase::kSeated;
        b.timer = draw(ms, br.aim_s);
      }
      break;
  }
}

bool BotDirector::yield_seat(int map, int seat) {
  auto it = maps_.find(map);
  if (it == maps_.end() || !it->second.active) return true;
  MapState& ms = it->second;
  for (Bot& b : ms.bots) {
    if (b.seat != seat) continue;
    if (b.phase != Phase::kWalkSeat) return false;  // already sitting there
    fishing_.release_seat(map, seat, b.id);
    b.seat = -1;
    ++stats_.yields;
    blog("bot {} gives seat {} of map {} to the player", b.id, seat, map);
    if (!choose_seat(ms, b, seat)) {
      b.phase = Phase::kIdle;
      b.timer = draw(ms, rules_.bots.think_s);
      float cx = 0, cz = 0;
      current_pos(b, cx, cz);
      b.x = b.tx = cx;
      b.z = b.tz = cz;
      b.h = b.th = height(ms, cx, cz);
      b.walk_total = 0;
      presence_.move_complete(b.id, {b.x, b.z, b.h}, 0);
    }
    return true;
  }
  return true;
}

void BotDirector::note_player_target(int map, float x, float z) {
  auto it = maps_.find(map);
  if (it != maps_.end()) it->second.player_target = std::make_pair(x, z);
}

std::vector<const BotDirector::Bot*> BotDirector::bots(int map) const {
  std::vector<const Bot*> v;
  auto it = maps_.find(map);
  if (it == maps_.end()) return v;
  for (const Bot& b : it->second.bots) v.push_back(&b);
  return v;
}

nlohmann::json BotDirector::state_json() const {
  using nlohmann::json;
  json maps = json::object();
  for (const auto& [map, ms] : maps_) {
    json bots = json::array();
    for (const Bot& b : ms.bots) {
      float x = 0, z = 0;
      current_pos(b, x, z);
      bots.push_back({{"id", b.id},
                      {"name", b.name},
                      {"phase", phase_name(b.phase)},
                      {"seat", b.seat},
                      {"level", b.level},
                      {"pos", json::array({x, z})}});
    }
    maps[std::to_string(map)] = {{"active", ms.active}, {"clock", ms.clock}, {"bots", bots}};
  }
  const Stats& s = stats_;
  return {{"enabled", rules_.bots.enabled},
          {"maps", maps},
          {"stats",
           {{"spawned", s.spawned}, {"seated", s.seated}, {"casts", s.casts}, {"bites", s.bites},
            {"misses", s.misses}, {"fights", s.fights}, {"catches", s.catches}, {"lost", s.lost},
            {"reel_ins", s.reel_ins}, {"fish_ups", s.fish_ups}, {"rises", s.rises}, {"left", s.left},
            {"yields", s.yields}}}};
}

}  // namespace fc::world
