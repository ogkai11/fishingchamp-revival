// The glue between FLApp/scenarios and the UI toolkit (fl_2dui::UiRoot):
//   UiBusAdapter FLApp's UiBus (exit prompts, disconnect box) -> FL2DUI::Broadcast
//   UiScenarioProbe scenario::UiProbe: `ui click`, `ui show`, `ui msg`, `expect ui`
//   feed_ui_input  window-level input of one frame -> the UI's message-style input
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "engine/platform/input.h"
#include "fl_2dui/ui_root.h"
#include "fl_main/app_hooks.h"
#include "fl_main/scenario_probes.h"

namespace fc {

class UiBusAdapter final : public UiBus {
 public:
  explicit UiBusAdapter(ui::UiRoot& ui) : ui_(ui) {}
  void broadcast(std::uint32_t msg, int a, int b, int c) override { ui_.broadcast(msg, a, b, c); }

 private:
  ui::UiRoot& ui_;
};

class UiScenarioProbe final : public scenario::UiProbe {
 public:
  explicit UiScenarioProbe(ui::UiRoot& ui) : ui_(ui) {}
  std::optional<bool> control_visible(std::string_view control) override;
  std::optional<bool> control_enabled(std::string_view control) override;
  std::optional<scenario::Point> control_center(std::string_view control) override;
  bool show_screen(std::string_view screen, std::string& error) override;
  bool broadcast(std::uint32_t msg, int a, int b, int c, std::string& error) override;

 private:
  ui::UiRoot& ui_;
};

// Windows virtual key (or a control character for WM_CHAR) of a DirectInput key, for the edit
// boxes and the managers' key handling. vk = 0 when the key means nothing to the UI.
struct UiKey {
  int vk = 0;
  wchar_t ch = 0;
};
UiKey ui_key_for(platform::Dik key);

// One frame of input for the UI: cursor + button edges, the key-down messages, typed text.
// `with_mouse` false: the mouse part is fed by MouseMessages (G3) instead.
void feed_ui_input(ui::UiRoot& ui, platform::Input& input, const std::vector<platform::Dik>& keys,
                   const std::string& typed_utf8, bool with_mouse = true);

// G3: the mouse branch of the window procedure. A move goes to the current proc
// first (message 1) and then to the UI; a button goes to the UI, and only
// when the UI did not take it to the proc (3 left down, 4 left up, 6 right down, 7 right up); the
// wheel goes to the proc (2, z = delta). `ui` may be null (no UI: everything goes to the proc).
// Replaces UiRoot::feed_frame_input for the frames it runs.
class MouseMessages {
 public:
  using ProcMouse = std::function<void(int type, int x, int y, int z)>;
  void feed(ui::UiRoot* ui, platform::Input& input, const ProcMouse& proc);

 private:
  int x_ = -1, y_ = -1;
  bool left_ = false, right_ = false;
};

}  // namespace fc
