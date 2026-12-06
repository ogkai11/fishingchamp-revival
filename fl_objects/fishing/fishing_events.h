// What the headless fishing core asks the rest of the game to do: messages to send, animations,
// sounds, UI broadcasts. The core never renders or sends anything itself; G4a/G4b drain these
// lists every frame (fl_objects/fishing/net_adapter.h turns OutMsg into fl_network messages).
#pragma once

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace fc::fishing {

// ------------------------------------------------------------------ outgoing messages
// Field names follow the generated fl_network structs (data/protocol/messages.json).
struct MsgFishingReadyReq {};                 // 0xCE, (S2 begin)
struct MsgThrowCorkReq {
  float cast_x = 0, cast_z = 0, power = 0;
};
struct MsgStrikeFishTrade {
  std::int32_t object_id = 0;
  std::uint8_t strike_flag = 0;               // 1 = hooked (result 2), 0 = miss/fail
};
struct MsgFightingStartTrade {                // 0xD7, (S5 begin)
  std::int32_t object_id = 0;
  std::uint32_t fish_id = 0;                  // generated name "f1"
};
struct MsgFightingMotionTrade {
  std::int32_t object_id = 0;
  std::uint8_t motion = 0;                    // avatar animation id
  std::uint8_t flag = 0;                      // generated name "f2"
};
struct MsgFightingFinishReq {
  std::uint8_t result = 0;                    // 1 caught, 0 lost
  std::int32_t total_ability = 0;
  std::uint32_t fish_or_monster_id = 0;       // fish id
  std::uint32_t ftol_u32 = 0;                 // ftol(score): arrow (system), 0 for fish 94 lost
  std::uint8_t flag = 0;                      // tutorial step 6 flag (always 0 outside the tutorial)
  std::int16_t s0 = 0, s1 = 0, s2 = 0, s3 = 0;  // 2C0/2E0/300
  std::uint16_t s4 = 0;                       // (player HP)
  std::int16_t xor_checksum = 0;              // s0 ^ s1 ^ s2 ^ s3 ^ s4
};
struct MsgUpdateMonsterHpReq {                // 0x248, (fish 94 only, every 3 s)
  std::int32_t f0 = 0;
};
struct MsgCollectBaitFinishReq {              // 0x229, (S10 bait collecting)
  std::int32_t f0 = 0;
};
using OutMsg = std::variant<MsgFishingReadyReq, MsgThrowCorkReq, MsgStrikeFishTrade,
                            MsgFightingStartTrade, MsgFightingMotionTrade, MsgFightingFinishReq,
                            MsgUpdateMonsterHpReq, MsgCollectBaitFinishReq>;

const char* out_msg_name(const OutMsg& m);

// ------------------------------------------------------------------ side effects
enum class Ev : std::uint8_t {
  kAvatarAnim,    // a = animation id, b = loop flag (SetAnimation)
  kSound,         // a = sound id, b = loop (on the sound manager)
  kSoundStop,
  kSoundLoop,
  kFightSound,    // a = sound id, b = loop (fight sound bank)
  kFightSoundStop,
  kUi,            // a = UI message id, b = argument (broadcast)
  kText,          // a = game-text id (GAMEIN row / tag), b = colour 100
  kTip,
  kAnnounce,
  kVisibility,    // a = bit0 bait bit1 cork bit2 bit3 line
  kCastCursor,    // a = 0/1 (CastingPt.i3d)
  kCorkClip,      // s = clip name, b = loop flag (on the cork model)
  kCorkWave,      // CKWAVE water ring at the cork, f = scale 0.37
  kCamera,        // a = camera mode request
  kHint,          // a = hint kind (strike hint / strength), b = value
  kFishState,     // a = FLFish state: 0 idle(0x5C4) 1 hooked(0x5D8) 2 lifted(0x5EC)
  kCursorMode,    // a = MainGame cursor mode
  kAvatarYaw,     // f = yaw change (rad) b = 0; b = 1: f = absolute aim angle
  kAvatarStep,    // f = distance moved back this frame (S7 rise arc)
  kTurnToCork,    // face the cork position
  kLog,           // s = log line (cp1252 text)
  kSfx,           // a = SFX index (SFXE\SFX%02d; G4a)
  kAnnounceStop,  // a = announcement id to stop; 0 = rows 0x19..0x1B, 0x21, 0x22; -1 = 0x19..0x22 (FIX6)
  kRodVisible,    // a = 0/1: the shown rod model (avatar -> +4; S8; FIX3)
};
struct Event {
  Ev kind;
  int a = 0;
  int b = 0;
  float f = 0.0f;
  std::string s;
};

struct Events {
  std::vector<OutMsg> messages;
  std::vector<Event> events;

  void send(OutMsg m) { messages.push_back(std::move(m)); }
  void push(Ev k, int a = 0, int b = 0, float f = 0.0f, std::string s = {}) {
    events.push_back(Event{k, a, b, f, std::move(s)});
  }
  void clear() {
    messages.clear();
    events.clear();
  }
  // Helpers for tests and logs.
  int count(Ev k, int a) const;
  bool has(Ev k, int a) const { return count(k, a) > 0; }
};

}  // namespace fc::fishing
