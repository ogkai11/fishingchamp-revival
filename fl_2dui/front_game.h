// What the front-screen panels (Map Select, character select / create, phase G2) need from the
// game: the original FL_2DUI panels call FLApp, the CharChoice proc, the Send* functions and
// read the client globals directly. fl_2dui sits below fl_main and fl_network, so the panels
// reach them through this interface; fl_main/front_screens implements it over the client
// session (W2) and the procs, and tests use a fake.
//
// Every method names the original code it stands for.
#pragma once

#include <cstdint>
#include <string>

namespace fc::ui {

// One character slot as the select screen reads it (W2 CharSlot).
struct FrontCharView {
  bool exists = false;        // level byte (the screens test exactly that)
  std::string name_cp949;
  int level = 0;
  int grade = 0;
  int strength = 0;
  int luck = 0;
  int focus_power = 0;
  int focus_rate = 0;
  int equip_capacity = 0;
};

// One ZoneList entry.
// FIX2: what FlCDurability's OnShow reads for the rod in equipment slot 8.
struct FrontRepairView {
  bool valid = false;        // a rod is worn and it is in ITEM.FOB
  std::string name_cp949;    // ITEM name (record)
  int price = 0;             // the "%d" text: (max - durability) * ITEM * 0.01 / max, 1 if < 0
};

struct FrontZoneView {
  int id = -1;
  int f2 = 0;    // (the load number divides)
};

class FrontGame {
 public:
  virtual ~FrontGame() = default;

  // ---- sounds (button sounds; phase S1 owns the sound manager)
  virtual void ui_sound(int id) { (void)id; }

  // ---- Map Select (state 2)
  // after the ControlID lookup: the click on Map Select tile `slot` (0..10).
  // True when the click went through (connect started or the character list is already
  // here); false when it was ignored (not checked in yet, no server in that slot, failure).
  virtual bool map_select_click(int slot) = 0;
  // timeout branch: reconnect when the character list has not arrived yet.
  virtual void map_select_reconnect() = 0;

  // ---- characters (state 4)
  virtual FrontCharView char_slot(int index) const = 0;   // index 0..3
  virtual bool character_enabled(int avatar) const = 0;   // flags (C01..C04)
  virtual int selected_char() const = 0;                   // (0xFF = none)
  // (game part): player info copy
  // the preview avatar (on the CharChoice proc) and ZoneListReq.
  virtual void select_char(int index) = 0;
  virtual void request_zone_list() = 0;

  // ---- zones / channels (the FlCZoneSelectFrame)
  virtual FrontZoneView zone(int k) const = 0;     // k = table index 0..12
  virtual int zone_count() const = 0;
  virtual int zone_id() const = 0;
  virtual void set_zone_id(int id) = 0;
  virtual int selected_server_slot() const = 0;    // (Map Select slot)
  virtual int channel_load_a() const = 0;
  virtual int channel_load_b() const = 0;

  // ---- requests
  // tail: the player-info and object resets, then CharSelectReq with
  // the selected character's name.
  virtual void enter_game() = 0;
  // case 6: FLApp, then CharSelectReq (to the aquarium).
  virtual void enter_aquarium() = 0;
  // text 5 OK: CharDeleteReq with the selected character's name.
  virtual void delete_selected_char() = 0;
  // case 1: CheckOutReq once.
  virtual void check_out() = 0;

  // ---- the system menus' shared actions (FIX2; common.mpd FlCMapSystemMenu
  //      FlCGameSystemMenu, FlCAquaSystemMenu call the same functions).
  // Only the game side is here; the UI side (background release, broadcast(0, 0xFE)) is in
  // fl_2dui/panels/system_menu.cpp.
  virtual int app_state() const { return 0; }  // FLApp
  // game part: in state 7 the club resets
  // 70/80(0), then CheckOutReq (no once flag here).
  virtual void leave_to_map_select() {}
  // game part. State 7: club resets, FLApp when the
  // selected slot has no aquarium, ZoneExitReq, state 5 at once.
  // State 4: FLApp, CharSelectReq with the selected character's name.
  virtual void leave_to_aquarium() {}
  // game part. State 7: club resets, FLApp, ZoneExitReq; states 3 / 5:
  // state 4 at once.
  virtual void leave_to_char_select() {}

  // ---- FIX2: the repair NPC's window FlCDurability (0x2083801)
  virtual FrontRepairView repair_view() const { return {}; }
  // RepaireItemReq {key of equipment slot 8, container 5, slot 8}.
  virtual void send_repair() {}
  // OK: CharCreateReq. Name in cp949.
  virtual void create_character(const std::string& name_cp949, int avatar) = 0;
  // true when the word filter rejects the name (last test).
  virtual bool name_filtered(const std::string& name_cp949) const { (void)name_cp949; return false; }

  // ---- LUI: the cash unlock of Kinyo / Sena (avatars 3 / 4, docs/cash_shop_rules.md §5)
  // The account bought the avatar (CashAccount::unlocked); false = the create OK buys it first.
  virtual bool avatar_unlocked(int avatar) const { (void)avatar; return true; }
  // (create OK on a locked slot): CashRefreshGameClientReq + box 0xE3; the
  // reply opens FlCCharKinyoFrame (0x2082604). `avatar` 3 or 4 is kept for the frame's OK.
  virtual void unlock_start(int avatar) { (void)avatar; }
  virtual std::int64_t unlock_cash() const { return 0; }
  // control 6: CashItemBuyGameClientReq {key, avatar, name}.
  virtual void unlock_buy(const std::string& name_cp949) { (void)name_cp949; }
  // control 8: the charge page (offline: CashChargeInfoReq = free cash), then the
  // balance again (CashRefreshGameClientReq -> the frame reopens).
  virtual void unlock_charge() {}

  // ---- the CharChoice proc (proc)
  virtual void preview_select(int avatar) = 0;
  virtual int preview_selected() const = 0;        // (0xFF = none)
  virtual void preview_rotation(int mode) = 0;     // (0 stop, 1/2 slow, 3/4 fast)
  virtual void preview_mode(int mode) = 0;         // (0 select, 1 create)
};

}  // namespace fc::ui
