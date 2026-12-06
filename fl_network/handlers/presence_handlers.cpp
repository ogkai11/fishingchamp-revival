#include "fl_network/handlers/presence_handlers.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <memory>

#include "engine/core/log.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"

namespace fc::net {
namespace {

constexpr std::int32_t kBossFish = 0x5E;

// Error lines of the original (LeCLogger::PrintErrTag(file, line) + Print(format, ...)).
constexpr const char* kHandlersCpp = "TCPacketHandlers.cpp";
constexpr const char* kMoveFishingCpp = "FLMoveFishingPacket.cpp";
constexpr const char* kOtherAvatarCpp = "FLOtherAvatar.cpp";

constexpr std::uint32_t kUiNotice = 0x2082131;

// MoveNotify only moves when the target differs by more than 1e-4 (E4).
constexpr float kMoveEpsilon = 0.0001f;
// dist^2 < 0.09 -> snap; else walk on.
constexpr float kStopDist2 = 0.09f;
constexpr float kCorkY = -0.2f;

}  // namespace

const char* other_fsm_name(OtherFsm s) {
  switch (s) {
    case OtherFsm::kStand: return "stand";
    case OtherFsm::kWalk: return "walk";
    case OtherFsm::kSeated: return "seated";
    case OtherFsm::kCast: return "cast";
    case OtherFsm::kBite: return "bite";
    case OtherFsm::kHookSet: return "hook_set";
    case OtherFsm::kFight: return "fight";
    case OtherFsm::kState8: return "state8";
  }
  return "?";
}

OtherAvatar* OtherAvatars::find(std::int32_t id) {
  for (OtherAvatar& a : list) {
    if (a.object_id == id) return &a;
  }
  return nullptr;
}

const OtherAvatar* OtherAvatars::find(std::int32_t id) const {
  for (const OtherAvatar& a : list) {
    if (a.object_id == id) return &a;
  }
  return nullptr;
}

namespace {

class PresenceHandlers {
 public:
  PresenceHandlers(NetClient& net, GameGlobals& g, ClientApp& app, OtherAvatars& o)
      : net_(net), g_(g), app_(app), o_(o) {}

  static void register_all(const std::shared_ptr<PresenceHandlers>& h) {
    PacketManager& p = h->net_.packets();
    p.replace_handler<msg::AddPCNotify>([h](Connection&, msg::AddPCNotify& m) { h->add_pc(m); });
    p.replace_handler<msg::PCStateNotify>([h](Connection&, msg::PCStateNotify& m) { h->pc_state(m); });
    p.replace_handler<msg::DeleteObjectNotify>([h](Connection&, msg::DeleteObjectNotify& m) { h->delete_object(m); });
    p.replace_handler<msg::MoveNotify>([h](Connection&, msg::MoveNotify& m) { h->move(m); });
    p.replace_handler<msg::MoveCompleteNotify>([h](Connection&, msg::MoveCompleteNotify& m) { h->move_complete(m); });
    // both are the empty handler.
    p.replace_handler<msg::MoveOKReply>([](Connection&, msg::MoveOKReply&) {});
    p.replace_handler<msg::MoveErrorReply>([](Connection&, msg::MoveErrorReply&) {});
    p.replace_handler<msg::TakeChairNotify>([h](Connection&, msg::TakeChairNotify& m) { h->take_chair(m); });
    p.replace_handler<msg::ThrowCorkNotify>([h](Connection&, msg::ThrowCorkNotify& m) { h->throw_cork(m); });
    p.replace_handler<msg::StrikeFishTrade>([h](Connection&, msg::StrikeFishTrade& m) { h->strike(m); });
    p.replace_handler<msg::FightingStartTrade>([h](Connection&, msg::FightingStartTrade& m) { h->fight_start(m); });
    p.replace_handler<msg::FightingMotionTrade>([h](Connection&, msg::FightingMotionTrade& m) { h->motion(m); });
    p.replace_handler<msg::FightingFinishNotify>(
        [h](Connection&, msg::FightingFinishNotify& m) { h->fight_finish(m); });
    p.replace_handler<msg::FishUpNotify>([h](Connection&, msg::FishUpNotify& m) { h->fish_up(m); });
    // The W4 handlers handle the local object; the other avatars' halves run first.
    chain<msg::FishingReadyNotify>(p, [h](msg::FishingReadyNotify& m) { h->ready(m); });
    chain<msg::BiteFishNotify>(p, [h](msg::BiteFishNotify& m) { h->bite(m); });
    chain<msg::RiseChairNotify>(p, [h](msg::RiseChairNotify& m) { h->rise(m); });
  }

 private:
  template <class T>
  static void chain(PacketManager& p, std::function<void(T&)> mine) {
    const PacketHandler* prev = p.handler(T::kOpcode);
    HandlerFn prev_fn = prev ? prev->process : HandlerFn{};
    p.replace_handler<T>([prev_fn, mine = std::move(mine)](Connection& c, T& m) {
      mine(m);
      if (prev_fn) prev_fn(c, m);
    });
  }

  void error(const char* file, int line, const std::string& text) {
    const std::string l = std::format("[error] {}({}) {}", file, line, text);
    fc::log::line(l);
    o_.errors.push_back(l);
  }

  // L6c: the frame-updated FLOtherAvatar objects follow every handler (OtherAvatars::on_event).
  void notify(const OtherAvatar& a, std::uint16_t op, const Vec3& p = {}, int value = 0) {
    if (o_.on_event) o_.on_event(a, op, p, value);
  }

  // FLBaseAvatar::SetAnimation: the id is kept.
  static void set_animation(OtherAvatar& a, int id, int flag) {
    a.animation = id;
    a.animation_flag = flag;
  }

  // FSM change (with the "already there" test setters).
  static void set_fsm(OtherAvatar& a, OtherFsm s) { a.fsm = s; }

  // equipment slot `slot` = key; dresses the model.
  static void set_equipment(OtherAvatar& a, int slot, std::int32_t key) {
    if (slot >= 0 && slot < static_cast<int>(a.equipment.size())) a.equipment[static_cast<std::size_t>(slot)] = key;
  }

  // put the avatar on chair `seat` (matrix matrix turned
  // by pi, copied to; the rod shown). Error when there is no chair.
  void sit_on_chair(OtherAvatar& a, int seat, int line) {
    if (!o_.chair_lookup) return;
    const auto chair = o_.chair_lookup(seat);
    if (!chair) {
      error(kOtherAvatarCpp, line,
            std::format("Character ID : {}, Name : {}, Chair Num : {}, Couldn't Find Chair in SetChairPosition!",
                        a.object_id, a.name, seat));
      return;
    }
    a.pos = chair->pos;
  }

  void add_pc(const msg::AddPCNotify& m) {
    if (o_.find(m.object_id)) return;  // an object with that id exists: ignored
    OtherAvatar a;
    a.kind = static_cast<int>(m.avatar_slot) - 1;
    // loads the kind's model; it fails for a kind the
    // CHARACTER table does not have (A2: 6 characters).
    if (a.kind < 0 || a.kind > 5) {
      error(kHandlersCpp, 0x393, "Initialize Other Character in ADD_PC_NOTIFY FAILED!");
      return;
    }
    if (m.state != 0 && m.state > 2) {
      error(kHandlersCpp, 0x3A6, std::format("Char ID : {}, Move Type : {}, No Match Type in ADD_PC_NOTIFY",
                                             m.object_id, m.state));
    }
    if (m.x > -0.1f && m.x < 0.1f) error(kHandlersCpp, 0x3B0, std::format("Char ID : {}, Positon X == 0", m.object_id));
    a.pos = Vec3{m.x, m.z, m.y};  // wire x, z, height
    a.target = a.pos;
    a.object_id = m.object_id;
    a.level = static_cast<std::uint8_t>(m.f3);      // (low byte)
    a.grade = static_cast<std::uint8_t>(m.f4);
    a.f58 = m.f12;
    a.name = m.name;
    for (const auto& e : m.equipment) set_equipment(a, e.slot, e.item_key);
    if (a.equipment[1] == 0) a.default_hair = true;
    // The FSM starts in state 0 (at creation; anim 0, step 6).
    a.fsm = OtherFsm::kStand;
    a.fishing_step = 6;
    o_.list.push_back(std::move(a));  // appended to the list (critical section)
    notify(o_.list.back(), msg::AddPCNotify::kOpcode);
  }

  // (message copied by value: state, seat, cork x/z,
  // fish id, size).
  void pc_state(const msg::PCStateNotify& m) {
    OtherAvatar* a = o_.find(m.object_id);
    if (!a) return;
    a->seat = static_cast<std::uint16_t>(m.f2);
    auto cork = [&] {
      a->cork = Vec3{m.x, kCorkY, m.z};
      a->cork_out = true;
    };
    auto fish = [&] {
      a->fish_id = m.f5;
      a->bite_a = 0;
      a->fish_size = m.f6;
    };
    switch (m.state) {
      case 1:
        sit_on_chair(*a, a->seat, 0x9D);
        a->fishing_step = 6;
        if (a->fishing_step != 0) seated(*a);
        break;
      case 2:
        cork();
        sit_on_chair(*a, a->seat, 0x9D);
        a->fishing_step = 1;
        cast_state(*a);
        break;
      case 3:
        cork();
        sit_on_chair(*a, a->seat, 0x9D);
        a->fishing_step = 2;
        set_fsm(*a, OtherFsm::kBite);
        fish();
        break;
      case 4:
        cork();
        sit_on_chair(*a, a->seat, 0x9D);
        a->fishing_step = 3;
        set_fsm(*a, OtherFsm::kHookSet);
        fish();
        break;
      case 5:
        cork();
        sit_on_chair(*a, a->seat, 0x9D);
        set_fsm(*a, OtherFsm::kFight);
        fish();
        break;
      case 6:
        cork();
        sit_on_chair(*a, a->seat, 0x9D);
        a->fishing_step = 5;
        set_fsm(*a, OtherFsm::kState8);
        fish();
        break;
      default:
        error(kMoveFishingCpp, 0xC7,
              std::format("State : {}, No Match Other Character's State in PCStateResult()", m.state));
        return;
    }
    notify(*a, msg::PCStateNotify::kOpcode, Vec3{m.x, kCorkY, m.z}, m.state);
  }

  // only when: FSM 2, SetAnimation(6, 0).
  static void seated(OtherAvatar& a) {
    if (a.fishing_step == 0) return;
    set_fsm(a, OtherFsm::kSeated);
    set_animation(a, 6, 0);
    a.fishing_step = 0;
    ++a.sits;
  }

  // FSM 3, the rod out, SetAnimation(8, 0).
  static void cast_state(OtherAvatar& a) {
    set_fsm(a, OtherFsm::kCast);
    set_animation(a, 8, 0);
    a.fishing_step = 1;  // state 3 begin
    ++a.casts;
  }

  void delete_object(const msg::DeleteObjectNotify& m) {
    auto it = std::find_if(o_.list.begin(), o_.list.end(), [&](const OtherAvatar& a) { return a.object_id == m.object_id; });
    if (it == o_.list.end()) {
      error(kMoveFishingCpp, 0xEC, std::format("DeleteObject {} not found", m.object_id));
      return;
    }
    // (the effects of that object in the MainGame list are released too)
    notify(*it, msg::DeleteObjectNotify::kOpcode);
    o_.list.erase(it);
  }

  // the second triple is the target (x, z, height).
  void move(const msg::MoveNotify& m) {
    OtherAvatar* a = o_.find(m.object_id);
    if (!a) return;
    const float dx = m.x2 - a->pos.x;
    const float dz = m.y2 - a->pos.z;
    if (dx > -kMoveEpsilon && dx < kMoveEpsilon && dz > -kMoveEpsilon && dz < kMoveEpsilon) return;
    if (m.mode == 1) a->run = false;
    else if (m.mode == 2) a->run = true;
    if (a->move_mode == 3) set_animation(*a, a->run ? 2 : 1, 1);  // ? 2 : 1
    a->target = Vec3{m.x2, m.z2, m.y2};
    a->direction = Vec3{dx, 0, dz};
    if (a->fsm != OtherFsm::kWalk) {
      set_fsm(*a, OtherFsm::kWalk);
      set_animation(*a, a->run ? 2 : 1, 1);  // state 1 begin
    }
    if (a->move_mode == 0) a->move_mode = 1;
    ++a->moves;
    notify(*a, msg::MoveNotify::kOpcode, a->target, m.mode);
  }

  // (x, z, height, mode)
  void move_complete(const msg::MoveCompleteNotify& m) {
    OtherAvatar* a = o_.find(m.object_id);
    if (!a) return;
    const float dx = m.x - a->pos.x;
    const float dz = m.y - a->pos.z;
    a->emote_on_stop = m.mode == 3;
    if (dx * dx + dz * dz < kStopDist2) {
      a->pos = Vec3{m.x, m.z, m.y};
      if (a->move_mode != 0) a->move_mode = 0;
      // The walk state's update then goes to state 0 (or the emote 3); a pending chair
      // turns it back into a turn-and-sit.
      if (a->fsm == OtherFsm::kWalk && !a->chair_pending) set_fsm(*a, OtherFsm::kStand);
      if (a->fsm == OtherFsm::kWalk && a->chair_pending) a->move_mode = 2;
    } else {
      a->target = Vec3{m.x, m.z, m.y};
      a->direction = Vec3{dx, 0, dz};
      if (a->fsm != OtherFsm::kWalk) set_fsm(*a, OtherFsm::kWalk);
    }
    notify(*a, msg::MoveCompleteNotify::kOpcode, Vec3{m.x, m.z, m.y}, m.mode);
  }

  // the avatar is put at the chair, looks the chair's
  // way, the walk state turns it and then seats it (FSM 2).
  void take_chair(const msg::TakeChairNotify& m) {
    OtherAvatar* a = o_.find(m.object_id);
    if (!a) return;
    a->seat = m.seat;
    sit_on_chair(*a, m.seat, 0x8A);
    a->chair_pending = true;
    a->move_mode = 2;
    // The turn itself runs in the walk state's update case 2; from state 0 via
    // ends in FSM 2 with cleared and. This state model has no
    // frame updates, so it completes the turn at once.
    set_fsm(*a, OtherFsm::kSeated);
    a->chair_pending = false;
    ++a->sits;
    notify(*a, msg::TakeChairNotify::kOpcode, {}, m.seat);
  }

  // the cork at (x, -0.2, z).
  void throw_cork(const msg::ThrowCorkNotify& m) {
    OtherAvatar* a = o_.find(m.object_id);
    if (!a) return;
    a->cork = Vec3{m.x, kCorkY, m.z};
    a->cork_out = true;
    notify(*a, msg::ThrowCorkNotify::kOpcode, a->cork);
  }

  void ready(const msg::FishingReadyNotify& m) {
    if (m.object_id == g_.my_object_id) return;
    OtherAvatar* a = o_.find(m.object_id);
    if (!a) return;
    a->cork_out = false;
    seated(*a);
    notify(*a, msg::FishingReadyNotify::kOpcode);
  }

  // (others; is never set on an FLOtherAvatar): fish 0x5E keeps its state,
  // others go to FSM 4.
  void bite(const msg::BiteFishNotify& m) {
    if (m.object_id == g_.my_object_id) return;
    OtherAvatar* a = o_.find(m.object_id);
    if (!a) return;
    if (static_cast<std::int32_t>(m.fish_id) != kBossFish) {
      set_fsm(*a, OtherFsm::kBite);
      a->fishing_step = 2;  // state 4 begin
    }
    a->fish_id = m.fish_id;
    a->bite_a = m.bite_pattern_u32;
    a->fish_size = m.size_factor_f32;
    ++a->bites;
    notify(*a, msg::BiteFishNotify::kOpcode);
  }

  void strike(const msg::StrikeFishTrade& m) {
    OtherAvatar* a = o_.find(m.object_id);
    if (!a) return;
    set_animation(*a, 0x12, 0);
    a->strike_flag = m.strike_flag;
    ++a->strikes;
    notify(*a, msg::StrikeFishTrade::kOpcode, {}, m.strike_flag);
  }

  void fight_start(const msg::FightingStartTrade& m) {
    OtherAvatar* a = o_.find(m.object_id);
    if (!a) return;
    set_fsm(*a, OtherFsm::kHookSet);
    notify(*a, msg::FightingStartTrade::kOpcode);
  }

  // motion - 8 through the byte table: 8..10 -> (FSM 3),
  // 0x11 -> the rod's cork reeled, 0x14..0x1B -> (FSM 6);
  // then SetAnimation(motion, arg) for every motion. (The loop does not stop at the match.)
  void motion(const msg::FightingMotionTrade& m) {
    for (OtherAvatar& a : o_.list) {
      if (a.object_id != m.object_id) continue;
      const int mo = m.motion;
      if (mo >= 8 && mo <= 10) cast_state(a);
      else if (mo == 0x11) a.cork_out = false;
      else if (mo >= 0x14 && mo <= 0x1B) set_fsm(a, OtherFsm::kFight);
      set_animation(a, mo, m.f2);
      notify(a, msg::FightingMotionTrade::kOpcode, {}, mo);
    }
  }

  // resets the FSM; plays anim 0x1A; caught / 2 lost. Boss win.
  void fight_finish(const msg::FightingFinishNotify& m) {
    if (OtherAvatar* a = o_.find(m.object_id)) {
      a->f100 = 0;
      const bool caught = m.flag != 0;
      if (!caught && static_cast<std::int32_t>(a->fish_id) == kBossFish) set_fsm(*a, OtherFsm::kStand);
      if (!caught) set_animation(*a, 0x1A, 0);
      a->finish_result = caught ? 1 : 2;
      ++a->finishes;
      notify(*a, msg::FightingFinishNotify::kOpcode, {}, caught ? 1 : 0);
    }
    if (m.flag != 0 && static_cast<std::int32_t>(m.fish_id) == kBossFish) ++o_.boss_wins;
  }

  // sprintf("%s %s %0.2fCm %s", name, STRINGDATA 0x40, length, FISH name) into the
  // notice control, then (1 while of the
  // MainGame proc hold; we pass 2).
  void fish_up(const msg::FishUpNotify& m) {
    const auto fish = app_.fish_info(m.fish_id);
    char buf[256];
    std::snprintf(buf, sizeof buf, "%s %s %0.2fCm %s", m.player_name.c_str(), app_.string_data(0x40).c_str(),
                  static_cast<double>(m.length_cm), fish ? fish->name.c_str() : "");
    o_.notices.emplace_back(buf);
    fc::log::line(std::string("[notice] ") + buf);
    {
      OtherAvatar who;  // FishUpNotify names a player, not an object
      who.name = m.player_name;
      notify(who, msg::FishUpNotify::kOpcode, {}, static_cast<int>(o_.notices.size()) - 1);
    }
    app_.ui_broadcast(kUiNotice, 2, 0, 0);
  }

  // (others): chair `flag` or the error; seat, the
  // avatar back at the chair, FSM reset.
  void rise(const msg::RiseChairNotify& m) {
    if (m.object_id == g_.my_object_id) return;
    OtherAvatar* a = o_.find(m.object_id);
    if (!a) return;
    const int seat = m.flag;
    if (o_.chair_lookup) {
      const auto chair = o_.chair_lookup(seat);
      if (!chair) {
        error(kMoveFishingCpp, 0x2E7, std::format("Character ID : {}, Chair Num : {}, Couldn't Find Chair in RiseChairResult!",
                                                  m.object_id, seat));
        return;
      }
      a->pos = chair->pos;
    }
    a->seat = seat;
    a->cork_out = false;
    set_fsm(*a, OtherFsm::kStand);
    a->fishing_step = 6;  // state 0 begin
    notify(*a, msg::RiseChairNotify::kOpcode, {}, seat);
  }

  NetClient& net_;
  GameGlobals& g_;
  ClientApp& app_;
  OtherAvatars& o_;
};

}  // namespace

void register_presence_handlers(NetClient& net, GameGlobals& g, ClientApp& app, OtherAvatars& others) {
  PresenceHandlers::register_all(std::make_shared<PresenceHandlers>(net, g, app, others));
}

// x or z below 0 is not sent; wire (x, z, height) twice; mode =
// run + 1. (The generated field names to_* hold the FIRST triple, the current position.)
SendResult send_move(NetClient& net, const Vec3& from, const Vec3& to, std::uint8_t mode) {
  if (from.x < 0 || from.z < 0 || to.x < 0 || to.z < 0) return SendResult::kDropped;  // not sent (returns 0)
  msg::MoveReq m;
  m.to_x = from.x;
  m.to_y = from.z;
  m.to_z = from.y;
  m.from_x = to.x;
  m.from_y = to.z;
  m.from_z = to.y;
  m.mode = mode;
  return send_move_req(net, m);
}

// MoveCompleteReq {x, z, height, mode}.
SendResult send_move_complete(NetClient& net, const Vec3& at, std::uint8_t mode) {
  msg::MoveCompleteReq m;
  m.x = at.x;
  m.y = at.z;
  m.z = at.y;
  m.mode = mode;
  return send_move_complete_req(net, m);
}

}  // namespace fc::net
