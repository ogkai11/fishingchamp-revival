// What the fishing core needs to know about animations, as an interface: the original FSM
// polls "is the avatar clip still playing" and reads clip frames of
// the avatar model and of the cork model (avatar). G4a implements this on the real
// models (engine/render/model.h ModelInstance: playing(), frame()); tests and headless runs use
// HeadlessAnimator with stand-in clip lengths.
#pragma once

#include <map>
#include <string>

namespace fc::fishing {

class AnimationPort {
 public:
  virtual ~AnimationPort() = default;
  // FLBaseAvatar::SetAnimation(id, loop): restart the avatar clip.
  virtual void play_avatar(int anim_id, bool loop) = 0;
  // on the avatar model: true while the clip plays (looping clips never stop).
  virtual bool avatar_playing() const = 0;
  // on the avatar model: current clip frame (30 fps frames).
  virtual float avatar_frame() const = 0;
  // on the cork model: select a clip by name; false when the model lacks it.
  virtual bool play_cork(const std::string& clip, bool loop) = 0;
  // Is any cork clip selected (cork model).
  virtual bool cork_has_clip() const = 0;
  virtual bool cork_playing() const = 0;
  virtual float cork_frame() const = 0;
};

// Deterministic stand-in: every clip is [start, end] frames at 30 fps (docs/formats/i3d.md §5);
// advance(dt) moves both models. Defaults (ASSUMPTION A-GC-02, replace with the real clip
// ranges in G4a): avatar clips 30 frames; cast clips 8..11 run from the landing frame - 30 to
// the landing frame + 15 (table); cork "Cork_ABC" bite clips 0..120, nibbles
// "Cork_0xx" 0..45, "Cork_000" 0..30.
class HeadlessAnimator : public AnimationPort {
 public:
  struct Range {
    float start = 0, end = 30;
  };
  HeadlessAnimator();

  void set_avatar_range(int anim_id, Range r) { avatar_ranges_[anim_id] = r; }
  void set_cork_range(const std::string& clip, Range r) { cork_ranges_[clip] = r; }
  // Char type for the cast landing table (avatar).
  void set_char_type(int t) { char_type_ = t; }
  void advance(float dt);

  void play_avatar(int anim_id, bool loop) override;
  bool avatar_playing() const override { return avatar_.playing; }
  float avatar_frame() const override { return avatar_.frame; }
  bool play_cork(const std::string& clip, bool loop) override;
  bool cork_has_clip() const override { return !cork_name_.empty(); }
  bool cork_playing() const override { return cork_.playing; }
  float cork_frame() const override { return cork_.frame; }

  int avatar_anim() const { return avatar_id_; }
  const std::string& cork_clip() const { return cork_name_; }

 private:
  struct Clip {
    Range r;
    float frame = 0;
    bool loop = false;
    bool playing = false;
  };
  Range avatar_range(int id) const;
  Range cork_range(const std::string& clip) const;
  static void step(Clip& c, float frames);

  std::map<int, Range> avatar_ranges_;
  std::map<std::string, Range> cork_ranges_;
  Clip avatar_, cork_;
  int avatar_id_ = -1;
  std::string cork_name_;
  int char_type_ = 0;
};

}  // namespace fc::fishing
