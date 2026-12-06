#include "fl_objects/fishing/fishing_core.h"

#include <cmath>
#include <cstdio>

#include "fl_data/item_manager.h"
#include "fl_objects/fishing/fishing_tables.h"
#include "fl_objects/fishing/orig_math.h"

namespace fc::fishing {

namespace T = tables;
namespace A = tables::anim;

namespace {
constexpr int kBossFish = 0x5E;  // fish 94 "8thFishGod"
// UI message ids (broadcasts).
constexpr int kUiFightPanel = 0x2082134, kUiFightPanel2 = 0x2082151, kUiLostPanel = 0x2082150,
              kUiLineHud = 0x2082130, kUiFightExtra = 0x2082155, kUiFishingPanel = 0x2082102,
              kUiCatalog = 0x2082109, kUiCursorHint = 0x2089902, kUiMessageBox = 0x2089000,
              kUiCollectBait = 0x2012142;
// UI panels looked up by address (G4b, docs/fight.md):
// close; the value is not an argument,
// hint 0..3, boss gauges.
constexpr int kPanelMiniMap = 0xDB3C20, kPanelCorkFrame = 0xDB3C48, kPanelBoss = 0xDB3AD0;
}  // namespace

const char* out_msg_name(const OutMsg& m) {
  static const char* const names[] = {"FishingReadyReq",     "ThrowCorkReq",       "StrikeFishTrade",
                                      "FightingStartTrade",  "FightingMotionTrade", "FightingFinishReq",
                                      "UpdateMonsterHpReq",  "CollectBaitFinishReq"};
  return names[m.index()];
}

int Events::count(Ev k, int a) const {
  int n = 0;
  for (const auto& e : events) {
    if (e.kind == k && e.a == a) ++n;
  }
  return n;
}

FishingCore::FishingCore(const FishingConfig& cfg, AnimationPort& anim, std::uint32_t seed)
    : cfg_(cfg), anim_port_(&anim), rng_(seed) {
  tension_.init(cfg_.fighting);
  reel_proc_.reply_keyboard = static_cast<double>(cfg_.fighting.reply_keyboard);
  reel_proc_.reply_mouse = static_cast<double>(cfg_.fighting.reply_mouse);
}

const data::FishRecord* FishingCore::fish_record(int id) const {
  if (cfg_.fish == nullptr || id < 0) return nullptr;
  return cfg_.fish->find(static_cast<std::uint16_t>(id));
}

tension::FishFightColumns FishingCore::fish_columns() const {
  tension::FishFightColumns c;
  if (const auto* r = fish_record(tension_.arrow.fish_id_)) {
    c.f5109 = r->fl5109();
    c.f510a = r->fl510a();
    c.f510b = r->fl510b();
    c.f510c = r->f510c;
  }
  return c;
}

bool FishingCore::pressed(int key) {
  if (!pressed_.test(static_cast<std::size_t>(key))) return false;
  pressed_.reset(static_cast<std::size_t>(key));  // the LeInputDI8 latch fires once
  return true;
}

void FishingCore::play(int id, bool loop, Events& out) {
  anim_ = id;
  anim_port_->play_avatar(id, loop);
  out.push(Ev::kAvatarAnim, id, loop ? 1 : 0);
}

void FishingCore::motion(int id, Events& out) {
  out.send(MsgFightingMotionTrade{cfg_.object_id, static_cast<std::uint8_t>(id), 0});
}

void FishingCore::visibility(int bait, int cork, int aux, int line, Events& out) {
  out.push(Ev::kVisibility, (bait ? 1 : 0) | (cork ? 2 : 0) | (aux ? 4 : 0) | (line ? 8 : 0));
}

// ---------------------------------------------------------------- driver
void FishingCore::set_state(int s) {
  if (state_ != s) pending_ = s;
}

void FishingCore::run_fsm(Events& out) {
  if (pending_ >= 0) {
    const int next = pending_;
    end(state_, out);
    pending_ = -1;
    state_ = next;
    begin(next, out);
  }
  tick(state_, out);
}

void FishingCore::begin(int s, Events& out) {
  switch (s) {
    case kSeated: s2_begin(out); break;
    case kCast: s3_begin(out); break;
    case kBite: s4_begin(out); break;
    case kHookSet: s5_begin(out); break;
    case kFight: s6_begin(out); break;
    case kRise: s7_begin(out); break;
    case kLift: s8_begin(out); break;
    case kStand:
      line_mode_ = 6;
      play(A::kIdle, true, out);
      visibility(1, 0, 0, 0, out);
      out.push(Ev::kCursorMode, 1);
      break;
    case kState9:
      play(0x3A, true, out);
      break;
    case kCollectBait:
      busy_ = 1;
      play(0x29, false, out);
      out.push(Ev::kUi, kUiCollectBait, 2);
      out.push(Ev::kSound, 0x1D, 0);
      break;
    case kState11:
      act_b_ = 0;
      busy_ = 1;
      play(0x26, false, out);
      break;
    case kEmote: {
      if (sub_a4_ == 3) sub_a4_ = 0;
      static constexpr int kEmoteAnim[7] = {0x2F, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35};
      if (act_a_ >= 10 && act_a_ <= 16) play(kEmoteAnim[act_a_ - 10], act_a_ == 0xE, out);
      break;
    }
    case kState13:
      sub_a4_ = 3;
      busy_ = 1;
      play(A::kIdle, true, out);
      break;
    default:
      break;
  }
}

void FishingCore::start_activity(int state, int a, int b) {
  act_a_ = a;
  act_b_ = b;
  set_state(state);
}

void FishingCore::s10_update(Events& out) {
  switch (anim_) {
    case 0x29:
      if (!playing()) play(0x2A, false, out);
      return;
    case 0x2A:
      if (!playing()) {
        act_count_ -= 1;
        if (act_count_ < 1) {
          play(0x2B, false, out);
          out.push(Ev::kUi, kUiCollectBait, 1);
          act_count_ = 4;
          out.send(MsgCollectBaitFinishReq{act_a_});
          return;
        }
        play(0x2A, false, out);
      }
      return;
    case 0x2B:
      if (!playing()) {
        static constexpr int kEnd[3] = {0x2C, 0x2D, 0x2E};
        static constexpr int kSnd[3] = {0x20, 0x1E, 0x1F};
        if (act_b_ >= 0 && act_b_ <= 2) {
          play(kEnd[act_b_], false, out);
          out.push(Ev::kSound, kSnd[act_b_], 0);
        }
      }
      return;
    case 0x2C: case 0x2D: case 0x2E:
      if (!playing()) {
        busy_ = 0;
        play(A::kIdle, false, out);
        act_b_ = 0xFF;
      }
      return;
    default:
      return;
  }
}

void FishingCore::s11_update(Events& out) {
  switch (anim_) {
    case 0x26:
      if (!playing()) play(0x27, false, out);
      return;
    case 0x27:
      if (!playing()) {
        if (act_b_ != 0) {
          play(0x28, false, out);
          act_b_ = 0;
        } else {
          play(0x27, false, out);
        }
      }
      return;
    case 0x28:
      if (!playing() && act_a_ >= 0 && act_a_ <= 2) play(0x2C + act_a_, false, out);
      return;
    case 0x2C: case 0x2D: case 0x2E:
      if (!playing()) {
        busy_ = 0;
        set_state(kStand);
      }
      return;
    default:
      return;
  }
}

void FishingCore::tick(int s, Events& out) {
  switch (s) {
    case kSeated: s2_update(out); break;
    case kCast: s3_update(out); break;
    case kBite: s4_update(out); break;
    case kHookSet: s5_update(out); break;
    case kFight: s6_update(out); break;
    case kRise: s7_update(out); break;
    case kLift: s8_update(out); break;
    case kState9:
      if (!playing()) set_state(kStand);
      break;
    case kCollectBait: s10_update(out); break;
    case kState11: s11_update(out); break;
    case kEmote:
      if (!playing() && act_a_ != 0xE) set_state(kStand);
      break;
    case kState13:
      if (sub_a4_ != 3) {
        if (anim_ == 0x2D || anim_ == 0x2E) {
          if (!playing()) {
            busy_ = 0;
            set_state(kStand);
          }
        } else if (act_a_ == 1) {
          play(0x2D, false, out);
        } else if (act_a_ == 2) {
          play(0x2E, false, out);
        }
      }
      break;
    default:
      break;  // S0/S1 belong to G3
  }
}

void FishingCore::end(int s, Events& out) {
  switch (s) {
    case kCast: s3_end(out); break;
    case kBite: s4_end(out); break;
    case kFight: s6_end(out); break;
    case kRise:
      s7_t_ = 0;
      break;
    case kLift: s8_end(out); break;
    case kCollectBait:
      out.push(Ev::kSoundStop, 0x1D);
      out.push(Ev::kUi, kUiCollectBait, 1);
      act_count_ = 4;
      break;
    case kEmote:
      act_a_ = 0;
      break;
    default: break;  // S2 end is tutorial-only; S11 end is a MainGame call
  }
}

// ---------------------------------------------------------------- frame
void FishingCore::update(const FrameInput& in, Events& out) {
  in_ = in;
  pressed_ = in.key_pressed;
  // MainGame mouse messages: 3 down, 4 up, 6/7 right button.
  if (in.lbutton_down) reel_proc_.lbutton = 1;   // (+ sets the cursor)
  if (in.rbutton_down) reel_proc_.rbutton = 1;
  if (in.rbutton_up) reel_proc_.rbutton = 0;
  if (in.lbutton_up) {
    click(out);
    reel_proc_.lbutton = 0;
  }
  main_game_fight_keys(out);  // (fight block)
  run_fsm(out);
  if (tension_on_ != 0) animate_tension(out);
}

// lines: only while the tension system is enabled.
void FishingCore::main_game_fight_keys(Events& out) {
  if (!tension_.enabled()) return;
  if (cfg_.control_scheme == 0) {
    ReelKeys k;
    k.right = in_.key_down.test(dik::kD) || in_.key_down.test(dik::kRight);
    k.left = in_.key_down.test(dik::kA) || in_.key_down.test(dik::kLeft);
    const double step = reel_keyboard_rotate(reel_proc_, in_.dt, k);
    if (reel_proc_.dir != -1) tension_.round.knob_angle = step;
  }
  // W / UP: (held -> W-FishSpeed, released -> 1.0).
  if (in_.key_down.test(dik::kW) || in_.key_down.test(dik::kUp)) {
    tension_.arrow.set_speed_key(true);
  } else if (pressed(dik::kW) || pressed(dik::kUp)) {
    tension_.arrow.set_speed_key(false);
  }
  // S / DOWN: (UI), key '1': (UI).
  if (in_.key_down.test(dik::kS) || in_.key_down.test(dik::kDown)) out.push(Ev::kUi, 0x4A5D40, 1);
  else if (pressed(dik::kS) || pressed(dik::kDown)) out.push(Ev::kUi, 0x4A5D40, 0);
  if (pressed(dik::k1)) out.push(Ev::kUi, 0x4A5D50, 1);
  if (pressed(dik::kSpace) && space_hint_ != 0 && space_done_ == 0) space_done_ = 1;
}

// FIX6: on the tension system (fl_objects/tension/fight_skills.h).
int FishingCore::critical(int tier, Events& out) {
  if (!tension_.enabled()) return -1;
  tension::SkillContext sc;
  sc.fish = &fish_;
  sc.turn_a = &reel_.turn_a;
  sc.turn_b = &reel_.turn_b;
  sc.ev = &out;
  sc.rng = &rng_;
  return tension_.skills.critical(tension_, tier, player_.s2, sc);  // focus power
}

int FishingCore::fish_skill(int a, int b, Events& out) {
  if (!tension_.enabled()) return -1;
  tension::SkillContext sc;
  sc.fish = &fish_;
  sc.turn_a = &reel_.turn_a;
  sc.turn_b = &reel_.turn_b;
  sc.ev = &out;
  sc.rng = &rng_;
  return tension_.skills.fish_skill(tension_, a, b, fish_.category == 1, sc);
}

// via the avatar update.
void FishingCore::animate_tension(Events& out) {
  tension::ArrowContext ctx;
  ctx.turn_a = &reel_.turn_a;
  ctx.turn_b = &reel_.turn_b;
  ctx.fish = &fish_;
  ctx.player_hp = &player_.hp;
  ctx.player_max_hp = player_.max_hp;
  ctx.game_state = cfg_.game_state;
  ctx.control_scheme = cfg_.control_scheme;
  ctx.input_enabled = true;
  ctx.space_hint_done = space_done_ != 0;
  ctx.rng = &rng_;
  ctx.ev = &out;
  tension_.animate(in_.dt, fish_columns(), ctx);
  if (ctx.lost) finish(0, out);
}

// ---------------------------------------------------------------- entry points
void FishingCore::enter_seated(Events& out) {
  aim_angle_ = 0.0f;  // when the sit turn ends (G4a)
  if (anim_ != A::kSit) play(A::kSit, false, out);  // S1 leaves the avatar in the sit clip
  set_state(kSeated);
}

void FishingCore::on_throw_cork_reply(std::uint8_t status, float game_hour, bool has_chemilight,
                                      Events& out) {
  if (status != 1) return;
  casting_ = 0;
  if (state_ != kCast) set_state(kCast);
  out.push(Ev::kCastCursor, 0);
  out.push(Ev::kUi, kPanelMiniMap, 1);
  if (player_.level < 11 && !has_chemilight) {
    if ((21.5f <= game_hour && game_hour <= 24.0f) || (0.0f <= game_hour && game_hour < 5.25f)) {
      out.push(Ev::kTip, 8);  // "use a Chemilight at night"
    }
  }
}

// (local player path), then.
void FishingCore::on_bite(std::int32_t object_id, std::uint32_t /*a*/, std::uint32_t fish_id,
                          float size, Events& out) {
  if (object_id != cfg_.object_id) return;
  if (anim_ == A::kReelIn) return;  // ignored while reeling in
  const int id = static_cast<int>(fish_id);
  fish_.set_raw_size(size);
  fish_.fish_id = id;
  const data::FishRecord* rec = fish_record(id);
  fish_.category = rec ? rec->f5103 : 0;
  if (id != kBossFish) {
    if (anim_ != A::kImpatient) cork_landed_ = 0;
    float d = size * (rec ? rec->fl5106() : 0.0f);
    if (player_.level < 11) d = d * T::kBeginnerSizeScale;
    fish_.set_distance(d);
    fish_.flag28 = 0;
    set_state(kBite);
  } else {
    fish_.flag28 = 1;
  }
  // on the tension arrow.
  tension_.arrow.setup_fish(size, id, rec ? rec->fl5109() : 0.0f, fish_);
  out.push(Ev::kCursorMode, 1);
}

void FishingCore::on_strike_reply(const StrikeReplyData& r, Events& out) {
  tension_on_ = 1;
  if (r.fish_id != static_cast<std::uint32_t>(kBossFish)) {
    fish_.flag28 = 0;
    out.push(Ev::kSfx, 0xC, 0);  // (not the fight bank)
    out.push(Ev::kAnnounce, 10);
  }
  tension_.table.build(r.p0, r.p1, r.p2, r.p3, r.p4);
  const data::FishRecord* rec = fish_record(static_cast<int>(r.fish_id));
  if (rec != nullptr && rec->f5103 != 0) {
    out.push(Ev::kUi, kPanelBoss, r.gauge_a);  // boss gauges
    reply_flag_ = r.flag;
  }
}

void FishingCore::on_fighting_finish_reply(std::uint8_t status, const CatchRecord& rec, Events& out) {
  if (status == 2) {
    fish_.fish_id = -1;
    stand_up(out);
    set_state(kRise);
    result_ = 2;
    fight_cleanup(out);
    out.push(Ev::kAnnounce, 0x18);
    out.push(Ev::kUi, kUiLostPanel, 0);
    return;
  }
  if (status == 1) {
    last_catch_ = rec;
    // push 0Ch: EFFECT row 0x0C = WIN (FIX3; the port
    // pushed 0, the world-space row B0001.I2E, so nothing was drawn).
    out.push(Ev::kAnnounce, 0x0C);
    const data::FishRecord* fr = fish_record(static_cast<int>(rec.fish_id));
    if (fr == nullptr || fr->f5103 == 0) {
      result_ = 1;  // keep-net add when category 3
      out.push(Ev::kText, 0x441030, static_cast<int>(rec.fish_id));  // "%s %.2fcm%s You earned %d %s"
    } else {
      result_ = 1;
    }
    if (rec.reward_item_key != 0) out.push(Ev::kUi, 0x2082104, 2);  // reward popup
    return;
  }
  // 0 and unknown statuses: fish escaped, stay seated.
  fish_.fish_id = -1;
  result_ = 2;
  fight_cleanup(out);
  out.push(Ev::kSoundStop, 0x15);
  out.push(Ev::kSound, 8, 0);
  out.push(Ev::kAnnounce, 0xD);
}

void FishingCore::stand_up(Events& out) {
  out.push(Ev::kCastCursor, 0);
  out.push(Ev::kUi, kUiFishingPanel, 1);
  out.push(Ev::kUi, kUiCatalog, 1);
  out.push(Ev::kUi, kUiLineHud, 1);
  set_state(kStand);
}

// ---------------------------------------------------------------- click
void FishingCore::click(Events& out) {
  if (anim_ == A::kReady) {
    cast(out);
  } else if (anim_ == A::kCorkFloat) {
    play(A::kReelIn, false, out);
    motion(A::kReelIn, out);
    set_state(kSeated);
    visibility(0, 1, 1, 0, out);       // line off
    out.push(Ev::kUi, kUiLineHud, 1);
  }
  // leaving the catch display.
  if (line_mode_ == 5) {
    line_mode_ = 0;
    play(A::kSit, false, out);
    set_state(kSeated);
    out.push(Ev::kCamera, 1);
  }
}

bool FishingCore::cast(Events& out) {
  CastEquipment eq = equip_;
  eq.casting = casting_ != 0;
  switch (cast_precheck(eq)) {
    case CastCheck::kAlreadyCasting: return true;
    case CastCheck::kNoBait: out.push(Ev::kText, 0x16, 100); return false;
    case CastCheck::kNoFloat: out.push(Ev::kText, 0x17, 100); return false;
    case CastCheck::kNoHook: out.push(Ev::kText, 0x18, 100); return false;
    case CastCheck::kRodBroken: out.push(Ev::kUi, kUiMessageBox, 0xFB); return false;
    case CastCheck::kAreaBlocked: out.push(Ev::kText, 0xDB3104, 100); return false;
    case CastCheck::kKeepNetFull:
      out.push(Ev::kText, 0x1E, 100);
      if (player_.level < 11) out.push(Ev::kTip, 6);
      return false;
    case CastCheck::kOk: break;
  }
  cast_y_ = T::kCorkLandingY;
  if (!cast_point_set_) {
    const float a = cfg_.base_yaw + aim_angle_;
    cast_x_ = cfg_.origin_x + cfg_.cast_distance * std::sin(a);
    cast_z_ = cfg_.origin_z + cfg_.cast_distance * std::cos(a);
  }
  const int style = cast_style(aim_angle_);
  fish_.fish_id = -1;
  out.send(MsgThrowCorkReq{cast_x_, cast_z_, cast_power(style, cfg_.char_type)});
  casting_ = 1;
  return true;
}

// ---------------------------------------------------------------- S2
void FishingCore::s2_begin(Events& out) {
  out.send(MsgFishingReadyReq{});
  line_mode_ = 0;
  out.push(Ev::kCastCursor, 0);
  visibility(0, 0, 0, 0, out);
  out.push(Ev::kUi, kUiCursorHint, 1);
  out.push(Ev::kCursorMode, 1);
}

void FishingCore::s2_update(Events& out) {
  switch (anim_) {
    case A::kSit:
      if (!playing()) {
        play(A::kReady, true, out);
        visibility(0, 1, 1, 1, out);
        if (aim_angle_ == 0.0f) out.push(Ev::kTurnToCork, 0);  // cast point reset
        out.push(Ev::kCastCursor, 1);
        prev_x_ = in_.cursor_x;
        prev_y_ = in_.cursor_y;
      }
      return;
    case A::kReady: {
      const int dx = in_.cursor_x - prev_x_;
      const AimResult r = aim_step(aim_angle_, dx, in_.aim_facing_positive);
      if (r.changed) {
        aim_angle_ = r.angle;
        if (r.clamped) out.push(Ev::kAvatarYaw, 0, 1, r.angle);
        else if (r.yaw_delta != 0.0f) out.push(Ev::kAvatarYaw, 0, 0, r.yaw_delta);
        prev_x_ = in_.cursor_x;
      }
      return;
    }
    case A::kReelIn:
      if (playing()) return;
      [[fallthrough]];
    case 1: case 2: case A::kStrikeMiss:
    case 0x1E: case 0x1F: case 0x20: case 0x21: case 0x22: case 0x23: case 0x24: case 0x25:
      play(A::kSit, false, out);
      return;
    case A::kStrikeFail: case 0x14: case 0x16: case 0x18:
      play(A::kSit, false, out);
      motion(A::kSit, out);
      return;
    case A::kLost:
      if (!playing()) {
        play(A::kSit, false, out);
        motion(A::kSit, out);
      }
      return;
    default:
      return;
  }
}

// ---------------------------------------------------------------- S3
void FishingCore::s3_begin(Events& out) {
  cast_style_ = cast_style(aim_angle_);
  int cast_anim = -1;
  if (fish_.fish_id == kBossFish || cfg_.costume == 0x1E) {
    cast_style_ = 3;
    cast_anim = A::kCastBoss;
  } else if (cast_style_ == 1) {
    cast_anim = 8;
  } else if (cast_style_ == 2) {
    cast_anim = 9;
  } else if (cast_style_ == 3) {
    cast_anim = 10;
  }
  if (cast_anim >= 0) {
    play(cast_anim, false, out);
    motion(cast_anim, out);
  }
  line_mode_ = 1;
  visibility(0, 1, 1, 1, out);
  cork_landed_ = 0;
  out.push(Ev::kTurnToCork, 1);
  out.push(Ev::kCorkWave, 1, 0, 0.37f);  // CKWAVE (0x3EBD70A4) at the cork
  bob_t_ = 0;
  bob_period_ = static_cast<float>(rng_.rand()) * T::kRandToUnit * T::kFour - T::kTwo;
  out.push(Ev::kUi, kPanelCorkFrame, 0);
  monster_hp_t_ = 0;                    // boss timer
  out.push(Ev::kUi, kUiCursorHint, 1);
}

void FishingCore::s3_update(Events& out) {
  switch (anim_) {
    case 8: case 9: case 10: case 0xB: {
      if (!playing()) out.push(Ev::kUi, kUiLineHud, 2);
      if (!playing()) play(A::kCorkFloat, true, out);
      if (cork_landed_ == 0) {
        const int idx = cast_style_ + cfg_.char_type * 4;
        if (idx >= 0 && idx < 16 &&
            T::kCastLandFrame[static_cast<std::size_t>(idx)] <= anim_port_->avatar_frame()) {
          cork_landed_ = 1;
        }
      }
      return;
    }
    case A::kCorkFloat: {
      bob_t_ = in_.dt + bob_t_;
      if (bob_period_ + T::kBobBase < bob_t_) {
        bob_t_ = 0;
        rng_.srand(in_.wall_time);  // srand(time(NULL))
        bob_period_ = static_cast<float>(rng_.rand()) * T::kRandToUnit * T::kFour - T::kTwo;
        if (rng_.rand() % 10 < 3) {
          play(A::kImpatient, false, out);
          motion(A::kImpatient, out);
        }
      }
      const int cue = player_.level > 20 ? 0 : 1;  // the cork window's float hint, levels <= 20
      if (cue != bite_panel_) {
        bite_panel_ = cue;
        out.push(Ev::kUi, kPanelCorkFrame, cue);
      }
      return;
    }
    case A::kImpatient:
      if (!playing()) {
        bob_t_ = 0;
        play(A::kCorkFloat, true, out);
      }
      return;
    default:
      return;
  }
}

void FishingCore::s3_end(Events& out) {
  out.push(Ev::kCorkWave, 0);
  bite_panel_ = -1;
}

// ---------------------------------------------------------------- S4
void FishingCore::s4_begin(Events& out) {
  if (anim_ != A::kImpatient) {
    static constexpr int kBiteSound[4] = {0xF, 0xC, 0xF, 0xE};
    if (cfg_.char_type >= 0 && cfg_.char_type < 4) out.push(Ev::kSound, kBiteSound[cfg_.char_type], 0);
    play(A::kBiteReact, false, out);
  }
  can_miss_ = 1;
  strike_.strike_frame = T::kMinusOne;
  strike_.mode = 0;
  strike_on_ = 0;
  line_mode_ = 2;
  visibility(0, 1, 1, 1, out);
}

void FishingCore::s4_update(Events& out) {
  switch (anim_) {
    case A::kImpatient:
      if (!playing()) {
        cork_landed_ = 0;
        play(A::kBiteReact, false, out);
      }
      break;
    case A::kBiteReact:
      if (!playing()) {
        prev_x_ = in_.cursor_x;
        strike_on_ = 1;
        prev_y_ = in_.cursor_y;
        strike_.prev_x = prev_x_;
        strike_.prev_y = prev_y_;
        play(A::kBiteWait, true, out);
      }
      break;
    case A::kBiteWait:
      strike_check(out);
      break;
    case A::kStrikeMiss:
      if (!playing()) {
        out.send(MsgStrikeFishTrade{cfg_.object_id, 0});
        set_state(kSeated);
      }
      break;
    case A::kStrike:
      if (!playing()) {
        if (strike_.mode == 2) {
          set_state(kHookSet);
        } else if (strike_.mode == 3) {
          out.push(Ev::kSound, 8, 0);
          play(A::kStrikeFail, false, out);
          visibility(0, 0, 0, 0, out);
        }
      }
      break;
    case A::kStrikeFail:
      if (!playing()) set_state(kSeated);
      break;
    default:
      break;
  }
}

void FishingCore::s4_end(Events& out) {
  anim_port_->play_cork("Cork_000", false);
  out.push(Ev::kCorkClip, 0, 0, 0.0f, "Cork_000");
  cork_.remaining = 2;
}

void FishingCore::strike_check(Events& out) {
  if (strike_on_ == 0) return;
  // Prelude: pick the next cork clip when none plays; out of clips -> late miss.
  if (!anim_port_->cork_has_clip() || !anim_port_->cork_playing()) {
    int picked = 0;
    if (cfg_.cork != nullptr) {
      CorkPickInput ci;
      ci.cork_index = cfg_.cork_index;
      ci.fish_id = fish_.fish_id;
      ci.raw_size = fish_.raw_size;
      ci.level = player_.level;
      ci.game_state = cfg_.game_state;
      ci.beginner_flag = cfg_.beginner_flag;
      const CorkPick p = pick_cork_clip(cork_, *cfg_.cork, ci, rng_);
      if (p.space_consumed) pressed_.reset(dik::kSpace);
      if (!p.clip.empty()) {
        anim_port_->play_cork(p.clip, p.loop);
        out.push(Ev::kCorkClip, 0, p.loop ? 1 : 0, 0.0f, p.clip);
        out.push(Ev::kLog, 0, 0, 0.0f, "Cork Ani: " + p.clip);
      }
      if (p.hint_strength >= 0) out.push(Ev::kHint, 0x43D3E0, p.hint_strength);
      picked = p.result;
    }
    if (picked == 0 && can_miss_ != 0) {
      can_miss_ = 0;
      strike_.mode = 3;
      out.send(MsgStrikeFishTrade{cfg_.object_id, 0});
      play(A::kStrike, false, out);
      out.push(Ev::kUi, kUiLineHud, 1);
      if (player_.level > 10 && player_.level < 0x15) out.push(Ev::kHint, 0x43D3F0, 2);
    }
  }
  StrikeInput si;
  si.mouse_x = in_.cursor_x;
  si.mouse_y = in_.cursor_y;
  si.dt = in_.dt;
  si.space_pressed = pressed(dik::kSpace);
  si.level = player_.level;
  si.cork_frame = anim_port_->cork_frame();
  si.cork_a = cork_.a;
  si.cork_b = cork_.b;
  si.cork_c = cork_.c;
  const StrikeResult r = strike_step(strike_, si);
  switch (r.outcome) {
    case StrikeOutcome::kHook:
      strike_grade(r.window_min, r.window_max, si.cork_frame, out);
      strike_result(2, out);
      break;
    case StrikeOutcome::kFail:
      strike_result(3, out);
      out.push(Ev::kUi, kPanelCorkFrame, 0);
      if (cfg_.game_state == 7 && r.fail_hint != 0) out.push(Ev::kHint, 0x43D3F0, r.fail_hint);
      break;
    default:
      break;
  }
}

void FishingCore::strike_result(int result, Events& out) {
  strike_.mode = result;
  out.send(MsgStrikeFishTrade{cfg_.object_id, static_cast<std::uint8_t>(result == 2 ? 1 : 0)});
  out.push(Ev::kCursorMode, 1);
  strike_on_ = 0;
  play(A::kStrike, false, out);
  out.push(Ev::kUi, kUiLineHud, 1);
}

// grade of a hooked strike and its distance bonus.
void FishingCore::strike_grade(float mn, float mx, float f, Events& out) {
  const float pct = ((f - mn) / (mx - mn)) * 100.0f;
  int grade;
  if (pct < T::kGrade1Below) grade = 1;
  else if (pct < T::kGrade2Below) grade = 2;
  else if (pct <= T::kGrade3Max) grade = 3;
  else grade = 0;
  const float bonus_pct = T::kGradeBonusPct[static_cast<std::size_t>(grade)];
  const float dist = fish_.distance;
  float cut = dist * 0.01f * bonus_pct;
  if (dist <= cut) cut = dist;
  tension_.arrow.score_ += cut;
  tension_.arrow.total_gain_ += cut;
  fish_.distance = dist - cut;
  if (grade != 0) out.push(Ev::kAnnounce, grade == 1 ? 0x32 : (grade == 2 ? 0x31 : 0x30));
  out.push(Ev::kHint, 0x4262E0, grade);
}

// ---------------------------------------------------------------- S5
void FishingCore::s5_begin(Events& out) {
  switch (fish_.size_grade) {          // on the fish
    case 1: play(0x14, false, out); break;
    case 2: play(0x16, false, out); break;
    case 3: play(0x18, false, out); break;
    default: break;
  }
  visibility(0, 0, 0, 1, out);
  line_mode_ = 3;
  out.push(Ev::kFishState, 1);
  out.send(MsgFightingStartTrade{cfg_.object_id, static_cast<std::uint32_t>(fish_.fish_id)});
}

void FishingCore::s5_update(Events&) {
  if (!playing()) set_state(kFight);
}

// ---------------------------------------------------------------- S6
void FishingCore::s6_begin(Events& out) {
  rng_.srand(in_.wall_time);  // srand(time(NULL))
  reel_reset(reel_, in_.cursor_x, in_.cursor_y, in_.cursor_x, in_.cursor_y);
  tension_.enable(true, fish_columns(), rng_);
  tension_.set_visible(true);
  out.push(Ev::kUi, kUiFightPanel, 2);
  out.push(Ev::kUi, kUiFightPanel2, 2);
  fight_over_ = 0;
  line_mode_ = 4;
  result_ = 0;
  visibility(0, 0, 0, 1, out);
  out.push(Ev::kUi, kPanelMiniMap, 2);  // (at StrikeFishReply)
  out.push(Ev::kSoundLoop, 0x23);
  monster_hp_t_ = 0;
  fight_s_ = 0;                      // rewrite only (FIX4): the fight length for the log
  fight_turns_ = 0;
  fight_hits_ = 0;
}

void FishingCore::s6_update(Events& out) {
  if (fight_over_ == 0) fight_s_ += in_.dt;
  const bool busy = playing();
  if (fight_over_ == 0) {
    if (fish_.distance <= T::kZero) {
      finish(1, out);
      return;
    }
    fight_input(out);
    if (!busy) {
      switch (fish_.size_grade) {
        case 1: play(0x15, false, out); break;
        case 2: play(0x17, false, out); break;
        case 3: play(0x19, false, out); break;
        default: break;
      }
    }
    return;
  }
  if (result_ == 1) {
    set_state(kLift);
    out.push(Ev::kUi, kPanelBoss, 0);
    out.push(Ev::kUi, kUiLostPanel, 1);
  } else if (result_ == 2) {
    if (fish_.fish_id != kBossFish) {
      set_state(kSeated);
      return;
    }
    out.push(Ev::kUi, kUiLostPanel, 1);
  } else if (result_ == 3) {
    stand_up(out);
    set_state(kRise);
    out.push(Ev::kUi, kUiLostPanel, 1);
    fish_.fish_id = -1;
  }
}

void FishingCore::s6_end(Events& out) {
  result_ = 0;
  out.push(Ev::kSoundStop, 0x15);
  out.push(Ev::kFightSoundStop, -1);  // all fight sounds
}

void FishingCore::fight_input(Events& out) {
  // (input enabled) is 1 outside boss effects.
  if (fish_.fish_id == kBossFish) {
    monster_hp_t_ = in_.dt + monster_hp_t_;
    if (T::kMonsterHpPeriod < monster_hp_t_) {
      out.send(MsgUpdateMonsterHpReq{orig::ftol(tension_.arrow.total_gain_)});
      monster_hp_t_ = 0;
      tension_.arrow.total_gain_ = 0;
    }
  }
  if (reel_fight_input(reel_, reel_proc_, cfg_.control_scheme, in_.cursor_x, in_.cursor_y,
                       in_.cursor_x, in_.cursor_y, &out)) {
    // Rewrite only (FIX4): count the reel turns and the hits a turn on the fish's side, the test
    // for the finish log line.
    ++fight_turns_;
    const int side = tension_.arrow.side_;
    if ((reel_.turn_a != 0 && side != 0) || (reel_.turn_b != 0 && side == 0)) ++fight_hits_;
  }
}

void FishingCore::finish(int win, Events& out) {
  const int fish_id = fish_.fish_id;
  MsgFightingFinishReq m;
  m.result = static_cast<std::uint8_t>(win ? 1 : 0);
  m.total_ability = player_.s1 + player_.s2 + player_.s0;
  m.fish_or_monster_id = static_cast<std::uint32_t>(fish_id);
  const float score = (!win && fish_id == kBossFish) ? 0.0f : tension_.arrow.score_;
  m.ftol_u32 = static_cast<std::uint32_t>(orig::ftol(score));
  m.flag = 0;
  tension_on_ = 0;
  m.s0 = static_cast<std::int16_t>(player_.s0);
  m.s1 = static_cast<std::int16_t>(player_.s1);
  m.s2 = static_cast<std::int16_t>(player_.s2);
  m.s3 = static_cast<std::int16_t>(player_.s3);
  m.s4 = static_cast<std::uint16_t>(player_.hp);
  m.xor_checksum = static_cast<std::int16_t>(static_cast<std::uint16_t>(m.s4) ^
                                             static_cast<std::uint16_t>(m.s3) ^
                                             static_cast<std::uint16_t>(m.s2) ^
                                             static_cast<std::uint16_t>(m.s1) ^
                                             static_cast<std::uint16_t>(m.s0));
  out.send(m);
  {  // FIX4 (rewrite only): the fight length, measurable in Log.txt.
    char line[256];
    std::snprintf(line, sizeof(line),
                  "Fight: FightingFinishReq result %d after %.2f s (S6 begin -> finish; fish %d, distance %.0f "
                  "of %.0f left, line HP %d, level %d, scheme %d, reel turns %d, hits %d)",
                  win ? 1 : 0, static_cast<double>(fight_s_), fish_id, static_cast<double>(fish_.distance),
                  static_cast<double>(fish_.distance0),
                  tension_.table.valid ? tension_.table.real(tension_.arrow.round_, 4) : 0, player_.level,
                  cfg_.control_scheme, fight_turns_, fight_hits_);
    out.push(Ev::kLog, 0, 0, fight_s_, line);
  }
  if (!win) {
    result_ = (fish_id == kBossFish) ? 3 : 2;
    out.push(Ev::kSoundStop, 0x15);
    out.push(Ev::kSound, 8, 0);
    out.push(Ev::kAnnounce, 0xD);
  }
  fighting_reset();
  out.push(Ev::kUi, kUiFightPanel, 1);
  out.push(Ev::kUi, kUiFightPanel2, 1);
  reel_clear_turns(reel_);
  tension_.arrow.total_gain_ = 0;
  if (!win) {
    play(A::kLost, false, out);
    visibility(0, 0, 0, 0, out);
    out.push(Ev::kFishState, 0);
  }
  fight_over_ = 1;
  out.push(Ev::kSoundStop, 0x23);
  space_hint_ = 0;
  space_done_ = 0;
  out.push(Ev::kUi, kUiFightExtra, 1);
}

void FishingCore::fight_cleanup(Events& out) {
  if (fish_.fish_id != kBossFish) result_ = 2;
  else result_ = 3;
  fighting_reset();
  out.push(Ev::kUi, kUiFightPanel, 1);
  out.push(Ev::kUi, kUiFightPanel2, 1);
  reel_clear_turns(reel_);
  tension_.arrow.total_gain_ = 0;
  space_hint_ = 0;
  space_done_ = 0;
  out.push(Ev::kSoundStop, 0x23);
  out.push(Ev::kUi, kUiFightExtra, 1);
  // cork off, line off, fish idle.
  tension_on_ = 0;
  visibility(0, 0, 0, 0, out);
  out.push(Ev::kFishState, 0);
  fight_over_ = 1;
}

// with its side effects outside the system.
void FishingCore::fighting_reset() {
  tension_.fighting_reset();
  reel_proc_.vx = 0.0f;     // MainGame
  reel_proc_.vy = 120.0f;
}

// ---------------------------------------------------------------- S7
void FishingCore::s7_begin(Events& out) {
  s7_t_ = 0;
  s7_prev_ = 0;
  play(A::kRise, false, out);
  out.push(Ev::kCamera, 0);
}

void FishingCore::s7_update(Events& out) {
  const bool busy = playing();
  if (anim_ == A::kRise) {
    // Arc back from the chair: d = sqrt(9 - (t - 3)^2) * 2.6667, moved by the increase.
    s7_t_ = in_.dt + s7_t_;
    const float u = s7_t_ - 3.0f;
    const float r = 9.0f - u * u;
    const float d = (r > 0.0f ? std::sqrt(r) : 0.0f) * 2.6666667f;
    float step = d - s7_prev_;
    s7_prev_ = d;
    if (step < T::kZero) step = 0.0f;
    out.push(Ev::kAvatarStep, 0, 0, step);
    if (!busy) play(A::kRise2, false, out);
  } else if (anim_ == A::kRise2 && !busy) {
    set_state(kStand);
  }
}

// ---------------------------------------------------------------- S8
void FishingCore::s8_begin(Events& out) {
  out.push(Ev::kSoundStop, 0x15);
  out.push(Ev::kCamera, 2);
  lift_kind_ = fish_.size_group;
  switch (lift_kind_) {
    case 1: play(0x1E, false, out); out.push(Ev::kSound, 5, 0); break;
    case 2: play(0x20, false, out); out.push(Ev::kSound, 6, 0); break;
    case 3: play(0x22, false, out); out.push(Ev::kSound, 7, 0); break;
    case 4: case 5: play(0x24, false, out); break;
    default: break;
  }
  visibility(0, 0, 0, 0, out);
  out.push(Ev::kRodVisible, 0);  // the shown rod (the arm holds the fish)
  line_mode_ = 5;
  // FLFish, then: state 2 (enter loads the fish model,
  // FishingVisuals::fish_lift).
  out.push(Ev::kFishState, 2);
}

void FishingCore::s8_update(Events& out) {
  if (playing()) return;
  int base;
  switch (lift_kind_) {
    case 1: base = 0x1E; break;
    case 2: base = 0x20; break;
    case 3: base = 0x22; break;
    case 4: case 5: base = 0x24; break;
    default: return;
  }
  play(rng_.rand() % 3 == 0 ? base : base + 1, false, out);
}

void FishingCore::s8_end(Events& out) {
  // Not fish 0x5E: unload and state 0; fish 0x5E: the
  // model stays and plays clip "005" to its end (then unloads it).
  if (fish_.fish_id != kBossFish) out.push(Ev::kFishState, 0);
  else out.push(Ev::kFishState, 2, 1);
  out.push(Ev::kRodVisible, 1);
  fish_.fish_id = -1;
}

// ---------------------------------------------------------------- HUD
FishingHud FishingCore::hud() const {
  FishingHud h;
  const auto& a = tension_.arrow;
  h.aim_angle = aim_angle_;
  h.arrow_x = a.hud_x_;
  h.arrow_y = a.hud_y_;
  h.arrow_angle = std::atan2(-a.vx_, a.vy_);
  h.danger = a.danger_;
  h.side = a.side_;
  h.line_hp = a.hp_;
  h.max_hp = a.max_hp_;
  h.fish_distance = fish_.distance;
  h.fish_distance0 = fish_.distance0;
  h.pull_progress = a.progress_;
  h.reel_speed = a.reel_speed_;
  h.face_sprite = tension_.face.sprite;
  h.face_mood = tension_.face.mood;
  h.reel_vx = reel_proc_.vx;
  h.reel_vy = reel_proc_.vy;
  h.round_frame = tension_.round.frame;
  return h;
}

// ---------------------------------------------------------------- G4b entry points
bool FishingCore::give_up(Events& out) {
  if (state_ != kFight || fight_over_ != 0) return false;
  finish(0, out);
  return true;
}

bool FishingCore::debug_force_hook(Events& out) {
  if (state_ != kBite || strike_.mode == 2) return false;
  if (anim_ != A::kBiteReact && anim_ != A::kBiteWait && anim_ != A::kImpatient) return false;
  strike_result(2, out);  // StrikeFishTrade(objid, 1), hook clip 0x12
  return true;
}

}  // namespace fc::fishing
