#include "fl_main/ui_hooks.h"

#include "engine/core/text.h"
#include "engine/platform/dik.h"

namespace fc {

std::optional<bool> UiScenarioProbe::control_visible(std::string_view control) {
  ui::Control* c = ui_.find_control(control);
  if (!c) return std::nullopt;
  return c->visible_on_screen();
}

std::optional<bool> UiScenarioProbe::control_enabled(std::string_view control) {
  ui::Control* c = ui_.find_control(control);
  if (!c) return std::nullopt;
  return c->enabled();
}

std::optional<scenario::Point> UiScenarioProbe::control_center(std::string_view control) {
  ui::Control* c = ui_.find_control(control);
  if (!c) return std::nullopt;
  const ui::Rect r = c->screen_rect();
  return scenario::Point{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
}

bool UiScenarioProbe::show_screen(std::string_view screen, std::string& error) {
  return ui_.show_screen(screen, error);
}

bool UiScenarioProbe::broadcast(std::uint32_t msg, int a, int b, int c, std::string&) {
  ui_.broadcast(msg, a, b, c);
  return true;
}

UiKey ui_key_for(platform::Dik key) {
  namespace d = platform::dik;
  switch (key) {
    case d::BACK: return {0, 8};
    case d::TAB: return {0, 9};
    case d::RETURN:
    case d::NUMPADENTER: return {0, 13};
    case d::ESCAPE: return {0x1B, 0};
    case d::LEFT: return {0x25, 0};
    case d::UP: return {0x26, 0};
    case d::RIGHT: return {0x27, 0};
    case d::DOWN: return {0x28, 0};
    case d::HOME: return {0x24, 0};
    case d::END: return {0x23, 0};
    case d::DELETE_: return {0x2E, 0};
    default: return {};
  }
}

void MouseMessages::feed(ui::UiRoot* ui, platform::Input& input, const ProcMouse& proc) {
  const int x = input.cursor_x(), y = input.cursor_y();
  const bool left = input.mouse().live_button(platform::MouseButton::Left);
  const bool right = input.mouse().live_button(platform::MouseButton::Right);
  const int buttons = (left ? 1 : 0) | (right ? 2 : 0);
  const bool have_ui = ui && ui->created();
  if (x != x_ || y != y_) {  // WM_MOUSEMOVE: the proc first, then
    x_ = x;
    y_ = y;
    if (proc) proc(1, x, y, 0);
    if (have_ui) {
      ui->set_cursor({x, y});
      ui->input(ui::UiInput{ui::UiInput::Kind::MouseMove, {x, y}, buttons});
    }
  }
  if (left != left_) {  // WM_LBUTTONDOWN / UP: else proc 3 / 4
    left_ = left;
    const bool used =
        have_ui && ui->input(ui::UiInput{left ? ui::UiInput::Kind::LButtonDown : ui::UiInput::Kind::LButtonUp, {x, y}, buttons});
    if (!used && proc) proc(left ? 3 : 4, x, y, 0);
  }
  if (right != right_) {  // WM_RBUTTONDOWN / UP: else proc 6 / 7
    right_ = right;
    const bool used = have_ui && right && ui->input(ui::UiInput{ui::UiInput::Kind::RButtonDown, {x, y}, buttons});
    if (!used && proc) proc(right ? 6 : 7, x, y, 0);
  }
  if (const int dz = input.mouse().dz(); dz != 0 && proc) proc(2, x, y, dz);  // WM_MOUSEWHEEL
}

void feed_ui_input(ui::UiRoot& ui, platform::Input& input, const std::vector<platform::Dik>& keys,
                   const std::string& typed_utf8, bool with_mouse) {
  if (with_mouse) {
    ui.feed_frame_input({input.cursor_x(), input.cursor_y()}, input.mouse().live_button(platform::MouseButton::Left),
                        input.mouse().live_button(platform::MouseButton::Right));
  }
  for (platform::Dik k : keys) {
    const UiKey u = ui_key_for(k);
    if (u.vk) {
      ui::UiInput in;
      in.kind = ui::UiInput::Kind::KeyDown;
      in.vk = u.vk;
      in.pt = ui.cursor();
      ui.input(in);
    }
    if (u.ch) {
      ui::UiInput in;
      in.kind = ui::UiInput::Kind::Char;
      in.ch = u.ch;
      ui.input(in);
    }
  }
  if (!typed_utf8.empty()) {
    for (wchar_t c : text::utf8_to_wide(typed_utf8)) {
      ui::UiInput in;
      in.kind = ui::UiInput::Kind::Char;
      in.ch = c;
      ui.input(in);
    }
  }
}

}  // namespace fc
