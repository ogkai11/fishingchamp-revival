// Small common panels whose buttons had no handler (FIX2 sweep, docs/assumptions.md A-FIX2-xx):
//
//   FlCGradeGuide_Frame 0x2082520 / FlCLevelGuide_Frame 0x2082530  (LEVEL_GRADE_INFO.mpd popup)
//       handlers: button 1 (X) hides the frame and sets, which
//       makes the common manager release the popup page on its next tick.
//   FlCFishingOnHelp 0x2082540  (FishingOn_Help.mpd popup, the HUD "?" button)
//       OnInit: radio 1 on, picture (static 5) frame 0; handler: radios 1..4 ->
//       picture frame 0..3, button 6 hides it.
//   FlCDurability 0x2083801  (common.mpd, opened by the repair NPC)
//       OnInit (edit boxes 1, 2; buttons 3, 4), OnShow: the rod's name (slot 8,
//       "%s") and the repair price ("%d" of (max - durability) * price * 0.01 / max, ITEM
//       1 when negative); handler: 3 OK -> RepaireItemReq + hide,
//       4 Cancel -> hide (both also turn the repair NPC to clip 7, not ported: A-FIX2-06).
#pragma once

#include <cstdint>

#include "fl_2dui/panels/panel.h"

namespace fc::ui {

class GuidePopupPanel final : public Panel {
 public:
  GuidePopupPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  bool handle(Control& src, std::uint32_t event) override;
};

class FishingOnHelpPanel final : public Panel {
 public:
  FishingOnHelpPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_init() override;
  bool handle(Control& src, std::uint32_t event) override;
};

// FLCFishAlbumFrame 0x2083502 (the album): L11, fl_2dui/panels/album_panels.h.

class DurabilityPanel final : public Panel {
 public:
  DurabilityPanel(Page& page, const assets::mpd::Node& node) : Panel(page, node) {}
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
};

void register_popup_panels();

}  // namespace fc::ui
