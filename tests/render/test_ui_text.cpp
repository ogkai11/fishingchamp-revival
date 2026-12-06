// U1 text renderer on WARP: GDI glyphs (aliased, like RE\step4_fresh.png), drawn through the UI
// sprite in the text colour, clipped to a rectangle; plus the UI colour fill.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>

#include "fl_2dui/text_renderer.h"
#include "fl_2dui/ui_renderer.h"
#include "render_support.h"

using namespace fc::render;
using namespace fc::render::d3d9;

TEST_CASE("render.ui_text_aliased", "[render][ui]") {
  fc::test::WarpRig rig;
  rig.init(256, 64);
  rig.ffp.clear(clear::TARGET | clear::ZBUFFER, 0xFFFFFFFF, 1.0f, 0);

  fc::ui::FontCache fonts(rig.device.Get());
  fc::ui::FontDesc d;  // Tahoma 13: the font every shipped .mpd defines (Tahoma13 = -13)
  fc::ui::GdiFont* f = fonts.get(d);
  REQUIRE(f);
  CHECK(f->line_height() == 13);
  const std::wstring text = L"You have been";
  const int w = f->width(text);
  CHECK(w > 40);
  CHECK(w < 120);

  fc::ui::UiRenderer r(rig.ffp);
  r.begin();
  f->draw(r, 10, 10, text, 0xFF000000, fc::ui::Rect{0, 0, 256, 64});
  // the same text in red, clipped to x < 30
  f->draw(r, 10, 40, text, 0xFFFF0000, fc::ui::Rect{0, 0, 30, 64});
  r.fill(fc::ui::Rect{200, 10, 210, 20}, 0xFF00FF00);
  r.end();
  const Image img = rig.read();
  fc::test::save_png(img, "ui_text");

  int ink = 0, minx = 999, maxx = -1, miny = 999, maxy = -1, red_right = 0;
  for (int y = 0; y < img.height; ++y) {
    for (int x = 0; x < img.width; ++x) {
      const std::uint8_t* p = img.pixel(x, y);
      const bool white = p[0] == 255 && p[1] == 255 && p[2] == 255;
      const bool black = p[0] == 0 && p[1] == 0 && p[2] == 0;
      const bool red = p[0] == 255 && p[1] == 0 && p[2] == 0;
      const bool green = p[0] == 0 && p[1] == 255 && p[2] == 0;
      INFO("pixel " << x << "," << y << " = " << int(p[0]) << "," << int(p[1]) << "," << int(p[2]));
      REQUIRE((white || black || red || green));  // aliased: no grey edge pixels
      if (black) {
        ++ink;
        minx = std::min(minx, x);
        maxx = std::max(maxx, x);
        miny = std::min(miny, y);
        maxy = std::max(maxy, y);
      }
      if (red && x >= 30) ++red_right;
      if (green) CHECK((x >= 200 && x < 210 && y >= 10 && y < 20));
    }
  }
  CHECK(ink > 100);
  CHECK(minx >= 10);
  CHECK(maxx < 10 + w);
  CHECK(miny >= 10);
  CHECK(maxy < 10 + 13 + 3);  // inside the line (+ descenders)
  CHECK(red_right == 0);       // clipped
}

TEST_CASE("unit.ui_wrap_text", "[render][ui]") {
  fc::test::WarpRig rig;
  rig.init(16, 16);
  fc::ui::FontCache fonts(rig.device.Get());
  fc::ui::GdiFont* f = fonts.get(fc::ui::FontDesc{});
  REQUIRE(f);
  // The disconnect message in the 187-pixel box of FlCErrMsgBoxOne_Common: two lines, the
  // first keeps its trailing space, the CR stays on the last line (RE\step4_fresh.png).
  const auto lines = fc::ui::wrap_text(*f, L"You have been disconnected from the server.\r", 187);
  REQUIRE(lines.size() == 2);
  CHECK(lines[0] == L"You have been disconnected from the ");
  CHECK(lines[1] == L"server.\r");
  CHECK(f->width(lines[1]) > f->width(L"server."));
  const auto one = fc::ui::wrap_text(*f, L"abc\ndef", 500);
  REQUIRE(one.size() == 2);
}
