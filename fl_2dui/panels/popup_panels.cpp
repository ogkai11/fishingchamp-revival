#include "fl_2dui/panels/popup_panels.h"

#include <format>

#include "fl_2dui/front_game.h"
#include "fl_2dui/managers/common_popups.h"
#include "fl_2dui/managers/game_in_control.h"
#include "fl_2dui/managers/managers.h"
#include "fl_2dui/ui_root.h"

namespace fc::ui {

namespace {
constexpr std::uint32_t kLevelInfo = 0x2082520, kGradeInfo = 0x2082530, kFishingOnHelp = 0x2082540;
constexpr std::uint32_t kDurability = 0x2083801;

// The panel hides itself ((this - 0x24)) and sets: the common manager
// releases the popup page on its next tick.
void close_popup(Panel& p) {
  p.set_visible(false);
  if (UiRoot* r = p.ui(); r && r->created()) r->common().popups().request_release();
}
}  // namespace

// (FlCGradeGuide_Frame) / (FlCLevelGuide_Frame), byte-identical.
bool GuidePopupPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick || src.control_id() != 1) return false;
  close_popup(*this);
  return true;
}

// radios 1..5 cached, the picture static 5 on frame 0
void FishingOnHelpPanel::on_init() {
  if (Control* pic = find_by_id(5)) pic->set_frame(0);
  if (auto* r1 = find_by_id_as<RadioButton>(1)) r1->set_checked(true);
}

// radios 1..4 -> the picture's frame 0..3; 6 closes.
bool FishingOnHelpPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  const std::uint32_t id = src.control_id();
  if (id >= 1 && id <= 4) {
    if (Control* pic = find_by_id(5)) pic->set_frame(static_cast<int>(id) - 1);
    return true;
  }
  if (id == 6) {
    close_popup(*this);
    return true;
  }
  return false;
}

// edit box 1 = "%s" of the rod's ITEM name, edit box 2 = "%d" of the price.
void DurabilityPanel::on_show() {
  UiRoot* r = ui();
  FrontGame* g = r ? r->game() : nullptr;
  if (!g) return;
  const FrontRepairView v = g->repair_view();
  if (auto* e = find_by_id_as<EditBox>(1)) e->set_text_cp949(v.name_cp949);
  if (auto* e = find_by_id_as<EditBox>(2)) e->set_text_cp949(std::format("{}", v.price));
}

bool DurabilityPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  UiRoot* r = ui();
  const std::uint32_t id = src.control_id();
  if (id != 3 && id != 4) return false;
  if (id == 3) {
    if (FrontGame* g = r ? r->game() : nullptr) g->send_repair();
  }
  if (r) r->broadcast(kDurability, 1, 0, 0);
  // Both buttons then set the repair NPC's clip with sound FLApp
  // for every object with: the NPC animation is not ported (A-FIX2-06).
  return true;
}

void register_popup_panels() {
  static bool done = false;
  if (done) return;
  done = true;
  for (std::uint32_t t : {kLevelInfo, kGradeInfo}) {
    register_panel(t, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
      return std::make_unique<GuidePopupPanel>(p, n);
    });
  }
  register_panel(kFishingOnHelp, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<FishingOnHelpPanel>(p, n);
  });
  register_panel(kDurability, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<DurabilityPanel>(p, n);
  });
}

}  // namespace fc::ui
