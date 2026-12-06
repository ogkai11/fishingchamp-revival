// U1 widget behaviour on a hand-built MPD (no game files): unit.ui_events and friends.
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "engine/assets/mpd.h"
#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/panels/panel.h"
#include "fl_2dui/widgets/control.h"

namespace mpd = fc::assets::mpd;
using namespace fc::ui;

namespace {

using Bytes = std::vector<std::uint8_t>;

void put_u32(Bytes& b, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}
Bytes chunk(std::uint32_t tag, const Bytes& payload) {
  Bytes b;
  put_u32(b, tag);
  put_u32(b, static_cast<std::uint32_t>(payload.size() + 8));
  b.insert(b.end(), payload.begin(), payload.end());
  return b;
}
Bytes cat(std::initializer_list<Bytes> parts) {
  Bytes b;
  for (const Bytes& p : parts) b.insert(b.end(), p.begin(), p.end());
  return b;
}
Bytes str(std::string_view s) {
  Bytes b(s.begin(), s.end());
  b.push_back(0);
  return b;
}
Bytes u32(std::uint32_t v) {
  Bytes b;
  put_u32(b, v);
  return b;
}
Bytes i32s(std::initializer_list<std::int32_t> v) {
  Bytes b;
  for (std::int32_t x : v) put_u32(b, static_cast<std::uint32_t>(x));
  return b;
}

// common control properties (MBase2D/MRectObject)
Bytes props(std::string_view name, std::uint32_t id, int x, int y, int w, int h, std::uint32_t flags) {
  return cat({chunk(0x10, str(name)), chunk(0x02000020, i32s({x, y})), chunk(0x02000010, u32(flags)),
              chunk(0x02000040, u32(id)), chunk(0x02000030, i32s({0, 0, w, h}))});
}
Bytes image_ref(std::string_view name) {
  return chunk(mpd::tag::MResource2DInfo, cat({u32(mpd::tag::MImage), str(name), i32s({0, 1, 0, 0})}));
}
// A 2x2 32 bpp MImage.
Bytes image(std::string_view name) {
  Bytes dib = i32s({2, 2, 32, 0, 6, 0, 0, 1000});
  put_u32(dib, 2);                // flags
  put_u32(dib, 0);                // colour key (4 bytes for 32 bpp)
  for (int i = 0; i < 4; ++i) put_u32(dib, 0xFF336699);
  return chunk(mpd::tag::MImage, cat({chunk(0x10, str(name)), chunk(mpd::tag::MDib, dib)}));
}
Bytes state(std::string_view name) { return chunk(mpd::tag::MStatic, cat({props(name, 0, 0, 0, 2, 2, 1), image_ref("px")})); }
Bytes button(std::uint32_t tag, std::string_view name, std::uint32_t id, int x, int y, std::uint32_t flags,
             std::uint32_t repeat = 0) {
  Bytes p = props(name, id, x, y, 40, 20, flags);
  if (repeat) p = cat({p, chunk(0x02020030, u32(repeat))});
  return chunk(tag, cat({p, state("Normal"), state("Disable"), state("Push"), state("Over"), state("PushOver")}));
}

// MData { Resources { px }, MFrame root { panel FlCServerFrame (0x2082201) { buttons, radios, edit } } }
Bytes test_mpd() {
  Bytes res = chunk(mpd::tag::MResourceCollection, cat({chunk(0x10, str("Resources")), image("px")}));
  Bytes edit = chunk(mpd::tag::MEditBox, cat({props("Name", 9, 10, 200, 100, 13, 1), chunk(0x02060010, str("")),
                                              chunk(0x02060040, u32(4))}));
  Bytes digits = chunk(mpd::tag::MEditBox, cat({props("Digits", 10, 10, 220, 100, 13, 1 | 0x8000000),
                                                chunk(0x02060040, u32(0))}));
  Bytes panel = chunk(0x2082201, cat({props("panel", 0, 0, 0, 300, 300, 1),
                                      button(mpd::tag::MButton, "Ok", 2, 10, 10, 1),
                                      button(mpd::tag::MButton, "Off", 3, 10, 40, 1 | 0x10),
                                      button(mpd::tag::MButton, "Repeat", 4, 10, 70, 1, 500),
                                      button(mpd::tag::MRadioButton, "R1", 5, 100, 10, 1),
                                      button(mpd::tag::MRadioButton, "R2", 6, 100, 40, 1),
                                      edit, digits}));
  Bytes root = chunk(mpd::tag::MFrame, cat({props("bg", 0, 0, 0, 10, 10, 1), image_ref("px"), panel}));
  return chunk(mpd::tag::MData, cat({res, root}));
}

struct Rig {
  std::shared_ptr<mpd::Document> doc = std::make_shared<mpd::Document>();
  std::unique_ptr<Page> page;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> events;  // (control id, event)
  Point cursor{-1, -1};
  Rig() {
    std::string err;
    REQUIRE(mpd::parse(test_mpd(), "test.mpd", *doc, err));
    REQUIRE(doc->fully_known());
    UiServices s;
    s.cursor = [this] { return cursor; };
    s.observer = [this](Control& c, std::uint32_t ev) { events.emplace_back(c.control_id(), ev); };
    page = std::make_unique<Page>(doc, s);
  }
  void click(Control& c) {
    const Rect r = c.screen_rect();
    const Point p{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    cursor = p;
    page->mouse_move(p, 0);
    page->lbutton_down(p);
    page->lbutton_up(p);
  }
};

}  // namespace

TEST_CASE("unit.ui_events: a click fires 0x10000 with the control id", "[unit][ui]") {
  Rig rig;
  Control* ok = rig.page->find_by_id(2);
  REQUIRE(ok);
  CHECK(ok->name() == "Ok");
  CHECK(ok->screen_pos().x == 10);
  rig.click(*ok);
  REQUIRE(rig.events.size() == 1);
  CHECK(rig.events[0] == std::make_pair(2u, kEventClick));
  // the button shows Over after the click (cursor still inside)
  CHECK(static_cast<Button*>(ok)->state() == Button::kOver);
  // press inside, release outside: no click
  rig.events.clear();
  const Rect r = ok->screen_rect();
  rig.page->lbutton_down({r.left + 1, r.top + 1});
  CHECK(static_cast<Button*>(ok)->state() == Button::kPush);
  rig.page->lbutton_up({r.right + 50, r.bottom + 50});
  CHECK(rig.events.empty());
  CHECK(static_cast<Button*>(ok)->state() == Button::kNormal);
  CHECK(rig.page->capture() == nullptr);
}

TEST_CASE("unit.ui_events: a disabled button ignores clicks", "[unit][ui]") {
  Rig rig;
  auto* off = dynamic_cast<Button*>(rig.page->find_by_id(3));
  REQUIRE(off);
  CHECK(!off->enabled());
  CHECK(off->draw_state() == Button::kDisable);
  rig.click(*off);
  CHECK(rig.events.empty());
  CHECK(off->state() == Button::kDisable);
  // enabling it makes it clickable
  off->set_enabled(true);
  CHECK(off->state() == Button::kNormal);
  rig.click(*off);
  REQUIRE(rig.events.size() == 1);
  CHECK(rig.events[0].first == 3u);
}

TEST_CASE("unit.ui_events: hover and the draw-time Over state", "[unit][ui]") {
  Rig rig;
  auto* ok = dynamic_cast<Button*>(rig.page->find_by_id(2));
  const Rect r = ok->screen_rect();
  // cursor inside without any message: drawn as Over
  rig.cursor = {r.left + 2, r.top + 2};
  CHECK(ok->state() == Button::kNormal);
  CHECK(ok->draw_state() == Button::kOver);
  // a mouse move inside sets Over and captures; leaving releases
  rig.page->mouse_move(rig.cursor, 0);
  CHECK(ok->state() == Button::kOver);
  CHECK(rig.page->capture() == ok);
  rig.cursor = {500, 500};
  rig.page->mouse_move(rig.cursor, 0);
  CHECK(ok->state() == Button::kNormal);
  CHECK(rig.page->capture() == nullptr);
  CHECK(ok->draw_state() == Button::kNormal);
}

TEST_CASE("unit.ui_events: an edit box enforces its Limit", "[unit][ui]") {
  Rig rig;
  auto* edit = dynamic_cast<EditBox*>(rig.page->find_by_id(9));
  REQUIRE(edit);
  CHECK(edit->limit() == 4);
  rig.click(*edit);
  CHECK(rig.page->focus() == edit);
  for (wchar_t c : std::wstring(L"abcdef")) rig.page->char_input(c);
  CHECK(edit->text() == L"abcd");
  rig.page->char_input(8);  // backspace
  CHECK(edit->text() == L"abc");
  // Limit counts cp949 bytes: a Hangul syllable takes 2, so only one more fits... none here
  rig.page->char_input(L'\uAC00');  // 가 (2 bytes): 3 + 2 > 4
  CHECK(edit->text() == L"abc");
  rig.page->char_input(8);
  rig.page->char_input(8);
  rig.page->char_input(L'\uAC00');  // a + 가 = 3 bytes
  CHECK(edit->text() == L"a\uAC00");
  CHECK(edit->text_bytes_cp949() == 3u);
  // Enter fires the click event of the edit box
  rig.events.clear();
  rig.page->char_input(13);
  REQUIRE(rig.events.size() == 1);
  CHECK(rig.events[0] == std::make_pair(9u, kEventClick));
  // digits-only flag 0x8000000
  auto* digits = dynamic_cast<EditBox*>(rig.page->find_by_id(10));
  rig.click(*digits);
  for (wchar_t c : std::wstring(L"a1b2c3")) rig.page->char_input(c);
  CHECK(digits->text() == L"123");
}

TEST_CASE("unit.ui_events: radio buttons are exclusive", "[unit][ui]") {
  Rig rig;
  auto* r1 = dynamic_cast<RadioButton*>(rig.page->find_by_id(5));
  auto* r2 = dynamic_cast<RadioButton*>(rig.page->find_by_id(6));
  REQUIRE(r1);
  REQUIRE(r2);
  CHECK(!r1->checked());
  rig.click(*r1);
  CHECK(r1->checked());
  CHECK(r1->state() == Button::kPushOver);
  rig.click(*r2);
  CHECK(r2->checked());
  CHECK(!r1->checked());
  CHECK(r1->state() == Button::kNormal);
  CHECK(rig.events.size() == 2);
}

TEST_CASE("unit.ui_events: auto-repeat while pushed", "[unit][ui]") {
  Rig rig;
  auto* rep = dynamic_cast<Button*>(rig.page->find_by_id(4));
  const Rect r = rep->screen_rect();
  rig.cursor = {r.left + 1, r.top + 1};
  rig.page->lbutton_down(rig.cursor);
  for (int i = 0; i < 72; ++i) rig.page->update(1.0f / 60.0f);  // 1.2 s at 500 ms
  CHECK(rig.events.size() == 2);
  rig.page->lbutton_up(rig.cursor);
  CHECK(rig.events.size() == 3);  // the release inside clicks once more
}

TEST_CASE("unit.ui_root: panels found by class, children by ControlID", "[unit][ui]") {
  Rig rig;
  Panel* p = rig.page->find_panel(0x2082201);
  REQUIRE(p);
  CHECK(p->class_name() == "FlCServerFrame");
  CHECK(p->find_by_id(6)->name() == "R2");
  CHECK(rig.page->find_by_name("FlCServerFrame") == p);
  // FLCFrameRoot: hide all, show centred, hide
  Control& root = *rig.page->root();
  frame_root::hide_all(root);
  CHECK(!p->visible());
  CHECK(frame_root::show_aligned(root, 0x2082201, 0, {1024, 768}) == p);
  CHECK(p->visible());
  CHECK(p->pos().x == 512 - 150);
  CHECK(p->pos().y == 384 - 150);
  CHECK(frame_root::aligned_pos(0, 281, 194, {1024, 768}).x == 372);  // the message box
  CHECK(frame_root::aligned_pos(0, 281, 194, {1024, 768}).y == 287);
  frame_root::hide(root, 0x2082201);
  CHECK(!p->visible());
  CHECK(p->shown == 0);
  frame_root::show_at(root, 0x2082201, {7, 9});
  CHECK(p->pos().x == 7);
  // hidden panels take no input
  frame_root::hide_all(root);
  CHECK(rig.page->hit({15, 15}) == nullptr);
}
