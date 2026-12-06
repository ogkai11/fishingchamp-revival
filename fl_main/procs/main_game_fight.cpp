#include "fl_main/procs/main_game_fight.h"

#include <format>

#include "engine/core/log.h"
#include "engine/platform/dik.h"
#include "engine/platform/input.h"
#include "engine/render/ffp_device.h"
#include "fl_2dui/managers/game_in_control.h"
#include "fl_2dui/panels/game_in_panels.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"
#include "fl_main/client_session.h"
#include "fl_main/fl_app.h"
#include "fl_objects/fishing/fishing_core.h"
#include "fl_objects/fishing/fishing_tables.h"
#include "fl_objects/fishing/net_adapter.h"

namespace fc {
namespace {

namespace F = ui::fight;
using fishing::Ev;

constexpr int kUiPullKey = 0x4A5D40;   // S / DOWN (FlCFightingContol)
constexpr int kUiSkillKey = 0x4A5D50;
constexpr float kMissedPatternGee = 3.3340001f;  // 0x40556042

}  // namespace

MainGameFight::MainGameFight(const MainGameEnv& env, fishing::FishingCore& core) : env_(env), core_(core) {
  F::register_fight_panels();  // before GameInUI.mpd is loaded by UI state 7
  ID3D11Device* dev = env_.device ? env_.device->d3d() : nullptr;
  if (env_.vfs) {
    std::vector<std::string> warnings;
    view_ok_ = view_.create(dev, *env_.vfs, warnings);
    for (const auto& w : warnings) log::line("FLTensionSystem: " + w);
    effects_.init(dev, env_.vfs, env_.data ? &env_.data->items.effects : nullptr);
  }
}

MainGameFight::~MainGameFight() = default;

// ---------------------------------------------------------------- per frame

// The "pressed" keys (Space, W/UP, S/DOWN, 1: key-up edge latch) and the player's stats
// (the HP outside the fight) are read once by MainGameProc::Impl before this call.
void MainGameFight::fill_input(fishing::FrameInput& in) {
  install_hooks();
  const bool running = core_.tension_running();
  if (const auto* cp = combo_panel()) {  // probes: each judgement of FlCFightingCombo once
    const int j = cp->judged();
    if (j != judged_before_ && j != 0) {
      if (j == 1) ++judged_cool_;
      else if (j == 2) ++judged_good_;
      else ++judged_bad_;
    }
    judged_before_ = j;
  }
  // W / UP also set FlCFightingContol (on the arrow's).
  if (auto* c = control()) {
    c->set_w_key(in.key_down.test(fishing::dik::kW) || in.key_down.test(fishing::dik::kUp));
  }
  space_before_ = core_.space_done();
  arrow_active_before_ = core_.tension().arrow.gen_armed_;
  // The input of this frame's Generate: the state the last Animate left.
  const auto& t = core_.tension();
  F::TensionSnapshot s;
  s.running = running;
  s.enabled = t.enabled();
  s.visible = t.visible();
  s.status_enabled = t.status.enabled != 0;
  s.status_visible = t.status.visible != 0;
  s.status_pulse = t.status.pulse;
  s.status_wobble_t = t.status.wobble_t;
  s.status_wobble_frame = t.status.wobble_frame;
  s.status_w = t.status.w;
  s.status_h = t.status.h;
  s.bar_enabled = t.bar.enabled != 0;
  s.bar_visible = t.bar.visible != 0;
  s.round_enabled = t.round.enabled != 0;
  s.round_visible = t.round.visible != 0;
  s.arrow_active = t.arrow.active_ != 0;
  s.arrow_visible = t.arrow.visible_ != 0;
  s.arrow_x = t.arrow.hud_x_;
  s.arrow_y = t.arrow.hud_y_;
  s.arrow_side = t.arrow.side_;
  s.arrow_progress = t.arrow.progress_;
  s.face_enabled = t.face.enabled != 0;
  s.face_visible = t.face.visible != 0;
  // Moods 4..7 (the fish skill, the critical hit) draw from the images loaded into
  // TB_FISH_(first of the mood + frame) (fishing_tables.h kFaceMoods).
  s.face_sprite = t.face.mood >= 4 && t.face.mood < 8
                      ? fishing::tables::kFaceMoods[static_cast<std::size_t>(t.face.mood)].first + t.face.sprite
                      : t.face.sprite;
  s.face_zoom = t.face.zoom;
  s.face_wobble_t = t.face.wobble_t;
  s.face_wobble_frame = t.face.wobble_frame;
  s.face_w = t.face.w;
  s.face_h = t.face.h;
  s.combo_enabled = t.combo.enabled != 0;
  s.combo_visible = t.combo.visible != 0;
  if (const auto* c = control()) s.user_gee = c->user_gee();
  view_.generate(s);
}

void MainGameFight::after_update(float dt) {
  const bool running = core_.tension_running();
  auto& t = core_.tension();
  // The keyboard scheme turned the reel this frame.
  double knob = 0.0;
  const auto& rp = core_.reel_proc();
  if (running && t.enabled() && core_.control_scheme() == 0 && rp.dir != -1) knob = rp.step;
  const F::TensionViewEvents ev = view_.animate(dt, knob);
  for (float g : ev.gee_arrivals) {
    ++sparks_arrived_;
    if (auto* c = control()) c->add_user_gee(g);
  }
  if (ev.combo_text) {
    if (auto* cp = combo_panel()) cp->set_text_pos(ev.combo_quarter, ev.combo_text_x, ev.combo_text_y);
  }
  // A new pull pattern this frame (the pattern timer ran out).
  if (running && t.arrow.active_ != 0 && t.arrow.gen_armed_ == 0 && arrow_active_before_ != 0) {
    ++patterns_;
    if (space_before_ == 0) {  // no Space in that pattern
      if (auto* cp = combo_panel()) cp->reset_combo();
      if (auto* c = control()) c->add_fish_gee(kMissedPatternGee);
    }
    if (auto* cp = combo_panel()) cp->new_pattern();
  }
  // the fight's HP is the player's HP. FIX5: also on the frame the fight ended, so a
  // snapped line (HP 0) reaches the HUD and stays after the fight.
  if ((running || was_running_) && env_.session) {
    env_.session->globals().player.info.hp = core_.player().hp;
  }
  if (was_running_ && !running) view_.reset_round();  // FightingReset
  was_running_ = running;
  effects_.update(dt);
}

// ---------------------------------------------------------------- events

void MainGameFight::sound(int id, bool loop) {
  SoundHook& s = env_.app->sound();
  if (s.effect_playing(id)) return;  // DirectSound Play on a playing buffer
  if (loop) {
    if (loops_.count(id)) return;
    loops_.insert(id);
  }
  s.play_effect(id, loop);
}

void MainGameFight::fight_sound(int id, bool loop) {
  SoundHook& s = env_.app->sound();
  if (s.fighting_playing(id)) return;
  if (loop) {
    if (fight_loops_.count(id)) return;
    fight_loops_.insert(id);
  }
  s.play_fighting(id, loop);
}

void MainGameFight::fight_sound_stop(int id) {
  if (!fight_loops_.count(id) && !env_.app->sound().fighting_playing(id)) return;
  fight_loops_.erase(id);
  env_.app->sound().stop_fighting(id);
}

bool MainGameFight::on_event(const fishing::Event& e) {
  if (!env_.app) return false;
  switch (e.kind) {
    case Ev::kSound:
      sound(e.a, e.b != 0);
      return true;
    case Ev::kSoundStop:
      if (loops_.count(e.a) || env_.app->sound().effect_playing(e.a)) {
        loops_.erase(e.a);
        env_.app->sound().stop_effect(e.a);
      }
      return true;
    case Ev::kSoundLoop:  // (0x23: the fight music on the second stream)
      if (!loops_.count(e.a)) {
        loops_.insert(e.a);
        env_.app->sound().play_stream_exclusive(e.a);
      }
      return true;
    case Ev::kFightSound:
      fight_sound(e.a, e.b != 0);
      return true;
    case Ev::kFightSoundStop:  // - (all, the bank released)
      if (e.a < 0) {
        fight_loops_.clear();
        env_.app->sound().release_fighting();
      } else {
        fight_sound_stop(e.a);
      }
      return true;
    case Ev::kAnnounce:  // (f = arrow for the damage digits)
      play_effect(e.a, static_cast<int>(e.f));
      return true;
    case Ev::kAnnounceStop: {
      const int n = effects_.stop(e.a);
      if (n > 0) log::linef("MainGame: effect {} stopped (0x4044D0, {} ended)", e.a, n);
      return true;
    }
    case Ev::kUi:
      if (e.a == kUiPullKey) {
        if (auto* c = control()) c->set_pulling(e.b != 0);
        return true;
      }
      if (e.a == kUiSkillKey) {
        if (auto* c = control()) c->skill_key();
        return true;
      }
      if (e.a == tension::skill_fx::kUiCriticalFlag) {  // on arrow (FlCFightingContol)
        if (auto* c = control()) c->set_critical_flag(e.b);
        return true;
      }
      if (e.a == tension::skill_fx::kUiFishSkillFlag) {  // (the fish gee grows again)
        if (auto* c = control()) c->set_fish_skill_used(e.b);
        return true;
      }
      return false;  // the UI message itself goes on to the HUD (the fight bank: the proc)
    case Ev::kHint:
      // are folded one-line setters called on the guide object
      // (ctor: the new players' guide popup, like kTip) and is
      // the strike grade (avatar); nothing is drawn from them in this phase.
      if (e.a == 0x43D3F0) guide_strike_hint_ = e.b;
      else if (e.a == 0x43D3E0) guide_strength_hint_ = e.b;
      else if (e.a == 0x4262E0) strike_grade_ = e.b;
      log::linef("MainGame: fishing hint 0x{:X} = {}", e.a, e.b);
      return true;
    case Ev::kFishState:  // FLFish anim lists (fish model: A-G4B-04)
      fish_state_ = e.a;
      return true;
    default:
      return false;
  }
}

void MainGameFight::effect(int id) { play_effect(id, 0); }

void MainGameFight::play_effect(int id, int value) {
  std::string why;
  const F::EffectCell cell = F::digit_cell(id, value);
  if (effects_.play(id, &why, cell)) {
    last_effect_ = std::to_string(id);
    if (cell.cell >= 0) log::linef("MainGame: effect {} (0x404170) digit {}{}", id, cell.cell, cell.hidden ? " hidden" : "");
    else log::linef("MainGame: effect {} (0x404170)", id);
  } else {
    log::linef("MainGame: effect {} not drawn: {}", id, why);
  }
}

bool MainGameFight::give_up() {
  fishing::Events ev;
  if (!core_.give_up(ev)) return false;
  log::line("MainGame: STAND UP during the fight: FightingFinishReq 0 (0x406920 -> avatar +0x30(0))");
  // The proc drains `ev` through its own path: hand the events back by re-queuing is not
  // possible here, so they are processed right away.
  if (env_.session) fishing::send_all(env_.session->net(), ev.messages);
  for (const auto& e : ev.events) {
    if (!on_event(e) && e.kind == Ev::kUi && (e.a < 0xDB0000 || e.a > 0xDBFFFF)) env_.app->ui_broadcast(static_cast<std::uint32_t>(e.a), e.b, 0, 0);
  }
  return true;
}

void MainGameFight::render(render::FfpDevice& dev) {
  view_.draw(dev);
  effects_.draw(dev);  // the effect list
}

// ---------------------------------------------------------------- UI hooks

ui::fight::FightingControlPanel* MainGameFight::control() const {
  auto* g = env_.ui ? dynamic_cast<ui::GameInControl*>(env_.ui->state_ui()) : nullptr;
  if (!g || !g->page() || !g->page()->root()) return nullptr;
  return dynamic_cast<F::FightingControlPanel*>(ui::frame_root::find(*g->page()->root(), F::kFightControl));
}

ui::fight::FightingComboPanel* MainGameFight::combo_panel() const {
  auto* g = env_.ui ? dynamic_cast<ui::GameInControl*>(env_.ui->state_ui()) : nullptr;
  if (!g || !g->page() || !g->page()->root()) return nullptr;
  return dynamic_cast<F::FightingComboPanel*>(ui::frame_root::find(*g->page()->root(), F::kFightCombo));
}

ui::fight::CorkWindowFramePanel* MainGameFight::cork_frame() const {
  auto* g = env_.ui ? dynamic_cast<ui::GameInControl*>(env_.ui->state_ui()) : nullptr;
  if (!g || !g->page() || !g->page()->root()) return nullptr;
  return dynamic_cast<F::CorkWindowFramePanel*>(ui::frame_root::find(*g->page()->root(), F::kCorkFrame));
}

// The panels the fishing code looks up by address.
void MainGameFight::panel_message(int address, int value) {
  auto* g = env_.ui ? dynamic_cast<ui::GameInControl*>(env_.ui->state_ui()) : nullptr;
  switch (address) {
    case 0xDB3C20:  // FlCGameInMiniMap: (close), no argument
      if (g && g->page()) {
        if (auto* mm = dynamic_cast<ui::MiniMapPanel*>(g->page()->find_panel(ui::gamein::kMiniMap))) {
          mm->close();
          ++minimap_closes_;
          log::line("MainGame: minimap closed (0x4BF790)");
        }
      }
      return;
    case 0xDB3C48:  // FlCCorkWindowFrame
      if (auto* f = cork_frame()) f->set_cue(value);
      return;
    case 0xDB3AD0:  // the boss gauges (boss lane)
      log::linef("MainGame: boss gauge panel 0xDB3AD0 ({}): boss lane", value);
      return;
    default:
      log::linef("MainGame: panel 0x{:X} ({}) not ported", address, value);
      return;
  }
}

// cases 0x2082134 / 0x2082151 / 0x2082155 / 0x2082150 / 0x2082130.
void MainGameFight::install_hooks() {
  auto* g = env_.ui ? dynamic_cast<ui::GameInControl*>(env_.ui->state_ui()) : nullptr;
  if (!g || g == hooked_ || !g->page() || !g->page()->root()) return;
  hooked_ = g;
  ui::Control& root = *g->page()->root();
  if (auto* c = control()) c->set_context(this);
  if (auto* c = combo_panel()) c->set_context(this);
  ui::UiRoot* uiroot = env_.ui;
  auto show_hide = [&root](std::uint32_t tag, ui::Point pos) {
    return [&root, tag, pos](int a, int, int) {
      if (a == 1) ui::frame_root::hide(root, tag);
      else if (a == 2) ui::frame_root::show_at(root, tag, pos);
      return true;
    };
  };
  g->set_message_hook(F::kFightControl, [&root, uiroot](int a, int, int) {
    if (a == 2) {
      ui::frame_root::show_at(root, F::kFightControl, {0xB, 0x14});
      uiroot->broadcast(F::kPlayerBox, 1, 0, 0);
    } else if (a == 1) {
      ui::frame_root::hide(root, F::kFightControl);
      uiroot->broadcast(F::kPlayerBox, 2, 0, 0);
      uiroot->broadcast(F::kFightFishInfo, 1, 0, 0);
    }
    return true;
  });
  g->set_message_hook(F::kFightCombo, show_hide(F::kFightCombo, {0, 0}));
  g->set_message_hook(F::kFightFishInfo, show_hide(F::kFightFishInfo, {400, 0x258}));
  g->set_message_hook(F::kFgCount, show_hide(F::kFgCount, {0x1DD, 0}));
  // 0x2082130: 1 -> (the 3D view's rects, MainGameProc) + hide; 2 -> show
  // it /64, which the frame's drag keeps (G4c).
  g->set_message_hook(F::kCorkFrame, [&root](int a, int, int) {
    if (a == 1) ui::frame_root::hide(root, F::kCorkFrame);
    else if (a == 2) ui::frame_root::show_at(root, F::kCorkFrame, F::CorkWindowFramePanel::saved_pos());
    return true;
  });
  if (auto* f = cork_frame()) {
    f->on_moved = [this](ui::Point p) {
      log::linef("MainGame: cork window frame dropped at ({}, {}) (0x4C01A0)", p.x, p.y);
      if (cork_moved_) cork_moved_(p.x, p.y);
    };
  }
  log::line("MainGame: fight panels hooked (FlCFightingContol, FlCFightingCombo, FlCCorkWindowFrame)");
}

// ---------------------------------------------------------------- FightPanelContext

float MainGameFight::fish_distance() const { return core_.fish().distance; }
float MainGameFight::fish_distance0() const { return core_.fish().distance0; }
float MainGameFight::line_hp() const { return core_.tension().arrow.hp_; }
float MainGameFight::line_hp_max() const { return core_.tension().arrow.max_hp_; }
int MainGameFight::level() const { return core_.player().level; }
int MainGameFight::stat(int i) const {
  const auto& p = core_.player();
  return i == 0 ? p.s0 : i == 1 ? p.s1 : i == 2 ? p.s2 : p.s3;
}
int MainGameFight::char_type() const { return core_.config().char_type; }
int MainGameFight::arrow_side() const { return core_.tension().arrow.side_; }
float MainGameFight::arrow_x() const { return core_.tension().arrow.hud_x_; }
float MainGameFight::arrow_y() const { return core_.tension().arrow.hud_y_; }
float MainGameFight::pattern_progress() const { return core_.tension().arrow.progress_; }
bool MainGameFight::fish_is_boss() const { return core_.fish().category == 1; }
const data::FightingData& MainGameFight::fighting() const { return core_.config().fighting; }
int MainGameFight::control_scheme() const { return core_.control_scheme(); }
void MainGameFight::set_extra_gain(float v) { core_.tension().arrow.extra_gain_ = v; }
void MainGameFight::set_reply_keyboard(double v) { core_.reel_proc_mut().reply_keyboard = v; }
void MainGameFight::set_reply_mouse(double v) { core_.reel_proc_mut().reply_mouse = v; }
void MainGameFight::line_break() { give_up(); }
void MainGameFight::run_now(const fishing::Events& ev) {
  for (const auto& e : ev.events) {
    if (e.kind == Ev::kLog) {
      log::line(e.s);
      continue;
    }
    if (!on_event(e)) log::linef("MainGame: fight event {} ({}) not handled", static_cast<int>(e.kind), e.a);
  }
}

void MainGameFight::fish_skill() {  // FlCFightingContol -> avatar
  fishing::Events ev;
  const int type = core_.fish_skill(1, 0, ev);
  log::linef("MainGame: fish skill {} (0x43F140(1, 0))", type);
  run_now(ev);
}

int MainGameFight::critical(int tier) {  // FlCFightingContol
  fishing::Events ev;
  const int damage = core_.critical(tier, ev);
  run_now(ev);
  return damage;
}
void MainGameFight::combo(int count) {
  ++combos_;
  view_.combo(count);
  play_effect(0x2C, count);  // COMBO + the digits (0x2C..0x2F)
  play_effect(0x2D, count);
  if (count >= 10) play_effect(0x2E, count);
  if (count >= 100) play_effect(0x2F, count);
}
int MainGameFight::space_done() const { return core_.space_done(); }
void MainGameFight::set_space_hint(int on) { core_.set_space_hint(on); }
void MainGameFight::set_space_done(int on) { core_.set_space_done(on); }
void MainGameFight::log(const std::string& line) { log::line(line); }

nlohmann::json MainGameFight::json() const {
  nlohmann::json j;
  const auto& t = core_.tension();
  j["hud_ready"] = view_ok_;
  j["visible"] = t.visible();
  j["running"] = core_.tension_running();
  j["line_hp"] = t.arrow.hp_;
  j["distance"] = core_.fish().distance;
  j["distance0"] = core_.fish().distance0;
  j["side"] = t.arrow.side_;
  j["score"] = t.arrow.score_;
  j["scheme"] = core_.control_scheme();
  j["patterns"] = patterns_;
  j["combos"] = combos_;
  j["sparks"] = view_.sparks();
  j["sparks_arrived"] = sparks_arrived_;
  j["effects"] = effects_.active_ids();
  j["last_effect"] = last_effect_;
  j["minimap_closes"] = minimap_closes_;
  j["guide_strike_hint"] = guide_strike_hint_;
  j["guide_strength_hint"] = guide_strength_hint_;
  j["strike_grade"] = strike_grade_;
  j["fish_state"] = fish_state_;
  if (const auto* f = cork_frame()) {
    j["cork_frame"] = f->visible();
    j["cork_cue"] = f->cue();
    j["cork_hint"] = f->hint() != nullptr && f->hint()->visible();
    j["cork_frame_pos"] = {f->pos().x, f->pos().y};  // G4c: the drag
    j["cork_saved_pos"] = {F::CorkWindowFramePanel::saved_pos().x, F::CorkWindowFramePanel::saved_pos().y};
    j["cork_dragging"] = f->dragging();
  } else {
    j["cork_frame"] = false;
  }
  if (const auto* c = control()) {
    j["panel"] = c->visible();
    j["tension"] = c->tension();
    j["zone"] = c->zone();
    j["user_gee"] = c->user_gee();
    j["fish_gee"] = c->fish_gee();
    j["critical_on"] = c->critical_on();
    j["fish_skill_used"] = c->fish_skill_used();
  } else {
    j["panel"] = false;
  }
  if (const auto* c = combo_panel()) {
    j["combo_count"] = c->combo_count();
    j["judged"] = c->judged();  // 1 COOL, 2 GOOD, 3 BAD (this pattern)
  }
  // FIX6: the pattern clock, the Space latch and the two skill lists.
  j["progress"] = t.arrow.progress_;
  j["space_hint"] = core_.space_hint();
  j["space_done"] = core_.space_done();
  j["cool"] = judged_cool_;
  j["good"] = judged_good_;
  j["bad"] = judged_bad_;
  const auto& sk = t.skills;
  j["criticals"] = sk.criticals_done;
  j["critical_tier"] = sk.last_tier;
  j["critical_damage"] = sk.last_damage;
  j["critical_active"] = sk.criticals().size();
  j["fish_skills"] = sk.skills_done;
  j["fish_skill"] = sk.last_skill;
  j["fish_skill_active"] = sk.skills().size();
  j["input_on"] = sk.input_on();
  j["arrow_visible"] = t.arrow.visible_;
  j["face_visible"] = t.face.visible;
  j["face_mood"] = t.face.mood;
  return j;
}

}  // namespace fc
