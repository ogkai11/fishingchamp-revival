// Helpers for the L6 tests: what the headless client received, per object id, and a frame
// checker (every frame the world sends must decode exactly).
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "fl_network/generated/messages.h"
#include "fl_network/message.h"
#include "fl_network/stream.h"

namespace fc::test {

struct Seen {
  std::string name;
  std::int32_t object = 0;  // 0 = no object id in the message
  int value = -1;           // seat / motion / flag where the message has one
  int seat = -1;            // TakeChairNotify seat, PCStateNotify seat
};

template <class T>
bool describe_as(const net::Message& m, Seen& s, int T::*field = nullptr) {
  (void)field;
  const T* p = dynamic_cast<const T*>(&m);
  if (!p) return false;
  s.object = p->object_id;
  return true;
}

inline Seen describe(const net::Message& m) {
  namespace msg = net::msg;
  Seen s{std::string(m.get_name())};
  if (const auto* a = dynamic_cast<const msg::PCStateNotify*>(&m)) {
    s.object = a->object_id, s.value = a->state, s.seat = a->f2;
  } else if (const auto* b = dynamic_cast<const msg::MoveNotify*>(&m)) {
    s.object = b->object_id, s.value = b->mode;
  } else if (const auto* c = dynamic_cast<const msg::MoveCompleteNotify*>(&m)) {
    s.object = c->object_id, s.value = c->mode;
  } else if (const auto* d = dynamic_cast<const msg::TakeChairNotify*>(&m)) {
    s.object = d->object_id, s.value = d->seat, s.seat = d->seat;
  } else if (const auto* e = dynamic_cast<const msg::StrikeFishTrade*>(&m)) {
    s.object = e->object_id, s.value = e->strike_flag;
  } else if (const auto* f = dynamic_cast<const msg::FightingMotionTrade*>(&m)) {
    s.object = f->object_id, s.value = f->motion;
  } else if (const auto* g = dynamic_cast<const msg::FightingFinishNotify*>(&m)) {
    s.object = g->object_id, s.value = g->flag;
  } else if (const auto* h = dynamic_cast<const msg::RiseChairNotify*>(&m)) {
    s.object = h->object_id, s.value = h->flag;
  } else {
    describe_as<msg::AddPCNotify>(m, s) || describe_as<msg::DeleteObjectNotify>(m, s) ||
        describe_as<msg::FishingReadyNotify>(m, s) || describe_as<msg::ThrowCorkNotify>(m, s) ||
        describe_as<msg::BiteFishNotify>(m, s) || describe_as<msg::FightingStartTrade>(m, s);
  }
  return s;
}

// Decodes one frame (u16 opcode, u16 length, body) with the W1 codec: the message, or an error.
inline std::optional<std::string> check_frame(std::span<const std::uint8_t> f) {
  if (f.size() < 4) return std::string("short frame");
  const std::uint16_t op = static_cast<std::uint16_t>(f[0] | (f[1] << 8));
  const std::uint16_t len = static_cast<std::uint16_t>(f[2] | (f[3] << 8));
  if (len + 4u != f.size()) return "length mismatch for opcode " + std::to_string(op);
  for (const net::MessageInfo& info : net::msg::all_message_infos()) {
    if (info.opcode != op) continue;
    auto m = info.create();
    net::StreamReader r(f.subspan(4));
    if (!m->deserialize(r)) return "decode failed: " + std::string(info.name);
    if (r.remaining() != 0) return "leftover bytes: " + std::string(info.name);
    return std::nullopt;
  }
  return "unknown opcode " + std::to_string(op);
}

}  // namespace fc::test
