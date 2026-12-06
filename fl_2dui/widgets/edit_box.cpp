// MEditBox and MListBox (addresses in control.h).
#include <algorithm>

#include "engine/core/text.h"
#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/text_renderer.h"
#include "fl_2dui/widgets/control.h"

namespace fc::ui {

namespace mpd = assets::mpd;

namespace {
// Windows virtual-key codes used by the edit box's WM_KEYDOWN handling.
constexpr int kVkLeft = 0x25, kVkRight = 0x27, kVkHome = 0x24, kVkEnd = 0x23, kVkDelete = 0x2E;

std::size_t cp949_len(std::wstring_view w) {
  if (w.empty()) return 0;
  return text::utf8_to_cp949(text::wide_to_utf8(w)).size();
}
}  // namespace

EditBox::EditBox(Page& page, const mpd::Node& node) : Control(page, node) {
  const mpd::Props& p = node.props;
  text_ = cp949_to_wide(p.text_cp949);
  text_color_ = p.text_color.value_or(0xFF000000);
  caret_color_ = p.caret_color.value_or(0xFF000000);
  limit_ = p.limit.value_or(0);
  if (p.font) font_name_ = p.font->name;
  else if (p.font_name) font_name_ = *p.font_name;
  caret_ = static_cast<int>(text_.size());
}

GdiFont* EditBox::font() const {
  GdiFont* f = font_name_.empty() ? nullptr : page_.font(font_name_);
  return f ? f : page_.default_font();
}

void EditBox::set_text(std::wstring t) {
  text_ = std::move(t);
  caret_ = static_cast<int>(text_.size());
}

void EditBox::set_text_cp949(std::string_view s) { set_text(cp949_to_wide(s)); }

std::string EditBox::text_utf8() const { return text::wide_to_utf8(text_); }

std::size_t EditBox::text_bytes_cp949() const { return cp949_len(text_); }

bool EditBox::focused() const { return page_.focus() == this; }

// insert: digits-only flag accepts '0'..'9'; the Limit counts cp949 bytes and a
// character that does not fit entirely is dropped (never splits a double-byte
// character); a single-line box without AutoHScroll takes only what fits its width, a
// multi-line box without AutoVScroll only what fits its height.
std::size_t EditBox::insert(std::wstring_view s) {
  if (has_flag(flag::kReadOnly)) return 0;
  GdiFont* f = font();
  std::size_t taken = 0;
  for (wchar_t c : s) {
    if (has_flag(flag::kDigitsOnly) && !(c >= L'0' && c <= L'9')) continue;
    const std::wstring one(1, c);
    if (limit_ > 0 && text_bytes_cp949() + cp949_len(one) > limit_) break;
    std::wstring next = text_;
    next.insert(static_cast<std::size_t>(caret_), one);
    if (f) {
      if (!has_flag(flag::kMultiline)) {
        if (!has_flag(flag::kAutoHScroll) && f->width(next) > width()) break;
      } else if (!has_flag(flag::kAutoVScroll)) {
        const auto lines = wrap_text(*f, next, width());
        if (static_cast<int>(lines.size()) * f->line_height() > height()) break;
      }
    }
    text_ = std::move(next);
    ++caret_;
    ++taken;
  }
  return taken;
}

// (WM_CHAR): read-only boxes ignore input; 8 = backspace; 9/27 ignored; 13 =
// newline in a multi-line box, and fires the click event (0x10000) in every box; other
// characters go through the optional MASCIIFilter, then insert.
void EditBox::on_char(wchar_t c) {
  if (has_flag(flag::kReadOnly)) return;
  switch (c) {
    case 8:
      if (caret_ > 0) {
        text_.erase(static_cast<std::size_t>(caret_ - 1), 1);
        --caret_;
      }
      return;
    case 9:
    case 0x1b:
      return;
    case 10:
      if (has_flag(flag::kMultiline)) insert(L"\n");
      return;
    case 13:
      if (has_flag(flag::kMultiline)) insert(L"\n");
      fire(kEventClick);
      return;
    default:
      if (c < 0x20) return;
      insert(std::wstring_view(&c, 1));
      return;
  }
}

void EditBox::on_key_down(int vk) {
  if (has_flag(flag::kReadOnly)) return;
  const int n = static_cast<int>(text_.size());
  switch (vk) {
    case kVkLeft: caret_ = std::max(0, caret_ - 1); break;
    case kVkRight: caret_ = std::min(n, caret_ + 1); break;
    case kVkHome: caret_ = 0; break;
    case kVkEnd: caret_ = n; break;
    case kVkDelete:
      if (caret_ < n) text_.erase(static_cast<std::size_t>(caret_), 1);
      break;
    default: break;
  }
}

// Clicking a box gives it the keyboard focus, caret at the end of the text.
void EditBox::on_lbutton_down(Point) {
  if (!enabled()) return;
  page_.set_focus(this);
  caret_ = static_cast<int>(text_.size());
}

std::vector<std::pair<int, std::wstring>> EditBox::layout() {
  std::vector<std::pair<int, std::wstring>> out;
  GdiFont* f = font();
  if (!f) return out;
  std::wstring shown = text_;
  if (has_flag(flag::kPassword)) shown.assign(text_.size(), L'*');  // '*' (0x2a)
  std::vector<std::wstring> lines;
  if (has_flag(flag::kMultiline)) {
    lines = wrap_text(*f, shown, width());
  } else {
    // A single-line box keeps CR/LF in the measured line: they have a GDI advance that counts
    // for the alignment and draw no ink. Evidence (HUD): FlCGameInMyChaInfo's centred texts
    // "%s\n" / "%d/%d\n" / "%s%d\n" sit 5 px left of the same texts without the
    // LF in the original client (RE\oracle\oracle_sanctuary_enter.png).
    lines.push_back(shown);
  }
  for (auto& l : lines) {
    const int w = f->width(l);
    int x = 0;  // 0x100000 -> right (0x10), 0x200000 -> centre (8), else left
    if (has_flag(flag::kAlignRight)) x = width() - w;
    else if (has_flag(flag::kAlignCenter)) x = (width() - w) / 2;
    out.emplace_back(x, std::move(l));
  }
  return out;
}

// the Fill colour when flag 0x2 is set, then one text line per row (line
// height = the font height, MFontDx), each clipped to the box, in the text colour; the
// caret (Caret Color) when the box has the focus and is not read-only.
void EditBox::draw(UiRenderer& r, int ox, int oy) {
  if (!visible()) return;
  const int sx = ox + x_, sy = oy + y_;
  const Rect box{sx + rect_.left, sy + rect_.top, sx + rect_.right, sy + rect_.bottom};
  if (has_flag(flag::kEditFill)) r.fill(box, fill_);
  draw_image(r, sx, sy);
  GdiFont* f = font();
  if (f) {
    const auto lines = layout();
    const int lh = f->line_height();
    int scroll = 0;
    if (!has_flag(flag::kMultiline) && has_flag(flag::kAutoHScroll) && !lines.empty()) {
      const int caret_x = f->width(std::wstring_view(lines[0].second).substr(0, static_cast<std::size_t>(caret_)));
      if (caret_x > width()) scroll = width() - caret_x;
    }
    for (std::size_t i = 0; i < lines.size(); ++i) {
      f->draw(r, box.left + lines[i].first + scroll, box.top + static_cast<int>(i) * lh, lines[i].second, text_color_,
              box);
    }
    if (focused() && !has_flag(flag::kReadOnly)) {
      // caret position: on the last line for multi-line boxes (input appends), else at caret_
      int line = 0, x = 0;
      if (!lines.empty()) {
        if (has_flag(flag::kMultiline)) {
          line = static_cast<int>(lines.size()) - 1;
          x = lines.back().first + f->width(lines.back().second);
        } else {
          x = lines[0].first + scroll +
              f->width(std::wstring_view(lines[0].second).substr(0, static_cast<std::size_t>(caret_)));
        }
      }
      const Rect caret{box.left + x, box.top + line * lh, box.left + x + 1, box.top + (line + 1) * lh};
      r.fill(caret.intersect(box), caret_color_);
    }
  }
  draw_children(r, sx, sy);
}

// ---------------------------------------------------------------- MListBox

ListBox::ListBox(Page& page, const mpd::Node& node) : Control(page, node) {
  if (node.props.rows) {
    rows_ = (*node.props.rows)[0];
    row_h_ = (*node.props.rows)[1];
  }
  if (node.props.list_ref30) select_image_ = node.props.list_ref30->name;
  for (const mpd::Node& k : node.children) {
    if ((k.lib == mpd::Lib::MColumnText || k.lib == mpd::Lib::MColumnImage) && k.ref) {
      Column c;
      c.res_class = k.ref->res_class;
      c.resource = k.ref->name;
      c.text = k.lib == mpd::Lib::MColumnText;
      const auto& f = k.ref->fields;
      if (f.size() > 0) c.x = f[0];
      if (f.size() > 1) c.width = f[1];
      if (f.size() > 2) c.format = f[2];
      if (f.size() > 3) c.extra = f[3];
      columns_.push_back(std::move(c));
    }
  }
}

// Rows top..top+rows-1, one cell per column at (column x, row * row height), clipped to the
// cell. Column format (MColumnInfo field 2) read as DT_ flags: 1 centre, 2 right, 4 vertical
// centre (ASSUMPTION A-U1-06: the field's meaning is a guess, A5 report §8).
void ListBox::draw(UiRenderer& r, int ox, int oy) {
  if (!visible()) return;
  const int sx = ox + x_, sy = oy + y_;
  draw_image(r, sx, sy);
  for (int row = 0; row < rows_; ++row) {
    const int i = top_ + row;
    if (i < 0 || i >= static_cast<int>(items_.size())) break;
    // The selected row's back image (MPD 0x2070030; ASSUMPTION A-LUI-17: drawn at the row's
    // top-left, behind the cells, as the original's quest list shows it).
    if (i == selected_ && !select_image_.empty()) {
      if (UiImage* img = page_.image(select_image_); img && page_.ensure_texture(*img)) r.draw(img->texture, sx, sy + row * row_h_);
    }
    for (std::size_t c = 0; c < columns_.size() && c < items_[static_cast<std::size_t>(i)].size(); ++c) {
      const Column& col = columns_[c];
      const Rect cell{sx + col.x, sy + row * row_h_, sx + col.x + col.width, sy + (row + 1) * row_h_};
      const std::wstring& v = items_[static_cast<std::size_t>(i)][c];
      if (col.text) {
        GdiFont* f = page_.font(col.resource);
        if (!f) f = page_.default_font();
        if (!f) continue;
        const int w = f->width(v);
        int x = cell.left, y = cell.top;
        if (col.format & 2) x = cell.right - w;
        else if (col.format & 1) x = cell.left + (cell.width() - w) / 2;
        if (col.format & 4) y = cell.top + (cell.height() - f->line_height()) / 2;
        f->draw(r, x, y, v, text_color, cell);
      } else if (UiImage* img = page_.image(text::wide_to_utf8(v)); img && page_.ensure_texture(*img)) {
        r.draw_clipped(img->texture, cell.left, cell.top, Rect{0, 0, img->width, img->height}, cell, 0xFFFFFFFF);
      }
    }
  }
  draw_children(r, sx, sy);
}

// A click selects the row under the cursor and fires the click event.
void ListBox::on_lbutton_down(Point pt) {
  if (!enabled() || row_h_ <= 0) return;
  const Rect sr = screen_rect();
  const int row = (pt.y - sr.top) / row_h_;
  const int i = top_ + row;
  if (row >= 0 && row < rows_ && i < static_cast<int>(items_.size())) {
    selected_ = i;
    fire(kEventClick);
  }
}

}  // namespace fc::ui
