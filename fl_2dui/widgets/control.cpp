// Control, Static, ProgressBar, ScrollBar (see control.h for the addresses).
#include "fl_2dui/widgets/control.h"

#include <algorithm>
#include <cmath>

#include "fl_2dui/mpd_binder.h"

namespace fc::ui {

namespace mpd = assets::mpd;

UiImage* ImageRef::current() const {
  if (frames.empty()) return nullptr;
  const int i = std::clamp(frame, 0, static_cast<int>(frames.size()) - 1);
  return frames[static_cast<std::size_t>(i)];
}

Control::Control(Page& page, const mpd::Node& node) : page_(page) {
  tag_ = node.tag;
  cls_ = node.cls;
  lib_ = node.lib;
  class_name_ = node.class_name;
  const mpd::Props& p = node.props;
  name_ = p.name.value_or("");
  control_id_ = p.control_id.value_or(0);
  if (p.pos) {
    x_ = (*p.pos)[0];
    y_ = (*p.pos)[1];
  }
  if (p.rect) rect_ = Rect{(*p.rect)[0], (*p.rect)[1], (*p.rect)[2], (*p.rect)[3]};
  flags_ = p.flags.value_or(flag::kVisible);
  fill_ = p.fill_color.value_or(0);
  line_ = p.line_color.value_or(0);
  if (const mpd::Ref* ref = node.image_ref()) image_ = page.make_image_ref(*ref);
}

Control::~Control() { page_.forget(this); }

void Control::add_child(std::unique_ptr<Control> c) {
  c->parent_ = this;
  children_.push_back(std::move(c));
}

void Control::raise_to_top() {
  static std::uint64_t seq = 0;
  raise_seq_ = ++seq;
  for (Control* p = parent_; p; p = p->parent_) p->raise_below_ = true;
}

void Control::apply_raises() {
  if (!raise_below_) return;
  raise_below_ = false;
  std::vector<std::unique_ptr<Control>> raised;
  for (auto& c : children_) {
    if (c->raise_seq_ != 0) raised.push_back(std::move(c));
  }
  if (!raised.empty()) {
    std::erase(children_, nullptr);
    std::stable_sort(raised.begin(), raised.end(), [](const auto& a, const auto& b) { return a->raise_seq_ < b->raise_seq_; });
    for (auto& c : raised) {
      c->raise_seq_ = 0;
      children_.push_back(std::move(c));
    }
  }
  for (auto& c : children_) c->apply_raises();
}

Point Control::screen_pos() const {
  Point p{x_, y_};
  for (const Control* c = parent_; c; c = c->parent_) {
    p.x += c->x_;
    p.y += c->y_;
  }
  return p;
}

Rect Control::screen_rect() const {
  const Point p = screen_pos();
  return Rect{p.x + rect_.left, p.y + rect_.top, p.x + rect_.right, p.y + rect_.bottom};
}

void Control::set_visible(bool on) {
  if (on) flags_ |= flag::kVisible;
  else flags_ &= ~flag::kVisible;
  if (!on) {
    // a hidden control loses capture and focus (the window-system rule MRender follows)
    for (Control* c = page_.capture(); c; c = c->parent_) {
      if (c == this) {
        page_.set_capture(nullptr);
        break;
      }
    }
    for (Control* c = page_.focus(); c; c = c->parent_) {
      if (c == this) {
        page_.set_focus(nullptr);
        break;
      }
    }
  }
}

bool Control::visible_on_screen() const {
  for (const Control* c = this; c; c = c->parent_) {
    if (!c->visible()) return false;
  }
  return page_.shown;
}

void Control::set_enabled(bool on) {
  if (on) flags_ &= ~flag::kDisabled;
  else flags_ |= flag::kDisabled;
}

void Control::set_frame(int index) { image_.frame = index; }

Control* Control::find_by_id(std::uint32_t id) {
  for (auto& c : children_) {
    if (c->control_id_ == id) return c.get();
    if (Control* r = c->find_by_id(id)) return r;
  }
  return nullptr;
}

Control* Control::find_by_name(std::string_view name) {
  if (name_ == name || class_name_ == name) return this;
  for (auto& c : children_) {
    if (Control* r = c->find_by_name(name)) return r;
  }
  return nullptr;
}

Control* Control::find_by_tag(std::uint32_t tag) {
  if (tag_ == tag) return this;
  for (auto& c : children_) {
    if (Control* r = c->find_by_tag(tag)) return r;
  }
  return nullptr;
}

void Control::draw_image(UiRenderer& r, int sx, int sy) {
  UiImage* img = image_.current();
  if (!img || !page_.ensure_texture(*img)) return;
  r.draw(img->texture, sx, sy);
}

void Control::draw_children(UiRenderer& r, int sx, int sy) {
  for (auto& c : children_) c->draw(r, sx, sy);
}

// MControl draw (base): own image at native size, then the children in file order.
void Control::draw(UiRenderer& r, int ox, int oy) {
  if (!visible()) return;
  const int sx = ox + x_, sy = oy + y_;
  draw_image(r, sx, sy);
  draw_children(r, sx, sy);
}

void Control::update(float dt) {
  for (auto& c : children_) c->update(dt);
}

void Control::on_mouse_move(Point, int) {}
void Control::on_lbutton_down(Point) {}
void Control::on_lbutton_up(Point) {}

void Control::on_child_event(Control& src, std::uint32_t event) {
  if (parent_) parent_->on_child_event(src, event);
  else page_.on_unhandled_event(src, event);
}

void Control::fire(std::uint32_t event) {
  page_.notify(*this, event);
  if (parent_) parent_->on_child_event(*this, event);
  else page_.on_unhandled_event(*this, event);
}

// ---------------------------------------------------------------- MProgressBar

ProgressBar::ProgressBar(Page& page, const mpd::Node& node) : Static(page, node) {
  value_ = node.props.progress_value.value_or(0);
}

// only when value <= max and max != 0; the image is cropped to value/max of its
// size (ftol truncation) from the side the direction flags (0x300000) name.
void ProgressBar::draw(UiRenderer& r, int ox, int oy) {
  if (!visible()) return;
  const int sx = ox + x_, sy = oy + y_;
  if (value_ <= max_ && max_ != 0) {
    if (UiImage* img = image_.current(); img && page_.ensure_texture(*img)) {
      const float f = static_cast<float>(value_) / static_cast<float>(max_);
      const int w = img->width, h = img->height;
      Rect src{0, 0, w, h};
      switch (flags_ & 0x300000) {
        case 0x000000: src.right = static_cast<int>(static_cast<float>(w) * f); break;          // left -> right
        case 0x100000: src.left = w - static_cast<int>(static_cast<float>(w) * f); break;       // right -> left
        case 0x200000: src.bottom = static_cast<int>(static_cast<float>(h) * f); break;         // top -> bottom
        default: src.top = h - static_cast<int>(static_cast<float>(h) * f); break;              // bottom -> top
      }
      if (!src.empty()) r.draw(img->texture, sx + src.left, sy + src.top, 0xFFFFFFFF, &src);
    }
  }
  draw_children(r, sx, sy);
}

// ---------------------------------------------------------------- MScrollBar

// MScrollBar: child buttons Start / End / Move. Only the arrow behaviour is needed
// so far: Start/End step the value and the bar fires the click event.
void ScrollBar::on_child_event(Control& src, std::uint32_t event) {
  if (event == kEventClick && src.parent() == this) {
    // Start -> SetPos(pos - 1) unless 0, End -> SetPos(pos + 1); then the click.
    if (src.name() == "Start") {
      if (tracking_) {
        if (value != 0) set_pos(value - 1);
      } else {
        value = std::max(0, value - 1);
      }
    } else if (src.name() == "End") {
      if (tracking_) set_pos(value + 1);
      else value = std::min(range, value + 1);
    }
    fire(kEventClick);
    return;
  }
  Control::on_child_event(src, event);
}

Button* ScrollBar::thumb() const {
  for (const auto& c : children_) {
    if (c->name() == "Move") return dynamic_cast<Button*>(c.get());
  }
  return nullptr;
}

void ScrollBar::set_count(int n) {
  tracking_ = true;
  if (n < 1) n = 1;
  range = n - 1;
  if (n <= value) set_pos(n - 1);
}

void ScrollBar::set_pos(int v) {
  tracking_ = true;
  value = std::clamp(v, 0, range);
  place_thumb();
}

void ScrollBar::place_thumb() {
  Button* t = thumb();
  if (!t) return;
  const bool vert = vertical();
  const int track = vert ? height() - t->height() : width() - t->width();
  const int n = count();
  int off = n < 2 ? track * value : track * value / (n - 1);
  off = std::clamp(off, 0, std::max(0, track - 1));
  const Point p = t->pos();
  if (vert) t->set_pos(p.x, rect_.top + off);
  else t->set_pos(rect_.left + off, p.y);
}

// a press on the bar itself (not on an arrow or the thumb) pages towards it.
void ScrollBar::on_lbutton_down(Point pt) {
  Button* t = thumb();
  if (!tracking_ || !t || !enabled()) return;
  const Rect tr = t->screen_rect();
  const int c = vertical() ? pt.y : pt.x;
  const int lo = vertical() ? tr.top : tr.left;
  const int hi = vertical() ? tr.bottom : tr.right;
  if (c < lo) {
    set_pos(value - page_step_);
    fire(kEventClick);
  } else if (hi <= c) {
    set_pos(value + page_step_);
    fire(kEventClick);
  }
}

// (mouse move with the left button on the captured thumb), run once per frame
// from the page cursor; thumb branch records the start (cursor, thumb).
void ScrollBar::update(float dt) {
  Button* t = tracking_ ? thumb() : nullptr;
  if (t && t->pressed() && page_.capture() == t && enabled()) {
    const Point cur = page_.cursor();
    if (!dragging_) {
      dragging_ = true;
      drag_start_ = cur;
      thumb_start_ = t->pos();
    } else {
      const bool vert = vertical();
      Rect zone = screen_rect();
      zone.left -= 50;
      zone.top -= 50;
      zone.right += 50;
      zone.bottom += 50;
      if (zone.contains(cur.x, cur.y)) {
        const int track = vert ? height() - t->height() : width() - t->width();
        if (track > 0) {
          int off = vert ? (thumb_start_.y - rect_.top) + (cur.y - drag_start_.y)
                         : (thumb_start_.x - rect_.left) + (cur.x - drag_start_.x);
          off = std::clamp(off, 0, track - 1);
          int v = track > 1 ? static_cast<int>(static_cast<long long>(off) * count() / (track - 1)) : 0;
          v = std::min(v, range);
          if (v != value) {
            value = v;
            fire(kEventClick);
          }
          if (vert) t->set_pos(thumb_start_.x, rect_.top + off);
          else t->set_pos(rect_.left + off, thumb_start_.y);
        }
      } else if (t->has_flag(0x40000)) {
        t->set_pos(thumb_start_.x, thumb_start_.y);  // flag 0x40000: back to where the drag began
      }
    }
  } else {
    dragging_ = false;
  }
  Control::update(dt);
}

}  // namespace fc::ui
