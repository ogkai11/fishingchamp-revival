#include "engine/platform/input.h"

#include <windows.h>
#include <mmsystem.h>

#include <SDL3/SDL.h>

#include <cmath>

namespace fc::platform {
namespace {

// IDirectInputDevice8::GetDeviceState on an unacquired device.
constexpr int kDiErrNotAcquired = -0x7ff8ffeb;  // 0x80070015, also returned

// DirectInput reports the wheel in WHEEL_DELTA units (120 per notch).
constexpr float kWheelDelta = 120.0f;

int take_whole(float& pending) {
  // Whole pixels go to this poll; the fraction stays for the next one.
  const float whole = std::trunc(pending);
  pending -= whole;
  return static_cast<int>(whole);
}

}  // namespace

// ---------------------------------------------------------------------------------- Keyboard

// LeInputDI8 keyboard Update: GetDeviceState(0x100).
int Keyboard::update() {
  if (!acquired_) return kDiErrNotAcquired;
  state_ = live_;
  return 0;
}

// keyboard IsDown.
bool Keyboard::is_down(Dik key) {
  if (state_[key] & 0x80) {
    latch_[key] = 1;
    return true;
  }
  return false;
}

// keyboard Pressed: a release edge of a latched key.
bool Keyboard::pressed(Dik key) {
  if ((state_[key] & 0x80) == 0) {
    if (latch_[key] != 0) {
      latch_[key] = 0;
      return true;
    }
  } else {
    latch_[key] = 1;
  }
  return false;
}

// keyboard WaitRelease. See the header for the deviation.
bool Keyboard::wait_release(Dik key) {
  if (state_[key] & 0x80) {
    latch_[key] = 1;
    return true;
  }
  return false;
}

// keyboard AnyDown.
bool Keyboard::any_down() const {
  for (int i = 0; i < 0x100; ++i) {
    if (state_[i] & 0x80) return true;
  }
  return false;
}

// keyboard AnyPressed.
bool Keyboard::any_pressed() {
  for (int i = 0; i < 0x100; ++i) {
    if ((state_[i] & 0x80) == 0) {
      if (latch_[i] != 0) {
        latch_[i] = 0;
        return true;
      }
    } else {
      latch_[i] = 1;
    }
  }
  return false;
}

// ------------------------------------------------------------------------------------- Mouse

std::uint32_t Mouse::now() const { return now_ms_ ? now_ms_() : timeGetTime(); }

void Mouse::set_bounds(int xmin, int ymin, int xmax, int ymax, int zmin, int zmax) {
  // p1, p2, p3, p4, p5, p6
  xmin_ = xmin;
  ymin_ = ymin;
  xmax_ = xmax;
  ymax_ = ymax;
  zmin_ = zmin;
  zmax_ = zmax;
}

// LeInputDI8 mouse Update: GetDeviceState(sizeof(DIMOUSESTATE) = 0x10).
int Mouse::update() {
  if (!acquired_) return kDiErrNotAcquired;
  const int lx = take_whole(pending_dx_);
  const int ly = take_whole(pending_dy_);
  const int lz = take_whole(pending_dz_);

  dx_ = lx;
  x_ += lx;
  dy_ = ly;
  y_ += ly;
  dz_ = lz;
  z_ += lz;
  // The original clamps each axis to [min, max] (written as two compares per axis).
  if (x_ < xmin_ || xmax_ < x_) x_ = (x_ < xmin_) ? xmin_ : xmax_;
  if (y_ < ymin_ || ymax_ < y_) y_ = (y_ < ymin_) ? ymin_ : ymax_;
  if (z_ < zmin_ || zmax_ < z_) z_ = (z_ < zmin_) ? zmin_ : zmax_;

  for (int i = 0; i < 3; ++i) {
    const std::uint8_t byte = live_buttons_[i] ? 0x80 : 0x00;  // DIMOUSESTATE.rgbButtons[i]
    buttons_[i] = byte;
    if (byte != 0) down_latch_[i] = 1;
  }
  return 0;
}

// (L) / (R) / (M): click = first poll with the button up
// after it was seen down.
bool Mouse::clicked(MouseButton b) {
  const int i = static_cast<int>(b);
  if (down_latch_[i] != 0 && buttons_[i] == 0) {
    click_flag_[i] = 1;
    down_latch_[i] = 0;
    click_ms_[i] = now();
    return true;
  }
  return false;
}

// (L) / (R): the first release arms the timer; the next press within
// GetDoubleClickTime() reports the double click.
bool Mouse::double_clicked(MouseButton b) {
  const int i = static_cast<int>(b);
  if (buttons_[i] == 0 && down_latch_[i] != 0) {
    down_latch_[i] = 0;
    click_flag_[i] = 1;
    click_ms_[i] = now();
  } else if (click_flag_[i] != 0 && buttons_[i] != 0) {
    click_flag_[i] = 0;
    if (now() - click_ms_[i] <= double_click_ms_) return true;
  }
  return false;
}

// ------------------------------------------------------------------------------------- Input

Input::Input() {
  // double-click time from GetDoubleClickTime().
  mouse_.set_double_click_ms(GetDoubleClickTime());
}

void Input::acquire_all() {
  keyboard_.acquire();
  mouse_.acquire();
}

void Input::unacquire_all() {
  keyboard_.unacquire();
  mouse_.unacquire();
}

void Input::poll() {
  if (keyboard_.update() < 0) {
    keyboard_.acquire();
    keyboard_.update();
  }
  if (mouse_.update() < 0) {
    mouse_.acquire();
    mouse_.update();
  }
}

void Input::handle_sdl_event(const SDL_Event& ev) {
  if (!device_events_) return;
  switch (ev.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
      const Dik d = sdl_scancode_to_dik(static_cast<int>(ev.key.scancode));
      if (d != 0) inject_key(d, ev.type == SDL_EVENT_KEY_DOWN);
      break;
    }
    case SDL_EVENT_MOUSE_MOTION:
      cursor_x_ = static_cast<int>(ev.motion.x);
      cursor_y_ = static_cast<int>(ev.motion.y);
      mouse_.add_motion(ev.motion.xrel, ev.motion.yrel);
      break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
      const bool down = ev.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
      cursor_x_ = static_cast<int>(ev.button.x);
      cursor_y_ = static_cast<int>(ev.button.y);
      if (ev.button.button == SDL_BUTTON_LEFT) mouse_.set_live_button(MouseButton::Left, down);
      if (ev.button.button == SDL_BUTTON_RIGHT) mouse_.set_live_button(MouseButton::Right, down);
      if (ev.button.button == SDL_BUTTON_MIDDLE) mouse_.set_live_button(MouseButton::Middle, down);
      break;
    }
    case SDL_EVENT_MOUSE_WHEEL:
      mouse_.add_wheel(ev.wheel.y * kWheelDelta);
      break;
    case SDL_EVENT_TEXT_INPUT:
      if (ev.text.text) text_ += ev.text.text;
      break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
      // Foreground-only devices see every key/button as released when focus goes away.
      keyboard_.release_all_live();
      mouse_.set_live_button(MouseButton::Left, false);
      mouse_.set_live_button(MouseButton::Right, false);
      mouse_.set_live_button(MouseButton::Middle, false);
      break;
    default:
      break;
  }
}

void Input::inject_key(Dik key, bool down) {
  // A Windows key-down message repeats while held; a state change is enough here.
  if (down) key_messages_.push_back(key);
  keyboard_.set_live(key, down);
}

void Input::inject_cursor(int x, int y) {
  mouse_.add_motion(static_cast<float>(x - cursor_x_), static_cast<float>(y - cursor_y_));
  cursor_x_ = x;
  cursor_y_ = y;
}

void Input::inject_motion(float dx, float dy) {
  mouse_.add_motion(dx, dy);
  cursor_x_ += static_cast<int>(std::lround(dx));
  cursor_y_ += static_cast<int>(std::lround(dy));
}

void Input::inject_button(MouseButton b, bool down) { mouse_.set_live_button(b, down); }

void Input::inject_text(const std::string& utf8) { text_ += utf8; }

std::deque<Dik> Input::take_key_messages() {
  std::deque<Dik> out;
  out.swap(key_messages_);
  return out;
}

std::string Input::take_text() {
  std::string out;
  out.swap(text_);
  return out;
}

}  // namespace fc::platform
