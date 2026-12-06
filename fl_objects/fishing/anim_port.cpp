#include "fl_objects/fishing/anim_port.h"

#include "fl_objects/fishing/fishing_tables.h"

namespace fc::fishing {

namespace {
constexpr float kFps = 30.0f;  // (docs/formats/i3d.md §5)
}

HeadlessAnimator::HeadlessAnimator() = default;

HeadlessAnimator::Range HeadlessAnimator::avatar_range(int id) const {
  auto it = avatar_ranges_.find(id);
  if (it != avatar_ranges_.end()) return it->second;
  if (id >= tables::anim::kCastBase && id <= tables::anim::kCastBoss) {
    const int style = (id == tables::anim::kCastBoss) ? 3 : id - tables::anim::kCastBase + 1;
    const int idx = style + char_type_ * 4;
    const float land = (idx >= 0 && idx < 16) ? tables::kCastLandFrame[static_cast<std::size_t>(idx)] : 30.0f;
    return Range{land - 30.0f, land + 15.0f};
  }
  return Range{0.0f, 30.0f};
}

HeadlessAnimator::Range HeadlessAnimator::cork_range(const std::string& clip) const {
  auto it = cork_ranges_.find(clip);
  if (it != cork_ranges_.end()) return it->second;
  if (clip == "Cork_000") return Range{0.0f, 30.0f};
  if (clip.size() == 8 && clip.compare(0, 6, "Cork_0") == 0) return Range{0.0f, 45.0f};
  return Range{0.0f, 120.0f};
}

// Clip playback rule: frame += delta; past the end a looping clip
// jumps back to the start (not modulo), others clamp and stop.
void HeadlessAnimator::step(Clip& c, float frames) {
  if (!c.playing) return;
  c.frame += frames;
  if (c.frame > c.r.end) {
    if (c.loop) {
      c.frame = c.r.start;
    } else {
      c.frame = c.r.end;
      c.playing = false;
    }
  }
}

void HeadlessAnimator::advance(float dt) {
  step(avatar_, dt * kFps);
  step(cork_, dt * kFps);
}

void HeadlessAnimator::play_avatar(int anim_id, bool loop) {
  avatar_id_ = anim_id;
  avatar_.r = avatar_range(anim_id);
  avatar_.frame = avatar_.r.start;
  avatar_.loop = loop;
  avatar_.playing = true;
}

bool HeadlessAnimator::play_cork(const std::string& clip, bool loop) {
  cork_name_ = clip;
  cork_.r = cork_range(clip);
  cork_.frame = cork_.r.start;
  cork_.loop = loop;
  cork_.playing = true;
  return true;
}

}  // namespace fc::fishing
