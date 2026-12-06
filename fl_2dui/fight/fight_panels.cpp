#include "fl_2dui/fight/fight_panels.h"

#include <algorithm>
#include <format>

#include "fl_2dui/mpd_binder.h"
#include "fl_data/fighting_data.h"

namespace fc::ui::fight {
namespace {

// MSVC _ftol (truncation toward zero).
int ftol(float v) { return static_cast<int>(v); }

// the W-key heal factors of the zones 1..3.
constexpr float kWHealFactor[4] = {0.0f, 0.3f, 0.5f, 0.4f};

}  // namespace

// ---------------------------------------------------------------- FlCFightingContol

Control* FightingControlPanel::child(std::uint32_t id) const {
  for (const auto& c : children()) {
    if (c->control_id() == id) return c.get();
  }
  return nullptr;
}

// the direct children by ControlID.
void FightingControlPanel::on_init() {
  auto stat = [&](std::uint32_t id) { return child(id); };
  user_face_ = stat(8);
  fish_face_ = stat(9);
  marker_ = stat(0x11);
  danger_ = stat(0x12);
  khan1_ = stat(0x13);
  khan2_ = stat(0x14);
  fire1_ = stat(0x15);
  fire2_ = stat(0x16);
  key_l_ = stat(0x17);
  key_r_ = stat(0x18);
  key_w_ = stat(0x19);
  key_s_ = stat(0x20);
  light1_ = stat(0x21);
  light2_ = stat(0x22);
  light3_ = stat(0x23);
  light4_ = stat(0x24);
  auto bar = [&](std::uint32_t id, std::uint32_t value) {
    auto* b = dynamic_cast<ProgressBar*>(child(id));
    if (b) {
      b->set_range_max(100);
      b->set_value(value);    // +200
    }
    return b;
  };
  user_gauge_ = bar(4, 100);
  fish_gauge_ = bar(5, 100);
  user_gee_bar_ = bar(6, 0);
  fish_gee_bar_ = bar(7, 0);
  tension_bar_ = bar(0x10, 100);
  if (marker_) {  // marker's position, then y = 0x55
    base_x_ = marker_->pos().x;
    base_y_ = 0x55;
  }
}

// the zone borders (focus rate), the heal rates per zone, the current zone.
void FightingControlPanel::zones() {
  if (!ctx_) return;
  const int k = 0x19 - ctx_->stat(3) / 10;
  lo_ = static_cast<float>((k * -10 + 0x1C2) / 2);
  mid_ = static_cast<float>(k * 10);
  const data::FightingData& fd = ctx_->fighting();
  float base = ctx_->fish_distance() * 0.001f * 0.16666667f;
  if (base < 1.0f) base = 1.0f;
  else if (16.0f <= base) base = 16.0f;
  const float heal[4] = {0.0f, fd.heal1, fd.heal2, fd.heal3};
  for (int i = 1; i <= 3; ++i) {
    float v = base * heal[i];
    v = v - static_cast<float>(ctx_->stat(1)) * 0.01f * v;  // luck
    if (w_key_ == 0) {
      ctx_->fight_sound_stop(2);
    } else {
      v = fd.w_heal * kWHealFactor[i] * v;
      ctx_->fight_sound(2, true);
    }
    heal_[i] = v;  // i * 8
  }
  if (tension_ <= 0.0f) zone_ = 0;
  else if (tension_ < lo_) zone_ = 1;
  else if (tension_ < lo_ + mid_) zone_ = 2;
  else zone_ = 3;
}

// the reel power of the zone.
void FightingControlPanel::reel_power(int zone) {
  if (!ctx_) return;
  const data::FightingData& fd = ctx_->fighting();
  const float base = fd.reply_keyboard;
  const int s0 = ctx_->stat(0);
  switch (ctx_->control_scheme()) {
    case 0:
      if (zone == 0 || zone == 1) {
        ctx_->set_extra_gain(0.0f);
        ctx_->set_reply_keyboard(static_cast<double>(base));
      } else if (zone == 2 || zone == 3) {
        const float pp = zone == 2 ? fd.pp2 : fd.pp3;
        const float rs = zone == 2 ? fd.reply_speed2 : fd.reply_speed3;
        ctx_->set_extra_gain(static_cast<float>(s0) + static_cast<float>(s0) * pp);
        const float r = rs * 3.14f + base;
        ctx_->set_reply_keyboard(r <= 0.0f ? 0.0 : static_cast<double>(r));
      }
      return;
    case 1:
    case 2:
      if (zone < 0 || zone > 3) return;
      ctx_->set_extra_gain(zone <= 1 ? 0.0f : (zone == 2 ? 5.0f : 10.0f));
      if (ctx_->control_scheme() == 1) ctx_->set_reply_mouse(1.5);  // 0x3FF8000000000000
      return;
    default:
      return;
  }
}

void FightingControlPanel::on_show() {
  pulling_ = 0;
  critical_on_ = 0;
  fish_skill_used_ = 0;
  w_key_ = 0;
  fire_on_ = 0;
  pull_t_ = 0;
  fish_gee_ = 0;
  tension_ = 0;
  danger_t_ = 0;
  break_t_ = 0;  // cleared too
  blink_t_ = 0;
  zone_ = 1;
  marker_frame_ = 0;
  marker_t_ = 0;
  step_t_ = 0;
  fire_t_ = 0;
  if (ctx_) {
    int t = ctx_->char_type();  // 2 and 3 swap
    if (t == 2) t = 3;
    else if (t == 3) t = 2;
    if (user_face_) user_face_->set_frame(t);
  }
  zones();
  if (khan1_ && khan2_) {  // the two zone marks at x = base - lo, base - lo - mid (y)
    const int x1 = base_x_ - ftol(lo_);
    khan1_->set_pos(x1, base_y_);
    khan2_->set_pos(x1 - ftol(mid_), base_y_);
  }
  if (danger_) danger_->set_visible(false);
  if (fire1_) fire1_->set_visible(false);
  if (fire2_) fire2_->set_visible(false);
  fire_loops_ = 10;
  const bool young = ctx_ && ctx_->level() < 0x1F;
  if (key_l_) key_l_->set_visible(young);
  if (key_r_) key_r_->set_visible(young);
  if (key_w_) key_w_->set_visible(false);
  if (key_s_) key_s_->set_visible(false);
  hints_ = young ? 1 : 0;
  for (Control* l : {light1_, light2_, light3_, light4_}) {
    if (l) l->set_visible(false);
  }
  light_t_ = 0;
  light_on_ = 0;
}

void FightingControlPanel::tick(float dt) {
  if (!ctx_ || !visible() || shown == 0) return;
  const float d0 = ctx_->fish_distance0();
  const float d = ctx_->fish_distance();
  if (d <= 0.0f) return;
  float speed = ctx_->fighting().left - static_cast<float>(-1 - ftol(d * 0.0005f * -0.16666667f)) * 0.1f;
  if (speed <= 0.1f) speed = 0.1f;
  zones();
  reel_power(zone_);
  step_t_ += dt;
  if (0.01f <= step_t_) {
    if (pulling_ != 0) {
      pull_t_ += dt;
      if (3.0f <= pull_t_) pull_t_ = 3.0f;
      tension_ = (speed - pull_t_ * 0.3f * speed) + tension_;
      if (450.0f <= tension_) {
        tension_ = 450.0f;
        if (ctx_->level() > 10) {
          break_t_ += step_t_;
          if (5.0f <= break_t_) {
            ctx_->log("FlCFightingContol: the line broke (tension 450 for 5 s)");
            ctx_->line_break();
          }
        }
      }
      if (marker_) marker_->set_pos(ftol(static_cast<float>(base_x_) - tension_), marker_->pos().y);
      marker_t_ += dt;
      if (0.1f <= marker_t_) {
        marker_t_ = 0;
        marker_frame_ += 1;
        if (3 <= marker_frame_) marker_frame_ = 1;
      }
      ctx_->fight_sound(0, true);
    } else {
      if (tension_ != 0.0f) {
        ctx_->fight_sound_stop(0);
        ctx_->fight_sound(1, false);
      }
      tension_ -= heal_[std::clamp(zone_, 0, 3)];
      if (tension_ < 0.0f) tension_ = 0.0f;
      if (marker_) marker_->set_pos(ftol(static_cast<float>(base_x_) - tension_), marker_->pos().y);
      pull_t_ = 0;
      marker_frame_ = 0;
    }
    step_t_ = 0;
  }
  if (marker_) marker_->set_frame(marker_frame_);
  switch (zone_) {
    case 0:
    case 1:
      if (khan1_) khan1_->set_visible(true);
      if (khan2_) khan2_->set_visible(true);
      if (khan1_ && khan2_) {
        const int x1 = base_x_ - ftol(lo_);
        khan1_->set_pos(x1, base_y_);
        khan2_->set_pos(x1 - ftol(mid_), base_y_);
      }
      break;
    case 2:
      if (khan1_) khan1_->set_visible(false);
      if (khan2_) khan2_->set_visible(true);
      break;
    case 3:
      if (khan1_) khan1_->set_visible(false);
      if (khan2_) khan2_->set_visible(false);
      break;
    default:
      break;
  }
  blink_t_ += dt;
  if (1.0f < blink_t_) {
    blink_t_ = 0;
    if (fish_skill_used_ == 0 && !ctx_->fish_is_boss()) {
      fish_gee_ += 2.857143f;
      if (100.0f < fish_gee_) fish_gee_ = 100.0f;
    }
  }
  if (100.0f <= fish_gee_) {
    fish_skill_used_ = 1;
    ctx_->fish_skill();
    fish_gee_ = 0;
  }
  if (user_gee_bar_) user_gee_bar_->set_value(static_cast<std::uint32_t>(std::max(0, ftol(user_gee_))));
  if (fish_gee_bar_) fish_gee_bar_->set_value(static_cast<std::uint32_t>(std::max(0, ftol(fish_gee_))));
  if (fish_gauge_ && d0 != 0.0f) fish_gauge_->set_value(static_cast<std::uint32_t>(std::max(0, ftol(d * 100.0f / d0))));
  if (user_gauge_ && ctx_->line_hp_max() != 0.0f) {
    user_gauge_->set_value(static_cast<std::uint32_t>(std::max(0, ftol(ctx_->line_hp() * 100.0f / ctx_->line_hp_max()))));
  }
  if (tension_bar_) tension_bar_->set_value(static_cast<std::uint32_t>(std::max(0, 100 - ftol(tension_ * 0.0022222223f * 100.0f))));
  if (tension_ <= 380.0f) {
    if (danger_) danger_->set_visible(false);
    ctx_->fight_sound_stop(4);
  } else if (ctx_->level() > 10) {
    danger_t_ += dt;
    if (0.033f < danger_t_) {
      danger_t_ = 0;
      if (danger_) danger_->set_visible(!danger_->visible());
    }
    ctx_->fight_sound(4, true);
  }
  if (fire_on_ != 0) {
    fire_t_ += dt;
    if (0.033f < fire_t_) {
      fire_t_ = 0;
      fire_frame_ += 1;
      if (2 < fire_frame_) {
        fire_frame_ = 0;
        fire_loops_ -= 1;
      }
      if (fire1_) fire1_->set_frame(fire_frame_);
      if (fire2_) fire2_->set_frame(fire_frame_);
      if (fire_loops_ < 0) {
        fire_loops_ = 10;
        fire_on_ = 0;
        if (fire1_) fire1_->set_visible(false);
        if (fire2_) fire2_->set_visible(false);
      }
    }
  }
  if (hints_ != 0) {  // the light over the arrow key that hits the fish's side
    Control* blink;
    if (ctx_->arrow_side() != 0) {
      if (light2_) light2_->set_visible(false);
      blink = light1_;  // 10 * 4
    } else {
      if (light1_) light1_->set_visible(false);
      blink = light2_;  // 11 * 4
    }
    light_t_ += dt;
    if (0.233f <= light_t_) {
      light_on_ = light_on_ == 0 ? 1 : 0;
      if (blink) blink->set_visible(light_on_ != 0);
      light_t_ = 0;
    }
  }
}

// (key 1).
int FightingControlPanel::skill_key() {
  if (user_gee_ < 25.0f) return -1;
  int tier = 0;
  if (50.0f <= user_gee_) {
    if (user_gee_ < 75.0f) tier = 1;
    else if (user_gee_ <= 99.0f) tier = 2;
    else {
      tier = 3;
      if (ctx_) ctx_->fight_sound(0xD, false);
    }
  }
  user_gee_ = 0;
  if (ctx_) {
    ctx_->log(std::format("FlCFightingContol: critical tier {} (key 1, 0x4A5D50)", tier));
    ctx_->critical(tier);
  }
  critical_on_ = 1;
  return tier;
}

void FightingControlPanel::add_user_gee(float v) {
  user_gee_ += v;
  if (100.0f <= user_gee_) user_gee_ = 100.0f;
}

void FightingControlPanel::fire(bool on) {
  fire_on_ = on ? 1 : 0;
  if (!on) return;
  if (fire1_) fire1_->set_visible(true);
  if (fire2_) fire2_->set_visible(true);
  fire_frame_ = 0;
  if (fire1_) fire1_->set_frame(0);
  if (fire2_) fire2_->set_frame(0);
}

// ---------------------------------------------------------------- FlCFightingCombo

void FightingComboPanel::on_init() {
  for (const auto& c : children()) {
    switch (c->control_id()) {
      case 3: point_ = c.get(); break;
      case 4: digit1_ = c.get(); break;
      case 5: digit2_ = c.get(); break;
      case 6: bad_ = c.get(); break;
      case 7: good_ = c.get(); break;
      case 8: cool_ = c.get(); break;
      case 1:
      case 2:
        if (auto* b = dynamic_cast<ProgressBar*>(c.get())) {
          b->set_range_max(100);
          b->set_value(0);
          (c->control_id() == 1 ? road1_ : road2_) = b;
        }
        break;
      default: break;
    }
  }
}

void FightingComboPanel::on_show() {
  for (Control* c : {point_, digit1_, digit2_, cool_, good_, bad_, static_cast<Control*>(road1_),
                     static_cast<Control*>(road2_)}) {
    if (c) c->set_visible(false);
  }
  text_t_ = 0;
  text_on_ = 0;  // in the original; the text flag is not touched (kept 0 here)
  judged_ = 0;
  if (ctx_) {
    ctx_->set_space_hint(1);
    ctx_->set_space_done(0);
  }
}

void FightingComboPanel::new_pattern() {
  for (Control* c : {point_, digit1_, digit2_}) {
    if (c) c->set_visible(false);
  }
  judged_ = 0;
  if (ctx_) {
    ctx_->set_space_hint(1);
    ctx_->set_space_done(0);
  }
}

void FightingComboPanel::set_text_pos(int quarter, float x, float y) {
  quarter_ = quarter;
  text_x_ = ftol(x);
  text_y_ = ftol(y);
  if (quarter_ == 1 || quarter_ == 4) text_x_ += 10;
  else if (quarter_ == 2 || quarter_ == 3) text_x_ -= 10;
}

void FightingComboPanel::tick(float dt) {
  if (!ctx_ || !visible() || shown == 0) return;
  Control* texts[4] = {nullptr, cool_, good_, bad_};  // kind * 4
  if (text_on_ == 0) {
    for (Control* c : {cool_, good_, bad_}) {
      if (c) c->set_visible(false);
    }
  } else if (text_kind_ >= 1 && text_kind_ <= 3 && texts[text_kind_]) {
    Control* c = texts[text_kind_];
    c->set_visible(true);
    c->set_frame(text_frame_);
    c->set_pos(text_x_, text_y_);
    text_t_ += dt;
    if (0.033f <= text_t_) {
      text_t_ = 0;
      text_frame_ += 1;
      text_y_ -= 10;
    }
    if (3 < text_frame_) {
      text_frame_ = 0;
      text_kind_ = 0;
      text_on_ = 0;
    }
  }
  const float p = ctx_->pattern_progress();
  if (ctx_->space_done() != 0 && judged_ == 0) {
    if (0.9f <= p && p <= 1.0f) {
      judged_ = 1;
      text_kind_ = 1;
      combo_ = std::min(combo_ + 1, 999);
      ctx_->log(std::format("FlCFightingCombo: COOL at {:.2f}, combo {}", p, combo_));
      ctx_->combo(combo_);
      text_on_ = 1;
      ctx_->fight_sound(6, false);
      return;
    }
    if (0.8f <= p && p < 0.9f) {
      judged_ = 2;
      text_kind_ = 2;
      combo_ = std::min(combo_ + 1, 999);
      ctx_->log(std::format("FlCFightingCombo: GOOD at {:.2f}, combo {}", p, combo_));
      ctx_->combo(combo_);
      text_on_ = 1;
      ctx_->fight_sound(7, false);
      return;
    }
    judged_ = 3;
    text_kind_ = 3;
    ctx_->log(std::format("FlCFightingCombo: BAD at {:.2f}, combo {} lost", p, combo_));
    reset_combo();
    text_on_ = 1;
    text_x_ = ftol(ctx_->arrow_x());
    text_y_ = ftol(ctx_->arrow_y());
    ctx_->fight_sound(8, false);
  }
}

// ---------------------------------------------------------------- registration

void register_fight_panels() {
  static bool done = false;
  if (done) return;
  done = true;
  register_panel(kFightControl, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<FightingControlPanel>(p, n);
  });
  register_panel(kFightCombo, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<FightingComboPanel>(p, n);
  });
  register_panel(kCorkFrame, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CorkWindowFramePanel>(p, n);
  });
}

// ---------------------------------------------------------------- FlCCorkWindowFrame

// the first MStatic child (MStatic class), hidden.
void CorkWindowFramePanel::on_init() {
  hint_ = nullptr;
  for (const auto& c : children()) {
    if (c->tag() == 0x2010000u) {
      hint_ = c.get();
      break;
    }
  }
  if (hint_) hint_->set_visible(false);
  cue_ = 0;
}

Point& CorkWindowFramePanel::saved_pos() {
  static Point pos{kCorkFrameX, kCorkFrameY};
  return pos;
}

Point CorkWindowFramePanel::clamp_pos(Point p) {
  return {std::clamp(p.x, kMinX, kMaxX), std::clamp(p.y, kMinY, kMaxY)};
}

// 64 = the position clamped, then the base draw.
void CorkWindowFramePanel::draw(UiRenderer& r, int ox, int oy) {
  sync_saved_pos();
  Panel::draw(r, ox, oy);
}

// (not needed with one frame here)
void CorkWindowFramePanel::on_lbutton_down(Point pt) {
  if (!has_flag(kMovable)) return;
  page().set_capture(this);
  dragging_ = true;
  const Point s = screen_pos();
  grab_ = {pt.x - s.x, pt.y - s.y};
}

// (reached through with the point in frame coordinates)
void CorkWindowFramePanel::on_mouse_move(Point pt, int buttons) {
  if (!dragging_ || page().capture() != this) return;
  if ((buttons & 1) == 0) {  // the left button is no longer held
    page().release_capture(this);
    dragging_ = false;
    return;
  }
  if (!has_flag(kMovable)) return;
  const Point s = screen_pos();
  const Point p = pos();
  set_pos(p.x + (pt.x - s.x - grab_.x), p.y + (pt.y - s.y - grab_.y));
}

void CorkWindowFramePanel::on_lbutton_up(Point) {
  const Point p = saved_pos();
  if (on_moved) on_moved(p);  // on FLCorkWindow (avatar)
  set_pos(p.x, p.y);
  if (has_flag(kMovable)) page().release_capture(this);
  dragging_ = false;
}

void CorkWindowFramePanel::set_cue(int n) {
  cue_ = n;
  if (!hint_) return;
  if (n == 0) {
    hint_->set_visible(false);
    return;
  }
  hint_->set_visible(true);
  hint_->set_frame(n - 1);  // the image of the list
}

}  // namespace fc::ui::fight
