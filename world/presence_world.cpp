// WorldService: the player's presence in a zone (phase L6).
//
// The player's own requests keep their W2..W4 answers; on top of them the world tells the other
// sessions on the map what the player did, with the notifies the original client handlers expect
// (world/presence.h). MoveReq / MoveCompleteReq (O1-BUG-3: unhandled before L6) store the
// position. Bots (world/bots.*) are activated when the player enters their map; the player's
// TakeChairReq makes a bot that is still walking to that chair choose another one.
#include <format>

#include "engine/core/log.h"
#include "engine/core/text.h"
#include "fl_network/generated/messages.h"
#include "world/world_service.h"

namespace fc::world {

namespace msg = fc::net::msg;

namespace {

template <class... Args>
void plog(std::format_string<Args...> fmt, Args&&... args) {
  fc::log::line("[world] " + std::format(fmt, std::forward<Args>(args)...));
}

// Wraps the handler registered for T: `before` runs first, then the existing handler, then
// `after` (both get the request).
template <class T>
void wrap_handler(net::PacketManager& packets, std::function<void(T&)> before, std::function<void(T&)> after) {
  const net::PacketHandler* h = packets.handler(T::kOpcode);
  net::HandlerFn prev = h ? h->process : net::HandlerFn{};
  packets.replace_handler<T>([prev, before = std::move(before), after = std::move(after)](net::Connection& c, T& m) {
    if (before) before(m);
    if (prev) prev(c, m);
    if (after) after(m);
  });
}

}  // namespace

void WorldService::presence_enter(const CharacterRecord& c) {
  bots_->activate(session_.map_index);  // first visit: the map's bots arrive (prewarmed)
  PcRecord pc;
  pc.object_id = session_.object_id;
  pc.map = session_.map_index;
  pc.bot = false;
  pc.avatar_slot = static_cast<std::uint8_t>(c.slot);
  pc.name = c.name;
  pc.level = static_cast<std::int16_t>(c.level);
  pc.grade = static_cast<std::int16_t>(c.grade);
  pc.x = pc.tx = session_.pos_x;
  pc.z = pc.tz = session_.pos_z;
  for (int slot = kEquipFirst; slot <= kEquipLast; ++slot) {
    const auto& it = c.inventory.equipment(slot);
    if (it) pc.equipment.emplace_back(static_cast<std::uint8_t>(slot), static_cast<std::int32_t>(it->key));
  }
  presence_->enter(pc, [this](const net::Message& m) { send(game_conn_, m); });
}

void WorldService::presence_leave() {
  if (session_.object_id != 0 && presence_->find(session_.object_id)) presence_->leave(session_.object_id);
}

// Everything W4 sends the player goes through here: what the other clients must see of it.
void WorldService::on_fishing_sent(const net::Message& base) {
  if (!presence_ || !session_.in_zone) return;
  const std::int32_t me = session_.object_id;
  PcRecord* pc = presence_->find(me);
  if (!pc) return;
  if (const auto* r = dynamic_cast<const msg::TakeChairReply*>(&base)) {
    // TakeChairReq -> TakeChairNotify {id, seat} to the others.
    if (r->status == 1 && fishing_->seat() >= 0 && pc->seat != fishing_->seat()) presence_->take_chair(me, fishing_->seat());
  } else if (const auto* n = dynamic_cast<const msg::FishingReadyNotify*>(&base)) {
    if (n->object_id == me) presence_->fishing_ready(me);
  } else if (const auto* t = dynamic_cast<const msg::ThrowCorkReply*>(&base)) {
    if (t->status == 1) presence_->throw_cork(me, pending_cast_.x, pending_cast_.z);
  } else if (const auto* b = dynamic_cast<const msg::BiteFishNotify*>(&base)) {
    if (b->object_id == me) presence_->bite(me, b->fish_id, b->size_factor_f32);
  } else if (const auto* f = dynamic_cast<const msg::FightingFinishReply*>(&base)) {
    if ((f->status == 1 || f->status == 2) && finishing_bite_) {
      presence_->fight_finish(me, f->status == 1, finishing_bite_->fish_id, finishing_bite_->length_cm);
      if (f->status == 1 && finishing_bite_->factor >= config_.rules.bots.fishup_min_factor) {
        presence_->fish_up(me, finishing_bite_->fish_id, finishing_bite_->length_cm);
      }
    }
    finishing_bite_.reset();
  } else if (const auto* rc = dynamic_cast<const msg::RiseChairNotify*>(&base)) {
    if (rc->object_id == me) presence_->rise(me);
  }
}

void WorldService::register_presence_handlers() {
  using net::Connection;
  auto me_in_zone = [this](Connection& c) {
    return &c == &game_conn_ && session_.in_zone && presence_->find(session_.object_id) != nullptr;
  };
  // These two replace O1's position-only handlers (register_handlers, A-O1-05) with the same
  // position update plus the relay to the other sessions.
  // MoveReq {from (x, z, h), to (x, z, h), mode} (sender from S1). The
  // generated field names to_* / from_* are swapped: the first triple is where the avatar
  // stands (oracle run4: the spawn point), the second where it goes (A-L6-04). No reply: the
  // client's MoveOKReply / MoveErrorReply handler is the no-op and the original
  // client walks without one (O1 runs 3-4).
  packets_.replace_handler<msg::MoveReq>([this, me_in_zone](Connection& c, msg::MoveReq& m) {
    if (!me_in_zone(c)) return;
    // /player/pos is where the player stands: set on arrival (MoveCompleteReq), as O1 does.
    bots_->note_player_target(session_.map_index, m.from_x, m.from_y);  // second triple: target x, z
    presence_->move(session_.object_id, {m.to_x, m.to_y, m.to_z}, {m.from_x, m.from_y, m.from_z}, m.mode);
  });
  // MoveCompleteReq {x, z, h, mode}: where the walk ended.
  packets_.replace_handler<msg::MoveCompleteReq>([this, me_in_zone](Connection& c, msg::MoveCompleteReq& m) {
    if (!me_in_zone(c)) return;
    session_.pos_x = m.x;
    session_.pos_z = m.y;
    presence_->move_complete(session_.object_id, {m.x, m.y, m.z}, m.mode);
  });
  // TakeChairReq: a bot that is only walking to that chair gives it up first (A-L6-05).
  wrap_handler<msg::TakeChairReq>(
      packets_,
      [this](msg::TakeChairReq& m) {
        if (session_.in_zone && fishing_->seat() < 0) bots_->yield_seat(session_.map_index, m.seat_index);
      },
      nullptr);
  // ThrowCorkReq: the cork position for ThrowCorkNotify (sent when the reply is 1).
  wrap_handler<msg::ThrowCorkReq>(
      packets_, [this](msg::ThrowCorkReq& m) { pending_cast_ = {m.cast_x, m.cast_z}; }, nullptr);
  // StrikeFishTrade: relayed to the others when it answered a pending bite (plays the
  // strike of another avatar).
  wrap_handler<msg::StrikeFishTrade>(
      packets_,
      [this](msg::StrikeFishTrade& m) {
        if (session_.in_zone && m.object_id == session_.object_id &&
            fishing_->phase() == FishingService::Phase::kBite) {
          presence_->strike(session_.object_id, m.strike_flag != 0);
        }
      },
      nullptr);
  // FightingFinishReq: the fish on the hook, for FightingFinishNotify / FishUpNotify.
  wrap_handler<msg::FightingFinishReq>(
      packets_, [this](msg::FightingFinishReq&) { finishing_bite_ = fishing_->pending_bite(); }, nullptr);
  // FightingStartTrade / FightingMotionTrade (0xD7 / 0xD8 "both"): relayed as they came
  // (FSM 5 / motions of another avatar). The object id is the sender's own.
  packets_.replace_handler<msg::FightingStartTrade>([this, me_in_zone](Connection& c, msg::FightingStartTrade& m) {
    if (!me_in_zone(c) || m.object_id != session_.object_id) return;
    if (PcRecord* pc = presence_->find(session_.object_id)) pc->fish_id = m.f1;
    presence_->fight_start(session_.object_id);
  });
  packets_.replace_handler<msg::FightingMotionTrade>([this, me_in_zone](Connection& c, msg::FightingMotionTrade& m) {
    if (!me_in_zone(c) || m.object_id != session_.object_id) return;
    fishing_->on_motion(m.motion);  // FIX7: the cast clip fixes the cork's flight time
    presence_->motion(session_.object_id, m.motion, m.f2);
  });
}

}  // namespace fc::world
