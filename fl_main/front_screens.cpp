#include "fl_main/front_screens.h"

#include "fl_network/handlers/catch_list.h"

#include "fl_network/handlers/aqua_handlers.h"
#include "fl_network/handlers/cash_handlers.h"  // LUI

#include <format>

#include "engine/core/log.h"
#include "engine/render/ffp_device.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"
#include "fl_main/client_session.h"
#include "fl_main/fl_app.h"
#include "fl_main/procs/char_choice_proc.h"
#include "fl_main/procs/game_start_proc.h"
#include "fl_main/procs/server_choice_proc.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_objects/avatar_model_mng.h"

namespace fc {

FrontScreens::FrontScreens(FLApp& app, ClientSession& session, ui::UiRoot* ui, render::FfpDevice* device,
                           const assets::Vfs* vfs, const data::GameData* data)
    : app_(app), session_(session), ui_(ui), device_(device), vfs_(vfs), data_(data) {
  // CharCreateReply 1 -> (0, sel): the new character's preview is dressed.
  session_.on_char_choice_refresh = [this] {
    if (CharChoiceProc* p = char_choice(); p && p->selected() != 0xFF) p->dress(p->selected());
  };
  // ZoneListReply -> the zone frame's OnShow.
  session_.on_zone_list = [this] {
    if (ui_ && ui_->created()) {
      if (ui::CharacterControl* c = ui_->character_ui()) c->refresh_zone_select();
    }
  };
}

FrontScreens::~FrontScreens() {
  session_.on_char_choice_refresh = nullptr;
  session_.on_zone_list = nullptr;
}

bool FrontScreens::visual() const { return ui_ && ui_->created(); }

std::unique_ptr<Proc> FrontScreens::make_proc(int state) {
  if (!visual()) return session_.make_proc(state);
  if (state != FLApp::kMainGame) ui_->placeholder_text.clear();
  switch (state) {
    case FLApp::kGameStart:
      return std::make_unique<GameStartProc>(this, vfs_, device_);
    case FLApp::kServerChoice:
      return std::make_unique<ServerChoiceProc>(this);
    case FLApp::kCharChoice:
      return std::make_unique<CharChoiceProc>(this, models(), &session_.globals());
    case FLApp::kMainGame: {
      // MainGame init ends with (GameInUI.mpd, phase HUD).
      ui_->request_ui_state(7);
      if (main_game_factory) return main_game_factory();  // G3: the zone
      // Without the G3 factory the screen shows one line (not original).
      const net::GameGlobals& g = session_.globals();
      const int map = g.channels[0].map_index;
      ui_->placeholder_text = std::format("Map {} - the in-world view arrives with phase G3", map);
      return session_.make_proc(state);
    }
    case FLApp::kAquarium:
      if (aquarium_factory) return aquarium_factory();  // L1c: the aquarium screens
      return session_.make_proc(state);
    default:
      return session_.make_proc(state);
  }
}

void FrontScreens::render_proc(render::FfpDevice& device) {
  if (Proc* p = app_.proc()) p->render(device);
}

CharChoiceProc* FrontScreens::char_choice() const {
  if (app_.state() != FLApp::kCharChoice) return nullptr;
  return dynamic_cast<CharChoiceProc*>(app_.proc());
}

objects::AvatarModelMng* FrontScreens::models() {
  if (models_tried_) return models_.get();
  models_tried_ = true;
  if (!device_ || !vfs_ || !data_) return nullptr;
  textures_ = std::make_unique<render::TextureCache>();
  models_ = std::make_unique<objects::AvatarModelMng>();
  std::string err;
  // (a file that fails is logged and left empty, like the original)
  if (!models_->init(device_->d3d(), *textures_, *vfs_, data_->items, err)) {
    log::line("Avatar Model Manager: " + err);
  }
  return models_.get();
}

// ---------------------------------------------------------------- FrontEnd

bool FrontScreens::connect_login() { return session_.connect_login(); }
void FrontScreens::request_state(int state) { app_.set_state(state); }
void FrontScreens::ui_broadcast(std::uint32_t msg, int a, int b, int c) { app_.ui_broadcast(msg, a, b, c); }

void FrontScreens::request_ui_state(int state) {
  if (visual()) ui_->request_ui_state(state);
}

void FrontScreens::release_background() {
  if (visual()) ui_->bg().release();
}

// ---------------------------------------------------------------- Map Select

void FrontScreens::ui_sound(int id) { app_.sound().play_effect(id, false); }

bool FrontScreens::map_select_click(int slot) {
  std::string err;
  return session_.click_server_slot(slot, err);  // the rest
}

// timeout branch.
void FrontScreens::map_select_reconnect() {
  auto* proc = dynamic_cast<ServerChoiceProc*>(app_.proc());
  if (!proc || proc->char_list_received() != 0) return;
  const net::GameGlobals& g = session_.globals();
  const int idx = g.selected_server_slot + g.server_page * 12;
  if (idx < 0 || idx >= net::kServerSlots) return;
  const net::ServerEntry& e = g.servers[static_cast<std::size_t>(idx)];
  if (!session_.connect_game(e.host, e.port)) {
    ui_broadcast(0x2089000, 2, 0x3A, 0);
    return;
  }
  proc->set_waiting(1);
}

// ---------------------------------------------------------------- characters

ui::FrontCharView FrontScreens::char_slot(int index) const {
  ui::FrontCharView v;
  if (index < 0 || index >= net::kCharSlots) return v;
  const net::CharSlot& c = session_.globals().chars[static_cast<std::size_t>(index)];
  v.exists = c.level != 0;
  v.name_cp949 = c.name;
  v.level = c.level;
  v.grade = c.grade;
  v.strength = c.strength;
  v.luck = c.luck;
  v.focus_power = c.focus_power;
  v.focus_rate = c.focus_rate;
  v.equip_capacity = c.equip_capacity;
  return v;
}

bool FrontScreens::character_enabled(int avatar) const {
  return avatar >= 0 && avatar < 6 && objects::kCharacterEnabled[static_cast<std::size_t>(avatar)] != 0;
}

int FrontScreens::selected_char() const { return static_cast<int>(session_.globals().selected_char); }

// (the game part).
void FrontScreens::select_char(int index) {
  net::GameGlobals& g = session_.globals();
  if (index < 0 || index >= net::kCharSlots) return;
  g.zone_id = -1;
  g.selected_char = static_cast<std::uint32_t>(index);
  g.player.info = g.chars[static_cast<std::size_t>(index)];     // (player info)
  if (CharChoiceProc* p = char_choice()) p->select(index);
  request_zone_list();
}

void FrontScreens::request_zone_list() {
  net::msg::ZoneListReq r;
  r.f0 = static_cast<std::int16_t>(session_.globals().channels[0].channel_id);
  net::send_zone_list_req(session_.net(), r);
}

ui::FrontZoneView FrontScreens::zone(int k) const {
  ui::FrontZoneView v;
  if (k < 0 || k >= net::kZoneEntries) return v;
  const net::ZoneEntry& z = session_.globals().zones[static_cast<std::size_t>(k)];
  v.id = z.id;
  v.f2 = z.f2;
  return v;
}

int FrontScreens::zone_count() const { return session_.globals().zone_count; }
int FrontScreens::zone_id() const { return session_.globals().zone_id; }
void FrontScreens::set_zone_id(int id) { session_.globals().zone_id = id; }
int FrontScreens::selected_server_slot() const { return session_.globals().selected_server_slot; }

int FrontScreens::channel_load_a() const {
  const net::GameGlobals& g = session_.globals();
  return g.channels[static_cast<std::size_t>(g.channel_row)].load_a;
}

int FrontScreens::channel_load_b() const {
  const net::GameGlobals& g = session_.globals();
  return g.channels[static_cast<std::size_t>(g.channel_row)].load_b;
}

// ---------------------------------------------------------------- requests

void FrontScreens::send_char_select() {
  const net::GameGlobals& g = session_.globals();
  if (g.selected_char >= static_cast<std::uint32_t>(net::kCharSlots)) return;
  net::msg::CharSelectReq r;
  r.name = g.chars[g.selected_char].name;
  net::send_char_select_req(session_.net(), r);
}

// tail. The resets before the request player-info lists,
// touch objects later phases own
// clears the session's catch list (FIX3, the Fish viewer).
void FrontScreens::enter_game() {
  net::catch_list_clear(session_.globals());
  send_char_select();
}

void FrontScreens::enter_aquarium() {
  app_.set_return_state(FLApp::kAquarium);
  send_char_select();
}

void FrontScreens::delete_selected_char() {
  const net::GameGlobals& g = session_.globals();
  if (g.selected_char >= static_cast<std::uint32_t>(net::kCharSlots)) return;
  net::msg::CharDeleteReq r;
  r.name = g.chars[g.selected_char].name;
  net::send_char_delete_req(session_.net(), r);
}

// case 1: once, which also sets.
void FrontScreens::check_out() {
  net::GameGlobals& g = session_.globals();
  if (g.d51508 != 0) return;
  net::msg::CheckOutReq r;
  net::send_check_out_req(session_.net(), r);
  g.db2e94 = 1;
  g.d51508 = 1;
}

// ---------------------------------------------------------------- the system menus (FIX2)

int FrontScreens::app_state() const { return app_.state(); }  // FLApp

namespace {
// state 7 only: if (club member)
// then. Clubs are not part of the offline
// game (A-HUD-13: club membership is always "no"), so there is nothing to reset.
void club_resets() {}
}  // namespace

// game part: CheckOutReq (limiter slot 2). Unlike the
// select screen's "Back" it does not test or set the once flag.
void FrontScreens::leave_to_map_select() {
  if (app_.state() == FLApp::kMainGame) club_resets();
  net::msg::CheckOutReq r;
  net::send_check_out_req(session_.net(), r);
  session_.globals().db2e94 = 1;
}

// game part.
void FrontScreens::leave_to_aquarium() {
  net::GameGlobals& g = session_.globals();
  if (app_.state() == FLApp::kMainGame) {
    club_resets();
    app_.set_return_state(FLApp::kAquarium);
    // when the selected slot has no aquarium yet.
    if (g.selected_char < static_cast<std::uint32_t>(net::kCharSlots) && g.chars[g.selected_char].f60 == -1) {
      net::send_aqua_select(session_.net(), g, session_.aqua_globals(), 0);
    }
    net::msg::ZoneExitReq z;
    net::send_zone_exit_req(session_.net(), z);
    app_.set_state(FLApp::kAquarium);
    return;
  }
  if (app_.state() != FLApp::kCharChoice) return;
  app_.set_return_state(FLApp::kAquarium);
  // with no character selected (0xFF) the original reads the
  // name past the slot table; here an empty name, which the world refuses (A-FIX2-04).
  net::msg::CharSelectReq r;
  if (g.selected_char < static_cast<std::uint32_t>(net::kCharSlots)) r.name = g.chars[g.selected_char].name;
  net::send_char_select_req(session_.net(), r);
}

// game part.
void FrontScreens::leave_to_char_select() {
  const int st = app_.state();
  if (st == FLApp::kMainGame) {
    club_resets();
    app_.set_return_state(FLApp::kCharChoice);
    net::msg::ZoneExitReq z;
    net::send_zone_exit_req(session_.net(), z);  // ZoneExitReply -> state 4
  } else if (st == FLApp::kMapChoice || st == FLApp::kAquarium) {
    app_.set_state(FLApp::kCharChoice);
  }
}

// ---------------------------------------------------------------- the repair window (FIX2)

// the rod of equipment slot 8, its ITEM record
// name, max durability, price. The price text is
// (max - durability) * (price * 0.01f / max) on the x87 stack, 1 when that is below 0 (or not a
// number: an item without a max durability), else truncated (ftol).
ui::FrontRepairView FrontScreens::repair_view() const {
  ui::FrontRepairView v;
  if (!data_) return v;
  const net::ItemData& rod = session_.globals().player.equipment[8];
  const int i = data_->items.items.find_by_code(static_cast<std::uint32_t>(rod.item_key));
  if (rod.item_key == 0 || i < 0) return v;
  const data::ItemRecord& r = data_->items.items.records[static_cast<std::size_t>(i)];
  v.valid = true;
  v.name_cp949 = r.name;
  v.price = world::repair_price(static_cast<std::int64_t>(r.v64), rod.durability, r.buy_price());
  return v;
}

// RepaireItemReq {ItemData +0 (the key) of slot 8, container 5, slot 8}, slot -1.
void FrontScreens::send_repair() {
  net::msg::RepaireItemReq r;
  r.item_uid = session_.globals().player.equipment[8].item_key;
  r.container = 5;
  r.slot = 8;
  net::send_repaire_item_req(session_.net(), r);
}

// CharCreateReq, limiter slot 1.
void FrontScreens::create_character(const std::string& name_cp949, int avatar) {
  net::msg::CharCreateReq r;
  r.avatar_slot_1to4 = static_cast<std::uint8_t>(avatar);
  r.name = name_cp949;
  net::send_char_create_req(session_.net(), r);
}

// ---------------------------------------------------------------- LUI: the cash unlock

// An avatar with a cash_shop.character_unlocks rule is locked until the account bought it
// (CashAccount::unlocked); the others are free (the faithful default of A-G2-01 / A-L5-06).
bool FrontScreens::avatar_unlocked(int avatar) const {
  const world::WorldService& w = session_.world();
  if (!w.rules().cash.enabled || !w.rules().cash.unlock_of(avatar)) return true;
  return w.profile().cash.unlocked(avatar);
}

// CashRefreshGameClientReq + box 0xE3; the reply shows the frame.
void FrontScreens::unlock_start(int avatar) {
  unlock_avatar_ = avatar;
  net::send_cash_refresh_game_client(session_.net(), session_.globals(), session_);
}

std::int64_t FrontScreens::unlock_cash() const { return session_.globals().player.info.second_currency; }

// control 6 -> {0x140001, 3, name}; Sena (4) uses the same request with
// its avatar byte (A-L5-06: any key).
void FrontScreens::unlock_buy(const std::string& name_cp949) {
  net::send_kinyo_buy(session_.net(), session_.globals(), session_, name_cp949, unlock_avatar_, net::kKinyoItemKey);
}

// control 8: the charge page; offline the charge is free cash, and the
// balance is asked again so the frame reopens with it.
void FrontScreens::unlock_charge() {
  net::send_cash_charge_info(session_.net());
  net::send_cash_refresh_game_client(session_.net(), session_.globals(), session_);
}

// ---------------------------------------------------------------- the CharChoice proc

void FrontScreens::preview_select(int avatar) {
  if (CharChoiceProc* p = char_choice()) p->select(avatar);
}

int FrontScreens::preview_selected() const {
  CharChoiceProc* p = char_choice();
  return p ? p->selected() : 0xFF;
}

void FrontScreens::preview_rotation(int mode) {
  if (CharChoiceProc* p = char_choice()) p->set_rotation(mode);
}

void FrontScreens::preview_mode(int mode) {
  if (CharChoiceProc* p = char_choice()) p->set_mode(mode);
}

}  // namespace fc
