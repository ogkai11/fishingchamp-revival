#include "world/presence.h"

#include <algorithm>
#include <format>

#include "engine/core/log.h"
#include "engine/core/text.h"

namespace fc::world {

namespace msg = fc::net::msg;

namespace {

template <class... Args>
void plog(std::format_string<Args...> fmt, Args&&... args) {
  fc::log::line("[presence] " + std::format(fmt, std::forward<Args>(args)...));
}

// PCStateNotify states the client handles (switch):
//   1 chair, fishing step 6, FSM 2 seated
//   2 cork (x, -0.2, z), chair, step 1, FSM 3
//   3 cork, chair, step 2, FSM 4, fish (id, 0, size)
//   4 cork, chair, step 3, FSM 5, fish
//   5 cork, chair, FSM 6 fighting, fish
//   6 cork, chair, step 5, FSM 8, fish
// other -> "State : %d, No Match Other Character's State in PCStateResult()".
constexpr std::uint8_t kPcStateSeated = 1;
constexpr std::uint8_t kPcStateWaiting = 2;
constexpr std::uint8_t kPcStateBite = 3;
constexpr std::uint8_t kPcStateFight = 5;

}  // namespace

const char* activity_name(PcActivity a) {
  switch (a) {
    case PcActivity::kStanding: return "standing";
    case PcActivity::kWalking: return "walking";
    case PcActivity::kSeated: return "seated";
    case PcActivity::kWaiting: return "waiting";
    case PcActivity::kBite: return "bite";
    case PcActivity::kFight: return "fight";
  }
  return "?";
}

Presence::Member* Presence::member(std::int32_t id) {
  auto it = members_.find(id);
  return it == members_.end() ? nullptr : &it->second;
}

PcRecord* Presence::find(std::int32_t id) {
  Member* m = member(id);
  return m ? &m->pc : nullptr;
}

const PcRecord* Presence::find(std::int32_t id) const {
  auto it = members_.find(id);
  return it == members_.end() ? nullptr : &it->second.pc;
}

std::vector<const PcRecord*> Presence::on_map(int map) const {
  std::vector<const PcRecord*> v;
  for (std::int32_t id : order_) {
    const PcRecord* pc = find(id);
    if (pc && pc->map == map) v.push_back(pc);
  }
  return v;
}

int Presence::observers(int map, std::int32_t except) const {
  int n = 0;
  for (const auto& [id, m] : members_) {
    if (m.sink && m.pc.map == map && id != except) ++n;
  }
  return n;
}

void Presence::deliver(Member& to, const net::Message& m) {
  if (!to.sink) return;
  to.sink(m);
  ++sent_[std::string(m.get_name())];
}

void Presence::broadcast_map(int map, const net::Message& m, std::int32_t except) {
  for (std::int32_t id : order_) {
    Member* to = member(id);
    if (to && to->pc.map == map && id != except) deliver(*to, m);
  }
}

void Presence::broadcast_from(std::int32_t origin, const net::Message& m) {
  const PcRecord* pc = find(origin);
  if (pc) broadcast_map(pc->map, m, origin);
}

// reads: id, avatar slot (kind = slot - 1), name,
// level grade, position as (x, y, z)
// (so the wire is x, z, height), "Move Type" 0..2 (only checked)
// avatar, then the equipment list {slot, key} -> each. The second
// triple is not read; we send the move target there (A-L6-04).
msg::AddPCNotify Presence::add_pc(const PcRecord& pc) const {
  msg::AddPCNotify a;
  a.object_id = pc.object_id;
  a.avatar_slot = pc.avatar_slot;
  a.name = pc.name;
  a.f3 = pc.level;
  a.f4 = pc.grade;
  a.x = pc.x;
  a.y = pc.z;  // generated name y = wire slot 2 = ground z
  a.z = pc.h;  // generated name z = wire slot 3 = height
  const bool walking = pc.activity == PcActivity::kWalking;
  a.f8 = walking ? pc.tx : pc.x;
  a.f9 = walking ? pc.tz : pc.z;
  a.f10 = walking ? pc.th : pc.h;
  a.state = walking ? pc.move_mode : 0;  // "Move Type": 0..2 accepted
  a.f12 = 0;
  for (const auto& [slot, key] : pc.equipment) a.equipment.push_back({slot, key});
  return a;
}

std::optional<msg::PCStateNotify> Presence::pc_state(const PcRecord& pc) const {
  msg::PCStateNotify s;
  s.object_id = pc.object_id;
  s.f2 = static_cast<std::int16_t>(pc.seat);
  s.x = pc.cork_x;
  s.z = pc.cork_z;
  s.f5 = pc.fish_id;      // (fish id, 0, size)
  s.f6 = pc.fish_length;
  switch (pc.activity) {
    case PcActivity::kSeated:
      s.state = kPcStateSeated;
      s.x = s.z = 0;
      s.f5 = 0;
      s.f6 = 0;
      break;
    case PcActivity::kWaiting:
      s.state = kPcStateWaiting;
      s.f5 = 0;
      s.f6 = 0;
      break;
    case PcActivity::kBite: s.state = kPcStateBite; break;
    case PcActivity::kFight: s.state = kPcStateFight; break;
    default: return std::nullopt;
  }
  if (pc.seat < 0) return std::nullopt;
  return s;
}

void Presence::enter(const PcRecord& pc, Sink sink) {
  if (members_.count(pc.object_id)) leave(pc.object_id);
  Member& me = members_[pc.object_id];
  me.pc = pc;
  me.sink = std::move(sink);
  order_.push_back(pc.object_id);
  // The joiner learns about the PCs already on the map, each followed by what it is doing.
  if (me.sink) {
    for (std::int32_t id : order_) {
      if (id == pc.object_id) continue;
      Member* other = member(id);
      if (!other || other->pc.map != pc.map) continue;
      deliver(me, add_pc(other->pc));
      if (auto s = pc_state(other->pc)) {
        deliver(me, *s);
      } else if (other->pc.activity == PcActivity::kWalking) {
        msg::MoveNotify mv;
        mv.object_id = id;
        mv.x1 = other->pc.x;
        mv.y1 = other->pc.z;
        mv.z1 = other->pc.h;
        mv.x2 = other->pc.tx;
        mv.y2 = other->pc.tz;
        mv.z2 = other->pc.th;
        mv.mode = other->pc.move_mode;
        deliver(me, mv);
      }
    }
  }
  // Everyone else learns about the joiner.
  const msg::AddPCNotify a = add_pc(me.pc);
  broadcast_map(pc.map, a, pc.object_id);
  plog("{} {} '{}' enters map {} ({} session(s) there)", pc.bot ? "bot" : "player", pc.object_id,
       text::cp949_to_utf8(pc.name), pc.map, observers(pc.map));
}

void Presence::leave(std::int32_t id) {
  Member* m = member(id);
  if (!m) return;
  const int map = m->pc.map;
  members_.erase(id);
  order_.erase(std::remove(order_.begin(), order_.end(), id), order_.end());
  msg::DeleteObjectNotify d;
  d.object_id = id;
  broadcast_map(map, d);
  plog("object {} leaves map {}", id, map);
}

// ---------------------------------------------------------------------------- events

void Presence::move(std::int32_t id, const std::array<float, 3>& from, const std::array<float, 3>& to,
                    std::uint8_t mode) {
  PcRecord* pc = find(id);
  if (!pc) return;
  pc->x = from[0];
  pc->z = from[1];
  pc->h = from[2];
  pc->tx = to[0];
  pc->tz = to[1];
  pc->th = to[2];
  pc->move_mode = mode;
  if (pc->activity == PcActivity::kStanding || pc->activity == PcActivity::kWalking) {
    pc->activity = PcActivity::kWalking;
  }
  msg::MoveNotify n;  // (uses the second triple only)
  n.object_id = id;
  n.x1 = from[0];
  n.y1 = from[1];
  n.z1 = from[2];
  n.x2 = to[0];
  n.y2 = to[1];
  n.z2 = to[2];
  n.mode = mode;
  broadcast_from(id, n);
}

void Presence::move_complete(std::int32_t id, const std::array<float, 3>& pos, std::uint8_t mode) {
  PcRecord* pc = find(id);
  if (!pc) return;
  pc->x = pc->tx = pos[0];
  pc->z = pc->tz = pos[1];
  pc->h = pc->th = pos[2];
  if (pc->activity == PcActivity::kWalking) pc->activity = PcActivity::kStanding;
  msg::MoveCompleteNotify n;
  n.object_id = id;
  n.x = pos[0];
  n.y = pos[1];
  n.z = pos[2];
  n.mode = mode;
  broadcast_from(id, n);
}

void Presence::take_chair(std::int32_t id, int seat) {
  PcRecord* pc = find(id);
  if (!pc) return;
  pc->seat = seat;
  pc->activity = PcActivity::kSeated;
  msg::TakeChairNotify n;  // seat (walk/turn to chair)
  n.object_id = id;
  n.seat = static_cast<std::uint8_t>(seat);
  broadcast_from(id, n);
}

void Presence::fishing_ready(std::int32_t id) {
  PcRecord* pc = find(id);
  if (!pc) return;
  if (pc->seat >= 0) pc->activity = PcActivity::kSeated;
  pc->fish_id = 0;
  pc->fish_length = 0;
  msg::FishingReadyNotify n;
  n.object_id = id;
  broadcast_from(id, n);
}

void Presence::throw_cork(std::int32_t id, float x, float z) {
  PcRecord* pc = find(id);
  if (!pc) return;
  pc->activity = PcActivity::kWaiting;
  pc->cork_x = x;
  pc->cork_z = z;
  msg::ThrowCorkNotify n;  // cork at (x, -0.2, z)
  n.object_id = id;
  n.x = x;
  n.z = z;
  broadcast_from(id, n);
}

void Presence::bite(std::int32_t id, std::uint32_t fish_id, float length_cm) {
  PcRecord* pc = find(id);
  if (!pc) return;
  pc->activity = PcActivity::kBite;
  pc->fish_id = fish_id;
  pc->fish_length = length_cm;
  msg::BiteFishNotify n;  // others: FSM 4, fish
  n.object_id = id;
  n.bite_pattern_u32 = 0;
  n.fish_id = fish_id;
  n.size_factor_f32 = length_cm;
  broadcast_from(id, n);
}

void Presence::strike(std::int32_t id, bool hooked) {
  PcRecord* pc = find(id);
  if (!pc) return;
  if (!hooked && pc->seat >= 0) pc->activity = PcActivity::kSeated;
  msg::StrikeFishTrade n;
  n.object_id = id;
  n.strike_flag = hooked ? 1 : 0;
  broadcast_from(id, n);
}

void Presence::fight_start(std::int32_t id) {
  PcRecord* pc = find(id);
  if (!pc) return;
  pc->activity = PcActivity::kFight;
  msg::FightingStartTrade n;
  n.object_id = id;
  n.f1 = pc->fish_id;         // the client sends (the fish id)
  broadcast_from(id, n);
}

void Presence::motion(std::int32_t id, std::uint8_t motion, std::uint8_t arg) {
  if (!find(id)) return;
  msg::FightingMotionTrade n;
  n.object_id = id;
  n.motion = motion;
  n.f2 = arg;
  broadcast_from(id, n);
}

void Presence::fight_finish(std::int32_t id, bool caught, std::uint32_t fish_id, float length_cm) {
  PcRecord* pc = find(id);
  if (!pc) return;
  pc->activity = pc->seat >= 0 ? PcActivity::kSeated : PcActivity::kStanding;
  msg::FightingFinishNotify n;  // 1 caught / 2 lost
  n.object_id = id;
  n.flag = caught ? 1 : 0;
  n.fish_id = fish_id;
  n.f3 = length_cm;
  broadcast_from(id, n);
}

void Presence::fish_up(std::int32_t id, std::uint32_t fish_id, float length_cm) {
  const PcRecord* pc = find(id);
  if (!pc) return;
  msg::FishUpNotify n;  // "%s %s %0.2fCm %s" notice (UI 0x2082131)
  n.player_name = pc->name;
  n.fish_id = fish_id;
  n.length_cm = length_cm;
  broadcast_map(pc->map, n, id);
}

void Presence::rise(std::int32_t id) {
  PcRecord* pc = find(id);
  if (!pc) return;
  const int seat = pc->seat;
  pc->seat = -1;
  pc->activity = PcActivity::kStanding;
  if (seat < 0) return;
  // the second field is the CHAIR number (error
  // "Couldn't Find Chair in RiseChairResult" otherwise); the avatar is put back at the
  // chair and its FSM reset.
  msg::RiseChairNotify n;
  n.object_id = id;
  n.flag = static_cast<std::uint8_t>(seat);
  broadcast_from(id, n);
}

nlohmann::json Presence::state_json() const {
  using nlohmann::json;
  json pcs = json::array();
  for (std::int32_t id : order_) {
    const PcRecord* pc = find(id);
    if (!pc) continue;
    pcs.push_back({{"id", pc->object_id},
                   {"map", pc->map},
                   {"bot", pc->bot},
                   {"name", text::cp949_to_utf8(pc->name)},
                   {"activity", activity_name(pc->activity)},
                   {"seat", pc->seat},
                   {"pos", json::array({pc->x, pc->z, pc->h})}});
  }
  json sent = json::object();
  for (const auto& [k, v] : sent_) sent[k] = v;
  return {{"pcs", pcs}, {"sent", sent}};
}

}  // namespace fc::world
