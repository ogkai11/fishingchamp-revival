#include "fl_network/handlers/cook_handlers.h"
#include "fl_network/handlers/catch_list.h"

#include <memory>
#include <string>

#include "engine/core/log.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/fishing_handlers.h"
#include "fl_network/handlers/item_handlers.h"

namespace fc::net {
namespace {

// PrintErrTag file of these handlers (string) and the lines it prints with.
constexpr const char* kItemHandlersCpp =
    "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_NETWORK\\TCPacketHandlerItem.cpp";

constexpr std::uint32_t kUiTemporaryInven = 0x2082104;  // FLCTemporaryInven_Frame
constexpr int kTextNotProcessed = 0x1C;                 // GAMEIN 0x1C "Item has not been processed."
constexpr std::uint8_t kKeepNetContainer = 3;           // pushes 3

// when the object id is in no avatar of the list.
void not_found(int line, const char* what, std::int32_t id) {
  fc::log::linef("{}({}): ERROR: ", kItemHandlersCpp, line);
  fc::log::linef(" {} - Character Not Found.. {} Fail!!", id, what);
}

class CookHandlers {
 public:
  CookHandlers(NetClient& net, GameGlobals& g, ClientApp& app) : net_(net), g_(g), app_(app) {}

  static void register_all(const std::shared_ptr<CookHandlers>& h) {
    PacketManager& p = h->net_.packets();
    p.replace_handler<msg::CollectBaitStartNotify>(
        [h](Connection&, msg::CollectBaitStartNotify& m) { h->bait_start(m); });
    p.replace_handler<msg::CollectBaitFinishNotify>(
        [h](Connection&, msg::CollectBaitFinishNotify& m) { h->bait_finish(m); });
    p.replace_handler<msg::CollectBaitFinishReply>(
        [h](Connection&, msg::CollectBaitFinishReply& m) { h->bait_reply(m); });
    p.replace_handler<msg::StartCookingReply>([h](Connection&, msg::StartCookingReply& m) { h->cook_reply(m); });
    p.replace_handler<msg::StartCookingNotify>([h](Connection&, msg::StartCookingNotify& m) { h->cook_start(m); });
    p.replace_handler<msg::FinishCookingNotify>(
        [h](Connection&, msg::FinishCookingNotify& m) { h->cook_finish(m); });
  }

 private:
  bool mine(std::int32_t id) const { return id == g_.my_object_id; }

  // CollectBaitStartNotify {+4 object id, +8 key}: the avatar with that id gets
  // (queue the bait state
  // unless it is already current).
  void bait_start(const msg::CollectBaitStartNotify& m) {
    if (mine(m.f0)) {
      g_.cook.bait_key = static_cast<std::uint32_t>(m.f1);
      g_.cook.bait_state = 1;
      ++g_.cook.bait_starts;
      app_.cook_event(CookEvent::kBaitStart, m.f0, m.f1);
      return;
    }
    if (!app_.cook_event(CookEvent::kBaitStart, m.f0, m.f1)) not_found(0x461, "Bait Start", m.f0);
  }

  // CollectBaitFinishNotify {+4 u8 result, +8 object id}
  // (case 0x2B plays BC004/BC005/BC006 for 0/1/2).
  void bait_finish(const msg::CollectBaitFinishNotify& m) {
    if (mine(m.f1)) {
      g_.cook.bait_result = m.f0;
      g_.cook.bait_state = 0;
      ++g_.cook.bait_finishes;
      app_.cook_event(CookEvent::kBaitResult, m.f1, m.f0);
      return;
    }
    if (!app_.cook_event(CookEvent::kBaitResult, m.f1, m.f0)) not_found(0x47A, "Bait Finish", m.f1);
  }

  // CollectBaitFinishReply: a reward record (+8 key != 0) goes to the temporary
  // FL2DUI::Broadcast(0x2082104, 2, 0, 0). Record: [0] key (+8), [1] count, [3] serial
  // (+4), [5] durability (zeroed by the deserializer), [7..10] the i16 at
  // (zeroed too), slot container.
  void bait_reply(const msg::CollectBaitFinishReply& m) {
    if (m.at_08 == 0) return;
    TempItem& t = g_.cook.temp;
    t = TempItem{};
    t.valid = true;
    t.item.item_key = m.at_08;
    t.item.count = m.at_0c;
    t.item.serial = m.at_04;
    t.slot = m.at_21;
    t.container = m.at_20;
    g_.cook.item_unprocessed = 1;
    ++g_.cook.rewards;
    app_.ui_broadcast(kUiTemporaryInven, 2, 0, 0);
    app_.cook_event(CookEvent::kReward, g_.my_object_id, m.at_08);
  }

  // StartCookingReply {status, +5 kind, +8 key}: status 1 -> my avatar
  // (cooking state); the cooking frame
  // when FLCCookingFrame exists; the keep-net panel's selected slot is cleared
  // dropped from the sell list. Other statuses:
  // nothing at all.
  void cook_reply(const msg::StartCookingReply& m) {
    if (m.status != 1) {
      ++g_.cook.cook_refused;
      return;
    }
    ++g_.cook.cook_replies;
    g_.cook.cook_kind = m.at_05;
    g_.cook.cook_key = m.at_08;
    g_.cook.cook_finished = 0;
    g_.cook.cook_state = 1;
    app_.cook_event(CookEvent::kCookStart, g_.my_object_id, m.at_05);
    app_.cook_event(CookEvent::kCookFrame, g_.my_object_id, m.at_05);
    const int slot = g_.cook.cook_slot;
    if (slot >= 0 && slot < PlayerInfo::kBagItems) {
      keep_net_set(g_, slot, std::string(), 0, 0.0f, -1, 0);
      catch_list_remove_slot(g_, slot);                        // the catch list (FIX3)
      app_.shop_sold(kKeepNetContainer, slot);                 // the port's shop-list refresh
    }
  }

  // StartCookingNotify {+4 object id}: that avatar's.
  void cook_start(const msg::StartCookingNotify& m) {
    if (mine(m.f0)) {
      g_.cook.cook_state = 1;  // already current -> no second request
      app_.cook_event(CookEvent::kCookStart, m.f0, -1);
      return;
    }
    if (!app_.cook_event(CookEvent::kCookStart, m.f0, -1)) not_found(0x4EC, "Cooker Start", m.f0);
  }

  // FinishCookingNotify {+4 u8 result, +8 object id}: result 0/1/2
  // then (the cooking state
  // plays CM003 and then BC004/5/6).
  void cook_finish(const msg::FinishCookingNotify& m) {
    if (mine(m.f1)) {
      if (m.f0 <= 2) g_.cook.cook_kind = m.f0;
      g_.cook.cook_finished = 1;
      g_.cook.cook_state = 0;
      ++g_.cook.cook_finishes;
      app_.cook_event(CookEvent::kCookFinish, m.f1, m.f0);
      return;
    }
    if (!app_.cook_event(CookEvent::kCookFinish, m.f1, m.f0)) not_found(0x510, "Cooker Finish", m.f1);
  }

  NetClient& net_;
  GameGlobals& g_;
  ClientApp& app_;
};

}  // namespace

void register_cook_handlers(NetClient& net, GameGlobals& g, ClientApp& app) {
  CookHandlers::register_all(std::make_shared<CookHandlers>(net, g, app));
}

int bait_start_gate(const GameGlobals& g) { return g.cook.item_unprocessed != 0 ? kTextNotProcessed : 0; }

SendResult send_collect_bait_start(NetClient& net, GameGlobals& g, std::int32_t time_ms) {
  g.cook.bait_time = time_ms;
  msg::CollectBaitStartReq m;
  m.f0 = time_ms;
  return send_collect_bait_start_req(net, m);
}

SendResult send_collect_bait_finish(NetClient& net, const GameGlobals& g) {
  msg::CollectBaitFinishReq m;  // +4 = a ^ b
  m.f0 = static_cast<std::int32_t>(static_cast<std::uint32_t>(g.cook.bait_time) ^ g.cook.bait_key);
  return send_collect_bait_finish_req(net, m);
}

SendResult send_take_temp_item(NetClient& net, GameGlobals& g, int* box_text) {
  if (box_text) *box_text = 0;
  const TempItem& t = g.cook.temp;
  if (!t.valid || t.container != 8) return SendResult::kDropped;  // (char) only
  const int category = (static_cast<std::uint32_t>(t.item.item_key) >> 16) & 0xFF;  // key byte 2
  int bag = 0;
  if (category < 8) {
    bag = 1;
  } else if (category < 0x0E) {
    bag = 2;
  } else if (category == 0x11) {
    bag = 4;
  }
  if (bag == 0) return SendResult::kDropped;  // the original's local stays unset here
  // first record with key 0 below the bag's capacity byte.
  int slot = -1;
  const auto& items = g.player.bags[static_cast<std::size_t>(bag)];
  const int cap = g.player.bag_capacity[static_cast<std::size_t>(bag)];
  for (int s = 0; s < cap && s < PlayerInfo::kBagItems; ++s) {
    if (items[static_cast<std::size_t>(s)].item_key == 0) {
      slot = s;
      break;
    }
  }
  if (slot < 0) {
    if (box_text) *box_text = 0x0C;
    return SendResult::kDropped;
  }
  const SendResult r = send_item_move(net, bag, slot, 8, t.slot);
  g.cook.item_unprocessed = 0;
  g.cook.temp.valid = false;                                         // the frame hides
  return r;
}

CookGate cooking_start_gate(const GameGlobals& g, bool in_cooking_area, bool avatar_busy) {
  if (!in_cooking_area) return CookGate::kNotHere;
  if (avatar_busy) return CookGate::kBusy;
  if (g.cook.item_unprocessed != 0) return CookGate::kPending;  // chat GAMEIN 0x1C
  return CookGate::kAsk;
}

SendResult send_start_cooking(NetClient& net, GameGlobals& g, int keep_net_slot) {
  std::int32_t fish = -1;
  if (keep_net_slot >= 0 && keep_net_slot < PlayerInfo::kBagItems) {
    fish = g.player.keep_net[static_cast<std::size_t>(keep_net_slot)].fish_id;
  }
  g.cook.cook_slot = keep_net_slot;
  g.cook.cook_fish_id = fish;
  // (with set - the tutorial - the original also broadcasts 0x2089902.)
  msg::StartCookingReq m;
  m.f0 = 0;
  m.f1 = static_cast<std::uint32_t>(fish);
  m.f2 = kKeepNetContainer;
  m.f3 = static_cast<std::uint8_t>(keep_net_slot);
  return send_start_cooking_req(net, m);
}

SendResult send_finish_cooking(NetClient& net, const GameGlobals& g) {
  msg::FinishCookingReq m;
  m.f0 = static_cast<std::int32_t>(static_cast<std::uint32_t>(g.cook.cook_fish_id) ^ g.cook.cook_key);
  return send_finish_cooking_req(net, m);
}

// ---------------------------------------------------------------- the cooking gauge

void CookingGauge::start(int kind, int rand_value) {
  // target by kind.
  step_add_ = 0.01f;
  interval_ = 0.03f;
  value_ = 0;
  accum_ = 0;
  if (kind == 0) {
    target_ = 0x41;
  } else if (kind == 1) {
    target_ = (rand_value % 5) + 0x5F;
  } else {
    target_ = 100;
  }
  active_ = true;
  finish_sent_ = false;
  elapsed_ = 0;
}

CookingGauge::Step CookingGauge::update(float dt) {
  if (!active_) return Step::kNone;
  elapsed_ += dt;
  accum_ += dt;
  if (accum_ <= interval_) return Step::kNone;
  if (value_ == target_) {
    // Broadcast(0x2082143, 1) closes the frame, finish sound, loop sound stopped.
    active_ = false;
    return Step::kClose;
  }
  // (the blinking lamps, shown from 0x41 on - UI only.)
  const int i = value_;
  if (i < 0x55) {
    if (i >= 0x2D) {
      interval_ = step_add_ + interval_;
      if (i <= 0x37) step_add_ = static_cast<float>(static_cast<double>(step_add_) + 0.004);
    }
  } else {
    interval_ = step_add_ + interval_;
    if (i <= 0x5A) step_add_ = static_cast<float>(static_cast<double>(step_add_) + 0.004);
  }
  value_ = i + 1;
  accum_ = 0;
  if (value_ == 0x41) interval_ = 1.0f;  // pause at 65 (0x3F800000)
  if (value_ == 0x42) {                  // 66 -> 72, interval and step reset
    value_ = 0x48;
    interval_ = 0.03f;
    step_add_ = 0.01f;
  }
  if (value_ != target_) return Step::kNone;
  step_add_ = 1.5f;  // 0x3FC00000
  if (finish_sent_) return Step::kNone;
  finish_sent_ = true;
  return Step::kFinish;  // FinishCookingReq
}

int CookingGauge::finish_sound() const {
  if (target_ == 100) return 0x1B;
  if (target_ < 0x5F) return target_ == 0x41 ? 0x1C : 0;
  return 0x1A;
}

int CookingGauge::cooking_sound(int avatar_type) {
  switch (avatar_type) {
    case 0: return 0x17;
    case 1: return 0x18;
    case 3: return 0x19;
    default: return 0;  // plays nothing for type 2
  }
}

double cooking_gauge_seconds(int target, float dt) {
  CookingGauge g;
  g.start(target == 0x41 ? 0 : (target == 100 ? 2 : 1), target - 0x5F);
  for (int frame = 0; frame < 1000000; ++frame) {
    if (g.update(dt) == CookingGauge::Step::kFinish) return g.elapsed();
  }
  return -1.0;
}

}  // namespace fc::net
