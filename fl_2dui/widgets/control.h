// The M library controls (MStatic ... MListBox), rebuilt from the MPD control tree.
//
// The original library is statically linked into FishingChamp.exe (A5 report §1). Its
// classes use multiple inheritance (MBase2D/MRectObject/MControl interfaces); only the
// behaviour is ported here, one class per library class:
//
//   Control      MBase2D/MRectObject/MControl: name, ControlID, parent-relative position,
//                local rect, flags (bit0 visible, 0x10 disabled), children drawn after the
//                parent in file order, events bubbling to the parent.
//   Static       MStatic (+ MFrame): an image (MResource2DInfo child: one MImage, or one
//                frame of an MResource2DList) drawn at native size.
//   ProgressBar MProgressBar draw: the image cropped to pos/max in one of four
//                directions (flags & 0x300000).
//   Button       MButton: 0 Normal, 1 Disable, 2 Push, 3 Over (+ 4 PushOver for check and
//                radio), one state child drawn (draw, mouse
//                state setter, enable, auto-repeat).
//   CheckButton MCheckButton: checked byte (+200), states 2/4 while checked
//   RadioButton  MRadioButton: a checked radio unchecks its sibling radios.
//   EditBox MEditBox: draw, char input, insert (Limit in
//                cp949 bytes, digits-only flag 0x8000000), alignment.
//   ListBox      MListBox: rows x row height, MColumnText/MColumnImage columns.
//   ScrollBar MScrollBar: Start / End / Move child buttons.
//
// The one event the game reacts to is 0x10000 (click / Enter), delivered with the control
// whose ControlID the panel switches.
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "engine/assets/mpd.h"
#include "fl_2dui/ui_renderer.h"

namespace fc::ui {

class Page;
class GdiFont;
struct UiImage;

inline constexpr std::uint32_t kEventClick = 0x10000;  // event code of a click / Enter

// MBase2D flags (A5 report §4; accessors).
namespace flag {
inline constexpr std::uint32_t kVisible = 0x1;
inline constexpr std::uint32_t kEditFill = 0x2;          // MEditBox: paint the Fill colour
inline constexpr std::uint32_t kDisabled = 0x10;
inline constexpr std::uint32_t kChecked = 0x10000;       // stored on the selected radio tile
inline constexpr std::uint32_t kReadOnly = 0x20000;
inline constexpr std::uint32_t kMultiline = 0x40000;
inline constexpr std::uint32_t kPassword = 0x80000;
inline constexpr std::uint32_t kAlignRight = 0x100000;
inline constexpr std::uint32_t kAlignCenter = 0x200000;
inline constexpr std::uint32_t kAutoHScroll = 0x1000000;
inline constexpr std::uint32_t kAutoVScroll = 0x2000000;
inline constexpr std::uint32_t kDisableIme = 0x4000000;
inline constexpr std::uint32_t kDigitsOnly = 0x8000000; // accepts only '0'..'9'
}  // namespace flag

struct Point {
  int x = 0, y = 0;
};

// A control's image: one MImage, or the frames of an MResource2DList with a current index.
struct ImageRef {
  std::string name;
  std::vector<UiImage*> frames;
  int frame = 0;
  UiImage* current() const;
};

class Control {
 public:
  Control(Page& page, const assets::mpd::Node& node);
  virtual ~Control();
  Control(const Control&) = delete;
  Control& operator=(const Control&) = delete;

  // --- identity (from the file)
  std::uint32_t tag() const { return tag_; }
  const assets::mpd::ClassEntry* cls() const { return cls_; }
  assets::mpd::Lib lib() const { return lib_; }
  const std::string& class_name() const { return class_name_; }  // FlCServerFrame, MButton, ...
  const std::string& name() const { return name_; }              // instance name (UTF-8), may be empty
  std::uint32_t control_id() const { return control_id_; }
  Page& page() const { return page_; }
  Control* parent() const { return parent_; }
  const std::vector<std::unique_ptr<Control>>& children() const { return children_; }
  void add_child(std::unique_ptr<Control> c);
  // the parent's case 1: this control moves to the end of its
  // parent's child list (drawn last = on top). Deferred to Page::draw so no child loop sees the
  // list change under it; requests apply in their order.
  void raise_to_top();
  // Applies the pending raises among the children (recursively).
  void apply_raises();

  // --- geometry: position relative to the parent's origin; rect in local space
  Point pos() const { return {x_, y_}; }
  void set_pos(int x, int y) { x_ = x; y_ = y; }  // SetPos
  const Rect& local_rect() const { return rect_; }
  int width() const { return rect_.width(); }
  int height() const { return rect_.height(); }
  Point screen_pos() const;
  Rect screen_rect() const;

  // --- flags
  std::uint32_t flags() const { return flags_; }
  bool has_flag(std::uint32_t f) const { return (flags_ & f) != 0; }
  void set_flag(std::uint32_t f, bool on) { flags_ = on ? (flags_ | f) : (flags_ & ~f); }
  bool visible() const { return (flags_ & flag::kVisible) != 0; }
  void set_visible(bool on);
  // Visible itself and every ancestor.
  bool visible_on_screen() const;
  bool enabled() const { return (flags_ & flag::kDisabled) == 0; }
  virtual void set_enabled(bool on);
  std::uint32_t fill_color() const { return fill_; }
  std::uint32_t line_color() const { return line_; }

  ImageRef& image() { return image_; }
  const ImageRef& image() const { return image_; }
  // MResource2DInfo frame index (info SetFrame).
  void set_frame(int index);
  int frame() const { return image_.frame; }

  // --- lookup (the game finds children by ControlID; names are optional)
  Control* find_by_id(std::uint32_t id);               // depth-first, first match
  Control* find_by_name(std::string_view name);        // instance or class name
  Control* find_by_tag(std::uint32_t tag);
  template <class T>
  T* find_by_id_as(std::uint32_t id) { return dynamic_cast<T*>(find_by_id(id)); }

  // --- behaviour
  virtual void draw(UiRenderer& r, int ox, int oy);
  virtual void update(float dt);
  // Input (window-message style). `pt` is in screen pixels. Return true when handled.
  virtual bool interactive() const { return false; }  // receives mouse input itself
  // FIX3: an interactive control whose interactive children are hit first (a panel that takes
  // the presses on its plain-image cells itself, fish_viewer_panels.h).
  virtual bool hit_children_first() const { return false; }
  virtual void on_mouse_move(Point pt, int buttons);
  virtual void on_lbutton_down(Point pt);
  virtual void on_lbutton_up(Point pt);
  virtual void on_lbutton_dblclk(Point pt) { on_lbutton_down(pt); }
  virtual void on_rbutton_down(Point) {}
  virtual void on_char(wchar_t) {}
  virtual void on_key_down(int vk) { (void)vk; }
  virtual void on_focus(bool) {}
  // A descendant fired an event (the panel handler). Default: pass up.
  virtual void on_child_event(Control& src, std::uint32_t event);
  // Fires an event from this control.
  void fire(std::uint32_t event);

 protected:
  void draw_children(UiRenderer& r, int sx, int sy);
  void draw_image(UiRenderer& r, int sx, int sy);

  Page& page_;
  Control* parent_ = nullptr;
  std::vector<std::unique_ptr<Control>> children_;
  std::uint64_t raise_seq_ = 0;  // > 0: a raise_to_top() request waiting (its order)
  bool raise_below_ = false;     // a child (or deeper) has a request
  std::uint32_t tag_ = 0;
  const assets::mpd::ClassEntry* cls_ = nullptr;
  assets::mpd::Lib lib_ = assets::mpd::Lib::MStatic;
  std::string class_name_;
  std::string name_;
  std::uint32_t control_id_ = 0;
  int x_ = 0, y_ = 0;
  Rect rect_;
  std::uint32_t flags_ = flag::kVisible;
  std::uint32_t fill_ = 0, line_ = 0;
  ImageRef image_;
};

// MStatic / MFrame.
class Static : public Control {
 public:
  using Control::Control;
};

class ProgressBar : public Static {
 public:
  ProgressBar(Page& page, const assets::mpd::Node& node);
  void set_range_max(std::uint32_t max) { max_ = max; }
  void set_value(std::uint32_t v) { value_ = v; }
  std::uint32_t value() const { return value_; }
  std::uint32_t range_max() const { return max_; }
  void draw(UiRenderer& r, int ox, int oy) override;

 private:
  std::uint32_t value_ = 0;
  std::uint32_t max_ = 100;  // (ASSUMPTION A-U1-05: default 100, the value saved in the files)
};

class Button : public Control {
 public:
  enum State : int { kNormal = 0, kDisable = 1, kPush = 2, kOver = 3, kPushOver = 4 };
  Button(Page& page, const assets::mpd::Node& node);
  bool interactive() const override { return true; }
  int state() const { return state_; }
  bool pressed() const { return pressed_; }  // bit0 (L9: the scrollbar thumb drag)
  // disabled -> Disable, else the requested state.
  void set_state(int s);
  void set_enabled(bool on) override;
  // The state child that draws now (hover is resolved at draw time like).
  int draw_state() const;
  Control* state_child(int state) const;
  // Finds the state statics among the children (by name, after the binder built them).
  void bind_states();
  void draw(UiRenderer& r, int ox, int oy) override;
  void update(float dt) override;
  void on_mouse_move(Point pt, int buttons) override;
  void on_lbutton_down(Point pt) override;
  void on_lbutton_up(Point pt) override;

 protected:
  bool inside(Point pt) const { return screen_rect().contains(pt.x, pt.y); }
  virtual void clicked();  // fires kEventClick (check/radio toggle first)

  int state_ = kNormal;         // (state object)
  bool pressed_ = false;        // bit0
  std::uint32_t repeat_ms_ = 0; // auto-repeat delay (0x02020030)
  float repeat_acc_ms_ = 0;
  std::array<Control*, 5> states_{};
};

class CheckButton : public Button {
 public:
  CheckButton(Page& page, const assets::mpd::Node& node) : Button(page, node) {}
  bool checked() const { return checked_; }
  // checked -> state 2, else 0.
  virtual void set_checked(bool on);
  void set_enabled(bool on) override;
  void on_mouse_move(Point pt, int buttons) override;
  void on_lbutton_down(Point pt) override;
  void on_lbutton_up(Point pt) override;

 protected:
  void clicked() override;
  bool checked_ = false;  // +200 (starts unchecked whatever flag 0x10000 says: ASSUMPTION A-U1-01)
};

class RadioButton : public CheckButton {
 public:
  using CheckButton::CheckButton;
  void set_checked(bool on) override;

 protected:
  void clicked() override;
};

class EditBox : public Control {
 public:
  EditBox(Page& page, const assets::mpd::Node& node);
  bool interactive() const override { return true; }
  // Text as UTF-16; cp949/UTF-8 helpers convert.
  const std::wstring& text() const { return text_; }
  void set_text(std::wstring t);       // SetText (no limit check)
  void set_text_cp949(std::string_view s);
  std::string text_utf8() const;
  std::size_t text_bytes_cp949() const;  // the length Limit counts
  std::uint32_t limit() const { return limit_; }
  std::uint32_t text_color() const { return text_color_; }
  void set_text_color(std::uint32_t c) { text_color_ = c; }
  int caret() const { return caret_; }
  void set_caret(int c) { caret_ = c; }  // L4c: a box written by a panel shows its start
  bool focused() const;
  // Inserts typed text at the caret (rules). Returns the number of characters taken.
  std::size_t insert(std::wstring_view s);
  void draw(UiRenderer& r, int ox, int oy) override;
  void on_lbutton_down(Point pt) override;
  void on_char(wchar_t c) override;
  void on_key_down(int vk) override;
  GdiFont* font() const;
  // The laid-out lines (after wrapping) and their x offsets, for tests.
  std::vector<std::pair<int, std::wstring>> layout();

 private:
  std::wstring text_;
  std::uint32_t text_color_ = 0xFF000000;
  std::uint32_t caret_color_ = 0xFF000000;
  std::uint32_t limit_ = 0;
  std::string font_name_;
  int caret_ = 0;
};

class ListBox : public Control {
 public:
  struct Column {
    std::uint32_t res_class = 0;  // 0x01010300 font (text column) or an image class
    std::string resource;         // font or image name
    int x = 0, width = 0, format = 0, extra = 0;  // MColumnInfo fields [x, width, format, u] (format/u: guesses)
    bool text = true;
  };
  ListBox(Page& page, const assets::mpd::Node& node);
  bool interactive() const override { return true; }
  int row_count() const { return rows_; }
  int row_height() const { return row_h_; }
  const std::vector<Column>& columns() const { return columns_; }
  // Rows of cells (text for text columns, an image name for image columns).
  void clear() { items_.clear(); selected_ = -1; top_ = 0; }
  void add_row(std::vector<std::wstring> cells) { items_.push_back(std::move(cells)); }
  std::size_t size() const { return items_.size(); }
  int selected() const { return selected_; }
  void set_selected(int i) { selected_ = i; }
  int top() const { return top_; }
  void set_top(int t) { top_ = t; }
  std::uint32_t text_color = 0xFF000000;
  void draw(UiRenderer& r, int ox, int oy) override;
  void on_lbutton_down(Point pt) override;

 private:
  int rows_ = 0, row_h_ = 0;
  std::string select_image_;  // MPD 0x2070030 ("... push" / "... choose"): the selected row's back image
  std::vector<Column> columns_;
  std::vector<std::vector<std::wstring>> items_;
  int selected_ = -1, top_ = 0;
};

class ScrollBar : public Control {
 public:
  using Control::Control;
  // `value` 0..range (the arrows step it; G5UI's bag reads it). `range` is the largest value.
  int value = 0, range = 0;
  void on_child_event(Control& src, std::uint32_t event) override;

  // L9: the original's value interface (scrollbar) for panels that use
  // it (the options sliders). Setting the count turns on the thumb behaviour below; other
  // scrollbars keep the arrow-only behaviour (their thumbs stay where the file put them).
  //   SetCount(n): n >= 1 positions; the value is clamped to n - 1
  //   SetPos(v): v clamped to count - 1; the thumb moves to
  //         (track * v / (count - 1)) clamped to track - 1, track = bar length - thumb length
  //   GetPos, GetCount
  // and the mouse: a press on the bar outside the thumb pages (2) towards
  // the cursor; a press on the thumb starts a drag, moves it with the cursor while
  // the cursor stays within 50 px of the bar (value = offset * count / (track - 1), clamped),
  // firing the click event on every value change.
  void set_count(int n);
  void set_pos(int v);
  int pos() const { return value; }
  int count() const { return range + 1; }
  bool tracking() const { return tracking_; }
  bool interactive() const override { return tracking_; }
  void on_lbutton_down(Point pt) override;
  void update(float dt) override;
  Button* thumb() const;
  bool vertical() const { return has_flag(flag::kChecked); }  // flag 0x10000

 private:
  void place_thumb();
  bool tracking_ = false;
  bool dragging_ = false;
  Point drag_start_{};
  Point thumb_start_{};
  int page_step_ = 2;
};

}  // namespace fc::ui
