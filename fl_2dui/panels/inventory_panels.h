// The inventory window of GameInUI.mpd (phase G5UI): the three bag pages with their equipment
// slots, the keep-net list and the item tooltip, ported from FL_2DUI\GameInControl.
//
//   FlCInventorySlot            0x2089010  item slot frame (also 0x2089020 tackle, 0x2089060
//   FlCInven_PrepareSlot        0x2089020  consumables, 0x2089050 keep-net, 0x2089030 /
//   FlCInven_ConsumableSlot     0x2089060  0x2089070 shop item frames): fires the slot events
//   FlCInventory                0x2082113  clothes page: bag 1 + equipment slots 1..7
//                                          OnInit, page, scroll
//                                          tooltip, pick, events
//   FlCInventory_Prepare_Page   0x2082108  tackle page: bag 2 + equipment slots 8..13
//   FlCInventory_Consumable_Page 0x2082145 consumables page: bag 4
//   FlCInvenFishNetPannel 0x2082107 keep-net list (class)
//   FlItemInfo_Balloon 0x2082136 item tooltip (init, text,
//                                          durability)
//
// Slot events (ASSUMPTION A-G5U-01): the slot frames fire 2 on a left press and on the release
// that ends a press on the same slot, 1 on a right press (inventory: equip / unequip at once),
// 5 on a right press over a shop item frame (the info popup). The handlers switch on these
// codes exactly as do.
#pragma once

#include <array>
#include <cstdint>

#include "fl_2dui/panels/item_ui.h"
#include "fl_2dui/panels/panel.h"

namespace fc::ui::items {

inline constexpr std::uint32_t kSlotUse = 1;    // right press: equip / unequip (param 1)
inline constexpr std::uint32_t kSlotClick = 2;  // left press / release: pick, drop (param 2)
inline constexpr std::uint32_t kSlotInfo = 5;   // right press on a shop frame: info popup

// Class tags (SH/a5/classes_exe.json).
inline constexpr std::uint32_t kTagInventory = 0x2082113;
inline constexpr std::uint32_t kTagPreparePage = 0x2082108;
inline constexpr std::uint32_t kTagConsumablePage = 0x2082145;
inline constexpr std::uint32_t kTagFishNet = 0x2082107;
inline constexpr std::uint32_t kTagItemBalloon = 0x2082136;
inline constexpr std::uint32_t kTagCashBalloon = 0x2082156;

// The interactive slot frame.
class ItemSlotFrame : public Panel {
 public:
  ItemSlotFrame(Page& page, const assets::mpd::Node& node, std::uint32_t right_event)
      : Panel(page, node), right_event_(right_event) {}
  bool interactive() const override { return true; }
  void on_lbutton_down(Point pt) override;
  void on_lbutton_up(Point pt) override;
  void on_rbutton_down(Point pt) override;

 private:
  std::uint32_t right_event_;
  bool pressed_ = false;
};

// One bag page: 16 visible bag slots (4 x 4, ControlIDs 3..9 and 16..24), optional equipment
// slots, the gold box, the close button (1), the scroll bar (2), the page tabs and the two
// "locked" marks shown past the bag capacity.
struct BagPageLayout {
  std::uint32_t tag = 0;
  int container = 0;   // 1, 2 or 4
  int page = 0;        // value of the page (1, 2, 4)
  int equip_first = 0; // equipment slot of the first equip ControlID group (1 or 8; 0 = none)
  std::uint32_t gold_id = 0, trash_id = 0;
  std::array<std::uint32_t, 3> tab_ids{};  // clothes, tackle, consumables tab buttons
  std::array<std::uint32_t, 2> lock_ids{}; // the "xxx" statics
  int equip_count = 0;
  std::array<std::uint32_t, 7> equip_ids{};
};

class BagPagePanel : public Panel {
 public:
  BagPagePanel(Page& page, const assets::mpd::Node& node, const BagPageLayout& layout)
      : Panel(page, node), layout_(layout) {}
  void on_init() override;
  void on_show() override;
  void tick(float dt) override;
  bool handle(Control& src, std::uint32_t event) override;
  void draw(UiRenderer& r, int ox, int oy) override;

  const BagPageLayout& layout() const { return layout_; }
  int scroll() const;
  // ControlID of a bag slot -> slot index on the visible grid (0..15) / equip slot (1..13).
  static int grid_index(std::uint32_t id);   // (id / 16) * 10 - 3 + id % 16
  int equip_slot_for(std::uint32_t id) const;
  Control* bag_slot_control(int grid) const { return grid >= 0 && grid < 16 ? bag_slots_[static_cast<std::size_t>(grid)] : nullptr; }
  Control* equip_slot_control(int equip_slot) const;

  // (pick / drop through the hand) and the right-press use.
  void slot_click(int container, int slot);
  void slot_use(int container, int slot);

 private:
  void update_tooltip();
  void set_gold_text();

  BagPageLayout layout_;
  std::array<Control*, 16> bag_slots_{};
  std::array<Control*, 7> equip_slots_{};
  ScrollBar* scroll_ = nullptr;
  EditBox* gold_ = nullptr;
  std::array<Control*, 2> locks_{};
};

// FlCInvenFishNetPannel (0x2082107): 20 fish frames (ControlIDs 8, 9, 16..39), count digits
// (1, 2 = fish count, 3, 4 = capacity), close (5), previous / next page (6, 7).
class FishNetPanel : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
  void on_show() override;
  bool handle(Control& src, std::uint32_t event) override;
  void draw(UiRenderer& r, int ox, int oy) override;
  static int frame_index(std::uint32_t id) { return static_cast<int>((id / 16) * 10 + id % 16) - 8; }

 private:
  void set_digits();
  std::array<Control*, 20> frames_{};
  std::array<Control*, 4> digits_{};
  int page_ = 0;
};

// FlItemInfo_Balloon (0x2082136): name (1), character (2), level (3), durability (4 + bar 16),
// the stats (5..10). Filled from ItemUi::info() while shown.
class ItemInfoBalloon : public Panel {
 public:
  using Panel::Panel;
  void on_init() override;
  void on_show() override;
  void tick(float dt) override;
  bool interactive() const override { return false; }

 private:
  void fill();
  std::int32_t shown_key_ = 0;
  int shown_container_ = 0, shown_slot_ = 0;
  std::array<EditBox*, 11> edits_{};
  ProgressBar* durability_ = nullptr;
};

// Registers every panel class of this file (call once, before GameInUI.mpd loads).
void register_inventory_panels();

}  // namespace fc::ui::items
