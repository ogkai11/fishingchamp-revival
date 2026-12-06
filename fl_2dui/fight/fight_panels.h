// The fight panels of GameInUI.mpd (phase G4b): the top bar of the fight and the combo texts.
//
// FlCFightingContol (0x2082134, factory, ctor), shown at
// (11, 20) by S6 begin (hides the player box
// 0x2082128 meanwhile; hidden again by the finish, which shows the player box
// and hides FlCFightingFishInfo 0x2082155):
//   OnInit: children by ControlID (8 user face, 9 fish face, 0x11 line marker "jool bar",
//     0x12 danger, 0x13/0x14 the two zone marks "khan", 0x15/0x16 fire, 0x17/0x18 the arrow-key
//     hints, 0x19 W, 0x20 S, 0x21..0x24 lights; progress bars 4 user gauge (line HP), 5 fish gauge
//     (distance left), 6 user "gee" (combo energy), 7 fish "gee" (fish skill energy), 0x10 line
//     tension "jool gage"), the line marker's x is the zero of the tension scale (y 85).
//   OnShow: everything reset, user face = the avatar (2 and 3 swapped),
//     the zones and their marks, arrow-key hints below level 31.
//   Tick: the LINE TENSION game: S / DOWN held pulls,
//     the tension (0..450) grows by speed - t * 0.3 * speed every 0.01 s (speed = Left of
//     FIGHTINGDATA + 0.1 while the fish is closer than 12000), else falls by the zone's heal rate;
//     the zone (0 none, 1 low, 2 middle, 3 high, borders from focus rate) sets the reel
//     power (arrow extra gain = strength + strength * 2-PP / 3-PP and
//     Reply_Kebord + 2-/3-ReplySpeed * 3.14 for the keyboard scheme; 5 / 10 and Reply_Mouse 1.5
//     for the mouse scheme); above 450 for 5 s (level > 10) the line breaks (avatar).
//     Gauges every frame: user = line HP %, fish = distance %, jool = 100 - tension / 4.5, gees;
//     danger blinks above 380 (level > 10); the fish gee grows 2.857 per second (and 3.334 per
//     pull pattern without a Space press); at 100 the fish uses a skill
//     (flee / recover / resist, fl_objects/tension/fight_skills.h;
//     the gee stays still until the skill is over); the light over the arrow key of
//     the fish's side blinks every 0.233 s below level 31.
//   (key 1): with 25+ user gee the gee is spent on a critical hit, tier 0 (25..50),
//     1 (50..75), 2 (75..99), 3 (> 99, fight sound 0xD); on the tension system
//     takes focus power * (3 tier + 2) off the fish distance; for its second.
//   user gee (the combo sparks), + fish gee, the fire animation.
// FlCFightingCombo (0x2082151, factory, ctor), at (0, 0):
//   OnInit: 3 point, 4/5 digits (unused), 6 BAD, 7 GOOD, 8 COOL, progress 1/2.
//   OnShow: all hidden, (Space armed)
//   Tick: when Space was pressed in this pull pattern and not judged yet:
//     pattern progress 0.9..1.0 -> COOL, 0.8..0.9 -> GOOD (combo + 1, sparks + COMBO
//     effects; fight sounds 6 / 7), else BAD (combo 0, at the arrow, sound 8). The judged text
//     shows 4 frames (0.033 s each) rising 10 px per frame.
//   (every new pull pattern): texts hidden, judgement and Space re-armed.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "fl_2dui/panels/panel.h"

namespace fc::data {
struct FightingData;
}

namespace fc::ui::fight {

inline constexpr std::uint32_t kFightControl = 0x2082134;  // FlCFightingContol
inline constexpr std::uint32_t kFightCombo = 0x2082151;    // FlCFightingCombo
inline constexpr std::uint32_t kFightFishInfo = 0x2082155; // FlCFightingFishInfo
inline constexpr std::uint32_t kFgCount = 0x2082150;       // FLCFGCountFrame (fish-god timer)
inline constexpr std::uint32_t kRewardPopup = 0x2082104;   // FLCTemporaryInven_Frame
inline constexpr std::uint32_t kPlayerBox = 0x2082128;     // FlCGameInMyChaInfo
inline constexpr std::uint32_t kCorkFrame = 0x2082130;     // FlCCorkWindowFrame (panel)
inline constexpr int kCorkFrameX = 0x2E0, kCorkFrameY = 0x70;

// What the fight panels read from and write to the game (the avatar, its tension system and the
// MainGame proc of the original; fishing::FishingCore in the rewrite).
class FightPanelContext {
 public:
  virtual ~FightPanelContext() = default;
  virtual float fish_distance() const = 0;
  virtual float fish_distance0() const = 0;
  virtual float line_hp() const = 0;
  virtual float line_hp_max() const = 0;
  virtual int level() const = 0;
  virtual int stat(int i) const = 0;            // 2C0 / 2E0 / 300 (strength, luck, focus power, focus rate)
  virtual int char_type() const = 0;
  virtual int arrow_side() const = 0;
  virtual float arrow_x() const = 0;
  virtual float arrow_y() const = 0;
  virtual float pattern_progress() const = 0;   // arrow (system)
  virtual bool fish_is_boss() const = 0;        // on the hooked fish
  virtual const data::FightingData& fighting() const = 0;
  virtual int control_scheme() const = 0;
  virtual void set_extra_gain(float v) = 0;     // arrow (system)
  virtual void set_reply_keyboard(double v) = 0;  // MainGame
  virtual void set_reply_mouse(double v) = 0;     // MainGame
  virtual void line_break() = 0;
  virtual void fish_skill() = 0;
  virtual int critical(int tier) = 0;
  virtual void combo(int count) = 0;            // (sparks + COMBO effects)
  virtual void effect(int id) = 0;
  virtual void fight_sound(int id, bool loop) = 0;
  virtual void fight_sound_stop(int id) = 0;
  virtual int space_done() const = 0;
  virtual void set_space_hint(int on) = 0;
  virtual void set_space_done(int on) = 0;
  virtual void log(const std::string& line) = 0;
};

class FightingControlPanel : public Panel {
 public:
  using Panel::Panel;
  void set_context(FightPanelContext* ctx) { ctx_ = ctx; }
  void on_init() override;
  void on_show() override;
  void tick(float dt) override;
  void set_pulling(bool on) { pulling_ = on ? 1 : 0; }
  void set_w_key(bool on) { w_key_ = on ? 1 : 0; }
  int skill_key();                  // (key 1): the critical tier, -1 = gee too low
  void add_user_gee(float v);
  void add_fish_gee(float v) { fish_gee_ += v; }
  void set_critical_flag(int v) { critical_on_ = v; }
  void set_fish_skill_used(int v) { fish_skill_used_ = v; }
  void fire(bool on);

  // probes
  float tension() const { return tension_; }
  int zone() const { return zone_; }
  float user_gee() const { return user_gee_; }
  float fish_gee() const { return fish_gee_; }
  int critical_on() const { return critical_on_; }
  int fish_skill_used() const { return fish_skill_used_; }

 private:
  void zones();
  void reel_power(int zone);
  Control* child(std::uint32_t id) const;
  FightPanelContext* ctx_ = nullptr;
  Control *user_face_ = nullptr, *fish_face_ = nullptr, *marker_ = nullptr, *danger_ = nullptr,
          *khan1_ = nullptr, *khan2_ = nullptr, *fire1_ = nullptr, *fire2_ = nullptr, *key_l_ = nullptr,
          *key_r_ = nullptr, *key_w_ = nullptr, *key_s_ = nullptr, *light1_ = nullptr, *light2_ = nullptr,
          *light3_ = nullptr, *light4_ = nullptr;
  ProgressBar *user_gauge_ = nullptr, *fish_gauge_ = nullptr, *user_gee_bar_ = nullptr,
              *fish_gee_bar_ = nullptr, *tension_bar_ = nullptr;
  int base_x_ = 0, base_y_ = 0x55;
  int pulling_ = 0;
  int w_key_ = 0;
  float pull_t_ = 0;
  float blink_t_ = 0;        // (1 s fish gee timer)
  float danger_t_ = 0;
  float step_t_ = 0;         // (0.01 s steps)
  float user_gee_ = 0;
  float fish_gee_ = 0;
  float tension_ = 0;
  int critical_on_ = 0;      // (written only)
  int fish_skill_used_ = 0;
  float lo_ = 0, mid_ = 0;   // zone borders (copy of lo)
  float heal_[4] = {0, 0, 0, 0};  // zone * 8
  int zone_ = 1;
  float break_t_ = 0;
  float marker_t_ = 0;
  int marker_frame_ = 0;
  int fire_on_ = 0;
  float fire_t_ = 0;
  int fire_frame_ = 0;
  int fire_loops_ = 10;
  int light_on_ = 0;
  float light_t_ = 0;
  int hints_ = 0;
};

class FightingComboPanel : public Panel {
 public:
  using Panel::Panel;
  void set_context(FightPanelContext* ctx) { ctx_ = ctx; }
  void on_init() override;
  void on_show() override;
  void tick(float dt) override;
  void new_pattern();
  void reset_combo() { combo_ = 0; }
  void set_text_pos(int quarter, float x, float y);
  int combo_count() const { return combo_; }
  int judged() const { return judged_; }

 private:
  FightPanelContext* ctx_ = nullptr;
  Control *point_ = nullptr, *digit1_ = nullptr, *digit2_ = nullptr, *cool_ = nullptr, *good_ = nullptr,
          *bad_ = nullptr;
  ProgressBar *road1_ = nullptr, *road2_ = nullptr;
  int text_x_ = 0, text_y_ = 0;
  int combo_ = 0;
  float text_t_ = 0;
  int judged_ = 0;           // (1 COOL, 2 GOOD, 3 BAD)
  int text_frame_ = 0;
  int text_on_ = 0;
  int text_kind_ = 0;
  int quarter_ = 0;
};

// FlCCorkWindowFrame (0x2082130, factory, ctor; the panel the
// fishing code looks up): the frame image "CorkMiniWindow" (80 x 173) over the
// cork's 3D view (fl_objects/cork_window.h, FLCorkWindow). UI 0x2082130 2 shows it at
// 64 (default (0x2E0, 0x70)), 1 hides it (after).
//   OnInit: the MStatic child (class 0x2010000: the hint box under the frame, an
//     MResource2DList "ddd" of 3 images) is cached and hidden.
//   0 hides the hint; otherwise shows it with image n - 1. 1 = the float hint while
//     waiting at levels <= 20 (S3 float), 2 / 3 = the cork outside / inside its strike
//     window (only with the avatar's beginner flag).
//   Dragging (G4c, A-G4C-04): the MPD node's flags are 5 (visible | 4 = movable), so MFrame's
//   mouse code moves it: left button down captures the mouse
//   keeps the point inside the frame; a move while captured
//   releases the capture when the left button is up,
//   else sets the position to position + (point - grab point); the draw override
//   copies the position, clamped to x 60..888 / y 20..446, into
//   64 every frame (the frame itself stays where it was dragged); left button up
//   moves the 3D view to /64, puts the frame there
//   releases the capture. The next show uses
class CorkWindowFramePanel : public Panel {
 public:
  static constexpr std::uint32_t kMovable = 0x4;  // MBase2D flag tested
  static constexpr int kMinX = 0x3C, kMinY = 0x14, kMaxX = 0x378, kMaxY = 0x1BE;

  using Panel::Panel;
  void on_init() override;
  void set_cue(int n);
  int cue() const { return cue_; }
  const Control* hint() const { return hint_; }

  // 64: where the frame (and the 3D view) shows; default (0x2E0, 0x70).
  static Point& saved_pos();
  static Point clamp_pos(Point p);
  // the cork window's 3D view follows (set by MainGame).
  std::function<void(Point)> on_moved;
  bool dragging() const { return dragging_; }
  // first half (every draw): /64 = the position clamped.
  void sync_saved_pos() {
    if (visible()) saved_pos() = clamp_pos(pos());
  }

  bool interactive() const override { return true; }    // MFrame takes its own mouse input
  void draw(UiRenderer& r, int ox, int oy) override;
  void on_lbutton_down(Point pt) override;
  void on_mouse_move(Point pt, int buttons) override;
  void on_lbutton_up(Point pt) override;

 private:
  Control* hint_ = nullptr;
  int cue_ = 0;
  Point grab_{};             // (frame-local)
  bool dragging_ = false;    // the page's capture is this frame
};

// Registers the fight panel classes (idempotent); before GameInUI.mpd loads.
void register_fight_panels();

}  // namespace fc::ui::fight
