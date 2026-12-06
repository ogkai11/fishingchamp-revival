#include "fl_objects/tension/tension_hud.h"

#include "fl_objects/fishing/fishing_tables.h"

namespace fc::tension {

namespace T = fishing::tables;

void StatusHud::reset() {
  pulse = 0;
  pulse_t = 0;
  wobble_t = 0;
  pulse_frame = 0;
  w = 128;
  h = 256;
  pulse_type = 0;
  wobble_frame = 0;
}

void StatusHud::animate(float dt) {
  if (pulse == 0) {
    w = T::kStatusSize[static_cast<std::size_t>(pulse_frame)][0];
    h = T::kStatusSize[static_cast<std::size_t>(pulse_frame)][1];
    wobble_t += dt;
    if (T::kHudFrameTime <= wobble_t) {
      wobble_t = 0;
      wobble_frame += 1;
      if (0x1D < wobble_frame) wobble_frame = 0;
      x = T::kStatusWobble[static_cast<std::size_t>(wobble_frame)][0];
      y = T::kStatusWobble[static_cast<std::size_t>(wobble_frame)][1];
    }
  } else {
    pulse_t += dt;
    if (T::kHudFrameTime <= pulse_t) {
      pulse_frame += 1;
      if (T::kStatusFrames[static_cast<std::size_t>(pulse_type & 1)] <= pulse_frame) {
        pulse = 0;
        pulse_type = 0;
        pulse_frame = 0;
      }
      pulse_t = 0;
    }
    w = T::kStatusSize[static_cast<std::size_t>(pulse_frame)][0];
    h = T::kStatusSize[static_cast<std::size_t>(pulse_frame)][1];
  }
}

int face_mood_for(float pct) {
  if (pct <= 20.0f) return 2;
  if (pct <= 50.0f) return 1;
  return 0;
}

void FishFaceHud::reset() {
  mood = 0;
  wobble_frame = 0;
  t = 0;
  wobble_t = 0;
  locked = 0;
  zoom = 0;
  sprite = T::kFaceMoods[0].first;
  w = T::kFaceSize[0][0];
  h = T::kFaceSize[0][1];
}

void FishFaceHud::anger() {
  t = 0;
  phase = 0;
  frame_count = 0;
  mood = 3;
  sprite = T::kFaceMoods[3].first;
  zoom = 1;
}

void FishFaceHud::set_mood(int a, int b) {
  mood = b != 0 ? 7 : a + 4;
  sprite = 0;
  frame_count = 0;
  t = 0;
  phase = 0;
  size_index = 0;
  locked = 1;
}

void FishFaceHud::trigger(int p, fishing::Events* ev) {
  size_index = p;
  if (p == 1) {
    anger();
    if (ev) ev->push(fishing::Ev::kAnnounce, 0x19);
  }
}

void FishFaceHud::animate(float dt, float distance_pct) {
  t += dt;
  if (phase == 0) {
    if (T::kHudFrameTime <= t) {
      frame_count += 1;
      if (frame_count < T::kFaceMoods[static_cast<std::size_t>(mood)].frames) {
        sprite = (mood < 4) ? T::kFaceMoods[static_cast<std::size_t>(mood)].first + frame_count
                            : frame_count;
      } else {
        t = 0;
        phase = 1;
        frame_count = 0;
      }
    }
  } else if (0.5f <= t) {
    if (mood < 4 || locked == 0) mood = face_mood_for(distance_pct);
    frame_count = 0;
    t = 0;
    phase = 0;
    sprite = (mood < 4) ? T::kFaceMoods[static_cast<std::size_t>(mood)].first : 0;
    size_index = 0;
    zoom = 0;
  }
  w = T::kFaceSize[static_cast<std::size_t>(size_index & 1)][0];
  h = T::kFaceSize[static_cast<std::size_t>(size_index & 1)][1];
  if (zoom == 0) {
    wobble_t += dt;
    if (T::kHudFrameTime <= wobble_t) {
      wobble_t = 0;
      wobble_frame += 1;
      if (0x1D < wobble_frame) wobble_frame = 0;
      x = T::kFaceWobble[static_cast<std::size_t>(wobble_frame)][0];
      y = T::kFaceWobble[static_cast<std::size_t>(wobble_frame)][1];
    }
  }
}

void RoundHud::reset() {
  knob_angle = 0;
  type = 0;
  frame = 0;
  active = 0;
  t = 0;
}

void RoundHud::trigger(int p) {
  type = p;
  if (p == 1) {
    active = 1;
    frame = 0;
  }
}

void RoundHud::animate(float dt) {
  if (knob_angle != 0.0) {
    knob_applied = static_cast<float>(knob_angle);
    knob_angle = 0;
  }
  if (active != 0) {
    t += dt;
    if (T::kHudFrameTime <= t) {
      frame += 1;
      if (T::kRoundFrames[static_cast<std::size_t>(type & 1)] <= frame) {
        active = 0;
        type = 0;
        frame = 0;
      }
      t = 0;
    }
  }
}

}  // namespace fc::tension
