// Panels (FLCFrameCommon, class info) and the page-root operations
// (FLCFrameRoot).
//
// Every game frame class (FlC*/FLC* with an MFrame base, 169 of them) derives from
// FLCFrameCommon. Its virtuals
//   OnInit called once after the page loads (loop): caches children by
//                  ControlID (msg box)
//   Hide: SetVisible(0)
//   OnShow called by the root's show functions (reset, msg box)
//   Tick per frame (msg box auto-close)
// plus the event handler (control*, event) that switches on the ControlID.
//
// FLCFrameRoot is the page's root MFrame:
//   ShowAligned(class, align): visible, OnShow, and on the first show a
//                  position from the alignment (0 = centred on the screen ...)
//   ShowAt(class, pos): visible, OnShow, position on the first show
//   HideAll: every FLCFrameCommon child invisible
//   Hide(class): invisible, "shown" flag (+200) cleared
//   InitAll: OnInit of every FLCFrameCommon child
#pragma once

#include <cstdint>
#include <functional>
#include <memory>

#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/widgets/control.h"

namespace fc::ui {

class UiRoot;

class Panel : public Static {
 public:
  Panel(Page& page, const assets::mpd::Node& node) : Static(page, node) {}

  virtual void on_init() {}
  virtual void hide() { set_visible(false); }
  virtual void on_show() {}
  virtual void tick(float dt) { (void)dt; }
  // The panel's event handler; true = handled (stops the bubbling).
  virtual bool handle(Control& src, std::uint32_t event) {
    (void)src;
    (void)event;
    return false;
  }

  void on_child_event(Control& src, std::uint32_t event) override;
  void update(float dt) override;

  int shown = 0;  // +200: set when the root positioned the panel, cleared by Hide(class)
  UiRoot* ui() const { return page_.ui_root(); }
};

namespace frame_root {
void hide_all(Control& root);
void init_all(Control& root);
// FLCFrameRoot: the direct child panel of that class.
Panel* find(Control& root, std::uint32_t tag);
Panel* show_at(Control& root, std::uint32_t tag, Point pos);
// `screen` = the screen size the alignment uses.
Panel* show_aligned(Control& root, std::uint32_t tag, int align, Point screen);
Panel* hide(Control& root, std::uint32_t tag);
// Position of a w x h panel for an alignment code (relative to the screen).
Point aligned_pos(int align, int w, int h, Point screen);
}  // namespace frame_root

// Registers the panel classes U1 ports (message boxes, system menus, character-create
// panels). Called once by UiRoot::create.
void register_builtin_panels();

}  // namespace fc::ui
