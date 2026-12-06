#include <catch2/catch_test_macros.hpp>

#include "engine/platform/input.h"

using fc::platform::Input;
using fc::platform::Keyboard;
using fc::platform::Mouse;
using fc::platform::MouseButton;
namespace dik = fc::platform::dik;

TEST_CASE("unit.input.keyboard_latches", "[unit]") {
  Keyboard kb;
  REQUIRE(kb.update() < 0);  // not acquired -> DIERR_NOTACQUIRED, like GetDeviceState
  kb.acquire();
  REQUIRE(kb.update() == 0);

  kb.set_live(dik::SPACE, true);
  REQUIRE_FALSE(kb.is_down(dik::SPACE));  // the snapshot is taken by update(), not live
  kb.update();
  REQUIRE(kb.is_down(dik::SPACE));
  REQUIRE(kb.any_down());
  REQUIRE_FALSE(kb.pressed(dik::SPACE));  // down: only latches
  kb.set_live(dik::SPACE, false);
  kb.update();
  REQUIRE_FALSE(kb.is_down(dik::SPACE));
  REQUIRE(kb.pressed(dik::SPACE));        // release edge, once
  REQUIRE_FALSE(kb.pressed(dik::SPACE));

  // A key nobody looked at while it was down never fires Pressed().
  kb.set_live(dik::A, true);
  kb.update();
  kb.set_live(dik::A, false);
  kb.update();
  REQUIRE_FALSE(kb.pressed(dik::A));

  // AnyPressed latches every down key and reports the first released one.
  kb.set_live(dik::B, true);
  kb.update();
  REQUIRE_FALSE(kb.any_pressed());
  kb.set_live(dik::B, false);
  kb.update();
  REQUIRE(kb.any_pressed());
  REQUIRE_FALSE(kb.any_pressed());

  // WaitRelease (deviation: no busy wait) reports a held key and latches it.
  kb.set_live(dik::RETURN, true);
  kb.update();
  REQUIRE(kb.wait_release(dik::RETURN));
  kb.set_live(dik::RETURN, false);
  kb.update();
  REQUIRE_FALSE(kb.wait_release(dik::RETURN));
  REQUIRE(kb.pressed(dik::RETURN));
}

// mouse Update: relative motion accumulates into a clamped position.
TEST_CASE("unit.input.mouse_motion", "[unit]") {
  Mouse m;
  m.acquire();
  m.set_bounds(0, 0, 1024, 768, 0, 1000);  // as FLApp
  m.add_motion(30.0f, 40.0f);
  REQUIRE(m.update() == 0);
  REQUIRE(m.x() == 30);
  REQUIRE(m.y() == 40);
  REQUIRE(m.dx() == 30);
  REQUIRE(m.update() == 0);
  REQUIRE(m.dx() == 0);  // no motion since the last poll
  REQUIRE(m.x() == 30);

  m.add_motion(-100.0f, 5000.0f);  // clamps to the bounds
  m.update();
  REQUIRE(m.x() == 0);
  REQUIRE(m.y() == 768);
  REQUIRE(m.dx() == -100);  // the delta is reported unclamped

  m.add_motion(0.6f, 0.0f);  // fractions carry over to the next poll
  m.update();
  REQUIRE(m.dx() == 0);
  m.add_motion(0.6f, 0.0f);
  m.update();
  REQUIRE(m.dx() == 1);

  m.add_wheel(240.0f);
  m.update();
  REQUIRE(m.dz() == 240);
  REQUIRE(m.z() == 240);
}

// click and double click.
TEST_CASE("unit.input.mouse_clicks", "[unit]") {
  Mouse m;
  std::uint32_t now = 1000;
  m.set_clock([&now] { return now; });
  m.set_double_click_ms(500);
  m.acquire();

  m.set_live_button(MouseButton::Left, true);
  m.update();
  REQUIRE(m.button(MouseButton::Left) == 0x80);
  REQUIRE_FALSE(m.clicked(MouseButton::Left));
  m.set_live_button(MouseButton::Left, false);
  m.update();
  REQUIRE(m.clicked(MouseButton::Left));
  REQUIRE_FALSE(m.clicked(MouseButton::Left));

  // Right double click: release arms it, the next press within 500 ms fires.
  m.set_live_button(MouseButton::Right, true);
  m.update();
  m.set_live_button(MouseButton::Right, false);
  m.update();
  REQUIRE_FALSE(m.double_clicked(MouseButton::Right));  // arms at t=1000
  now = 1300;
  m.set_live_button(MouseButton::Right, true);
  m.update();
  REQUIRE(m.double_clicked(MouseButton::Right));

  // Too slow: no double click.
  m.set_live_button(MouseButton::Right, false);
  m.update();
  REQUIRE_FALSE(m.double_clicked(MouseButton::Right));  // arms at t=1300
  now = 2000;
  m.set_live_button(MouseButton::Right, true);
  m.update();
  REQUIRE_FALSE(m.double_clicked(MouseButton::Right));
}

TEST_CASE("unit.input.manager", "[unit]") {
  Input in;
  in.mouse().set_bounds(0, 0, 1024, 768, 0, 1000);
  in.poll();  // re-acquires on failure
  REQUIRE(in.keyboard().acquired());
  REQUIRE(in.mouse().acquired());

  in.inject_cursor(200, 100);
  in.inject_key(dik::F4, true);
  in.inject_key(dik::F4, false);
  in.poll();
  REQUIRE(in.cursor_x() == 200);
  REQUIRE(in.mouse().x() == 200);
  auto msgs = in.take_key_messages();
  REQUIRE(msgs.size() == 1);
  REQUIRE(msgs[0] == dik::F4);
  REQUIRE(in.take_key_messages().empty());
  // Down and up between two polls: DirectInput's immediate state never sees the key.
  REQUIRE_FALSE(in.keyboard().is_down(dik::F4));

  in.unacquire_all();
  REQUIRE_FALSE(in.keyboard().acquired());
}
