// Turns the core's OutMsg values into fl_network messages and sends them with the original
// Send* functions (generated senders, docs/protocol.md). Header only; link fl_network to use it.
// G4a/G4b: after FishingCore::update(), call send_all(net, events.messages).
#pragma once

#include <type_traits>
#include <variant>
#include <vector>

#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/send_message.h"
#include "fl_objects/fishing/fishing_events.h"

namespace fc::fishing {

// Builds the wire message for one OutMsg (exposed for tests: encode and compare bytes).
inline std::unique_ptr<net::Message> to_net_message(const OutMsg& m) {
  return std::visit(
      [](const auto& v) -> std::unique_ptr<net::Message> {
        using V = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<V, MsgFishingReadyReq>) {
          return std::make_unique<net::msg::FishingReadyReq>();
        } else if constexpr (std::is_same_v<V, MsgThrowCorkReq>) {
          auto n = std::make_unique<net::msg::ThrowCorkReq>();
          n->cast_x = v.cast_x;
          n->cast_z = v.cast_z;
          n->power = v.power;
          return n;
        } else if constexpr (std::is_same_v<V, MsgStrikeFishTrade>) {
          auto n = std::make_unique<net::msg::StrikeFishTrade>();
          n->object_id = v.object_id;
          n->strike_flag = v.strike_flag;
          return n;
        } else if constexpr (std::is_same_v<V, MsgFightingStartTrade>) {
          auto n = std::make_unique<net::msg::FightingStartTrade>();
          n->object_id = v.object_id;
          n->f1 = v.fish_id;
          return n;
        } else if constexpr (std::is_same_v<V, MsgFightingMotionTrade>) {
          auto n = std::make_unique<net::msg::FightingMotionTrade>();
          n->object_id = v.object_id;
          n->motion = v.motion;
          n->f2 = v.flag;
          return n;
        } else if constexpr (std::is_same_v<V, MsgFightingFinishReq>) {
          auto n = std::make_unique<net::msg::FightingFinishReq>();
          n->result = v.result;
          n->total_ability = v.total_ability;
          n->fish_or_monster_id = v.fish_or_monster_id;
          n->ftol_u32 = v.ftol_u32;
          n->flag = v.flag;
          n->s0 = v.s0;
          n->s1 = v.s1;
          n->s2 = v.s2;
          n->s3 = v.s3;
          n->s4 = v.s4;
          n->xor_checksum = v.xor_checksum;
          return n;
        } else if constexpr (std::is_same_v<V, MsgUpdateMonsterHpReq>) {
          auto n = std::make_unique<net::msg::UpdateMonsterHpReq>();
          n->f0 = v.f0;
          return n;
        } else {
          auto n = std::make_unique<net::msg::CollectBaitFinishReq>();
          n->f0 = v.f0;
          return n;
        }
      },
      m);
}

// Sends with the original sender functions (all on the game connection, limiter slot -1).
inline void send_all(net::NetClient& net, const std::vector<OutMsg>& msgs) {
  for (const OutMsg& m : msgs) {
    std::visit(
        [&](const auto& v) {
          using V = std::decay_t<decltype(v)>;
          auto base = to_net_message(OutMsg{v});
          if constexpr (std::is_same_v<V, MsgFishingReadyReq>) {
            net::send_fishing_ready_req(net, static_cast<const net::msg::FishingReadyReq&>(*base));
          } else if constexpr (std::is_same_v<V, MsgThrowCorkReq>) {
            net::send_throw_cork_req(net, static_cast<const net::msg::ThrowCorkReq&>(*base));
          } else if constexpr (std::is_same_v<V, MsgStrikeFishTrade>) {
            net::send_strike_fish_trade(net, static_cast<const net::msg::StrikeFishTrade&>(*base));
          } else if constexpr (std::is_same_v<V, MsgFightingStartTrade>) {
            net::send_fighting_start_trade(net, static_cast<const net::msg::FightingStartTrade&>(*base));
          } else if constexpr (std::is_same_v<V, MsgFightingMotionTrade>) {
            net::send_fighting_motion_trade(net, static_cast<const net::msg::FightingMotionTrade&>(*base));
          } else if constexpr (std::is_same_v<V, MsgFightingFinishReq>) {
            net::send_fighting_finish_req(net, static_cast<const net::msg::FightingFinishReq&>(*base));
          } else if constexpr (std::is_same_v<V, MsgUpdateMonsterHpReq>) {
            net::send_update_monster_hp_req(net, static_cast<const net::msg::UpdateMonsterHpReq&>(*base));
          } else {
            net::send_collect_bait_finish_req(net,
                                              static_cast<const net::msg::CollectBaitFinishReq&>(*base));
          }
        },
        m);
  }
}

}  // namespace fc::fishing
