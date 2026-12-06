// Keyboard and mouse with the original LeInputDI8 semantics (DirectInput 8 wrappers that
// were statically linked into FishingChamp.exe, source "LeInput\LeInputDI8.cpp").
//
//   LeInputDI8 manager ctor (DirectInput8Create) -> Input
//   keyboard ctor, 0x210 bytes (c_dfDIKeyboard, coop level 6) -> Keyboard
//   mouse ctor, 0x84 bytes (c_dfDIMouse, coop level 6) -> Mouse
//
// The original polls the devices once per frame from the state update (calls
// keyboard and mouse +4). Game code then asks the polled snapshot.
// Here SDL3 events (or a scenario script) feed the "live" device state, and update()
// takes the snapshot exactly where the original called GetDeviceState.
//
// Coop level 6 = DISCL_NONEXCLUSIVE | DISCL_FOREGROUND: the original loses input while
// the window is inactive. SDL only sends events to the focused window, which gives the
// same result; scenario input is injected directly and does not need focus.
#pragma once

#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>

#include "engine/platform/dik.h"

union SDL_Event;

namespace fc::platform {

// LeInputDI8 keyboard. Vtable
//   Acquire Unacquire Update
//   IsDown Pressed WaitRelease
//   AnyDown AnyPressed
class Keyboard {
 public:
  Keyboard() = default;

  // Acquire()/Unacquire(); +8 holds the acquired flag.
  void acquire() { acquired_ = true; }
  void unacquire() { acquired_ = false; }
  bool acquired() const { return acquired_; }

  // Update: GetDeviceState(256). Returns <0 (DIERR_NOTACQUIRED)
  // when not acquired, like IDirectInputDevice8::GetDeviceState; the snapshot is kept.
  int update();

  // 1 while the key is down in the snapshot. Side effect: sets the
  // key's "was down" latch ([dik]), which Pressed() consumes.
  bool is_down(Dik key);
  // fires ONCE when the key is UP and its latch is set, i.e. on the
  // first poll after a release (a key-up edge). While the key is down it only sets the latch.
  bool pressed(Dik key);
  // the original busy-waits (re-polling the device) until the key is
  // released, then returns 1. A frame loop cannot block, so this returns 1 while the key is
  // down and sets the latch; the caller sees the release on a later frame. [deviation]
  bool wait_release(Dik key);
  // any key down in the snapshot.
  bool any_down() const;
  // the first latched key that is now up -> clears it, returns 1.
  bool any_pressed();

  // Live device state (what GetDeviceState would read right now).
  void set_live(Dik key, bool down) { live_[key] = down ? 0x80 : 0x00; }
  bool live_down(Dik key) const { return (live_[key] & 0x80) != 0; }
  void release_all_live() { live_.fill(0); }

  std::uint8_t snapshot(Dik key) const { return state_[key]; }

 private:
  bool acquired_ = false;
  std::array<std::uint8_t, 256> state_{};   // DIK state bytes (0x80 = down)
  std::array<std::uint8_t, 256> latch_{};   // "seen down" latches
  std::array<std::uint8_t, 256> live_{};    // device side (not in the original object)
};

enum class MouseButton : int { Left = 0, Right = 1, Middle = 2 };

// LeInputDI8 mouse. Vtable
//   Update Acquire Unacquire

//   SetPos(x,y), SetBounds(xmin,ymin,xmax,ymax,zmin,zmax)
//   button L/R/M
//   click L/R/M
//   double click L/R
// X/Y/Z are NOT the Windows cursor: they accumulate the relative DirectInput motion and
// are clamped to the bounds FLApp sets (0,0)-(width,height), z 0..1000.
class Mouse {
 public:
  Mouse() = default;

  void acquire() { acquired_ = true; }
  void unacquire() { acquired_ = false; }
  bool acquired() const { return acquired_; }

  // Update: reads the relative motion since the last poll and the buttons.
  int update();

  int x() const { return x_; }
  int y() const { return y_; }
  int z() const { return z_; }
  int dx() const { return dx_; }
  int dy() const { return dy_; }
  int dz() const { return dz_; }

  // SetPos.
  void set_pos(int x, int y) {
    x_ = x;
    y_ = y;
  }
  // SetBounds (argument order of the original: xmin, ymin, xmax, ymax, zmin, zmax).
  void set_bounds(int xmin, int ymin, int xmax, int ymax, int zmin, int zmax);

  // the raw button byte from the last poll (0x80 = down).
  std::uint32_t button(MouseButton b) const { return buttons_[static_cast<int>(b)]; }
  // fires once on the first poll after a release.
  bool clicked(MouseButton b);
  // a second press within the double-click time of a click.
  bool double_clicked(MouseButton b);

  // Double-click window in ms (ctor: GetDoubleClickTime()).
  void set_double_click_ms(std::uint32_t ms) { double_click_ms_ = ms; }
  // Time source for click timestamps (the original calls timeGetTime()).
  void set_clock(std::function<std::uint32_t()> now_ms) { now_ms_ = std::move(now_ms); }

  // Live device side: relative motion and buttons since the last poll.
  void add_motion(float dx, float dy) {
    pending_dx_ += dx;
    pending_dy_ += dy;
  }
  void add_wheel(float dz) { pending_dz_ += dz; }
  void set_live_button(MouseButton b, bool down) { live_buttons_[static_cast<int>(b)] = down; }
  bool live_button(MouseButton b) const { return live_buttons_[static_cast<int>(b)]; }

 private:
  std::uint32_t now() const;

  bool acquired_ = false;
  std::uint32_t double_click_ms_ = 500;
  std::array<std::uint32_t, 3> buttons_{}; // (byte value 0 or 0x80)
  std::array<int, 3> down_latch_{};        // set while a button was seen down
  std::array<int, 3> click_flag_{};        // "a click happened" (double-click arm)
  std::array<std::uint32_t, 3> click_ms_{};// time of that click
  int x_ = 0, y_ = 0, z_ = 0;
  int dx_ = 0, dy_ = 0, dz_ = 0;
  int xmin_ = 0, xmax_ = 0;
  int ymin_ = 0, ymax_ = 0;
  int zmin_ = 0, zmax_ = 0;
  // device side
  float pending_dx_ = 0, pending_dy_ = 0, pending_dz_ = 0;
  std::array<bool, 3> live_buttons_{};
  std::function<std::uint32_t()> now_ms_;
};

// LeInputDI8 manager + the two devices
// (keyboard, mouse), plus what the window system supplies on top:
// the window cursor position (UI hit testing), key-down messages (FLApp::Run's message
// branch, e.g. F4) and typed text (edit boxes).
class Input {
 public:
  Input();

  Keyboard& keyboard() { return keyboard_; }
  Mouse& mouse() { return mouse_; }
  const Keyboard& keyboard() const { return keyboard_; }
  const Mouse& mouse() const { return mouse_; }

  // (state begin): Acquire keyboard and mouse.
  void acquire_all();
  // (state 8 begin): Unacquire keyboard and mouse.
  void unacquire_all();
  // (every state update): poll both devices; on failure re-acquire and poll again.
  void poll();

  // Feeds one SDL event into the live device state. Ignored while device events are off
  // (scenario runs take input only from the script).
  void handle_sdl_event(const SDL_Event& ev);
  void set_device_events_enabled(bool on) { device_events_ = on; }
  bool device_events_enabled() const { return device_events_; }

  // --- injection (scenario runner, tests) -----------------------------------------------
  void inject_key(Dik key, bool down);
  // Moves the window cursor to (x, y); the DirectInput mouse sees the difference as motion.
  void inject_cursor(int x, int y);
  // Relative motion only (cursor follows).
  void inject_motion(float dx, float dy);
  void inject_button(MouseButton b, bool down);
  void inject_text(const std::string& utf8);

  // Window cursor position (client pixels), as the UI sees it.
  int cursor_x() const { return cursor_x_; }
  int cursor_y() const { return cursor_y_; }

  // Key-down "messages" since the last take (window message side; the original tests
  // wParam == VK_F4 in its message loop). DIK codes, oldest first.
  std::deque<Dik> take_key_messages();
  // Typed text since the last take (UTF-8).
  std::string take_text();

 private:
  Keyboard keyboard_;
  Mouse mouse_;
  bool device_events_ = true;
  int cursor_x_ = 0;
  int cursor_y_ = 0;
  std::deque<Dik> key_messages_;
  std::string text_;
};

}  // namespace fc::platform
