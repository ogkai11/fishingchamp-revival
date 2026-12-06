#include "fl_main/hud_context.h"

#include <format>

#include "engine/core/log.h"
#include "engine/core/text.h"
#include "engine/platform/input.h"
#include "fl_2dui/managers/game_in_control.h"
#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/panels/album_panels.h"
#include "fl_2dui/panels/fish_viewer_panels.h"
#include "fl_2dui/panels/panel.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"
#include "fl_main/client_session.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"

namespace fc {

namespace {
const char* action_name(ui::HudAction a) {
  switch (a) {
    case ui::HudAction::kStandUp: return "stand up (G3)";
    case ui::HudAction::kOpenShop: return "ping shop (G5)";
    case ui::HudAction::kOpenCashShop: return "cash shop (L5)";
    case ui::HudAction::kInventoryPage: return "inventory page (G5)";
    case ui::HudAction::kKeepNetToggle: return "keep-net list (G5)";
    case ui::HudAction::kCharacterInfo: return "character info (G5/G6)";
    case ui::HudAction::kTournament: return "tournament (L4)";
    case ui::HudAction::kQuickSlotPick: return "quick-slot pick (G5)";
    case ui::HudAction::kQuest: return "quest (L2)";
    case ui::HudAction::kFriendsToggle: return "friends (L10)";
    case ui::HudAction::kFishingPoleOption: return "fishing pole options (G5/G6)";
    case ui::HudAction::kLeaveZone: return "leave the zone (G2/W2)";
    case ui::HudAction::kSoundOptions: return "sound options (S1)";
  }
  return "?";
}

// The keyboard as polls it (LeInputDI8).
class InputKeyboard final : public ui::HudKeyboard {
 public:
  explicit InputKeyboard(platform::Input& in) : in_(in) {}
  bool is_down(int dik) override { return in_.keyboard().is_down(static_cast<platform::Dik>(dik)); }
  bool pressed(int dik) override { return in_.keyboard().pressed(static_cast<platform::Dik>(dik)); }

 private:
  platform::Input& in_;
};
}  // namespace

HudContext::HudContext(ClientSession& session, platform::Input& input, const data::GameData* data, std::uint32_t seed)
    : session_(session), input_(input), data_(data), rng_(seed) {
  // ChatNotify: the HUD part (chat log + windows). Registered over W1's stub.
  session_.net().packets().replace_handler<net::msg::ChatNotify>([this](net::Connection&, net::msg::ChatNotify& m) {
    if (ui::GameInControl* g = game_in()) g->on_chat_notify(m.object_id, m.sender_name, m.text, m.channel_kind);
  });
}

HudContext::~HudContext() = default;

ui::GameInControl* HudContext::game_in() const {
  return ui_ ? dynamic_cast<ui::GameInControl*>(ui_->state_ui()) : nullptr;
}

void HudContext::refresh_player_panel() {
  ui::GameInControl* g = game_in();
  if (!g || !g->page()) return;
  if (ui::Panel* p = g->page()->find_panel(ui::gamein::kMyChaInfo)) p->on_show();
}

void HudContext::set_ui(ui::UiRoot* ui) {
  ui_ = ui;
  if (ui_) ui_->game_in_factory = [this]() -> std::unique_ptr<ui::UiManager> {
    return std::make_unique<ui::GameInControl>(*ui_, *this);
  };
}

// ends with: UI state 7, whose begin creates the in-game UI
// manager and runs its Init (deferred to the UI's next update, like).
void HudContext::begin() {
  if (!ui_ || !ui_->created()) return;
  ui_->request_ui_state(7);
}

void HudContext::per_frame() {
  if (ui::GameInControl* g = game_in()) {
    InputKeyboard kb(input_);
    g->hotkeys(kb);
  }
}

// the state UI goes away with state 7.
void HudContext::end() {
  if (ui_) ui_->end_ui_state(7);
  typing_ = false;
}

// ---------------------------------------------------------------- data

ui::HudPlayer HudContext::player() const {
  const net::CharSlot& c = const_cast<ClientSession&>(session_).globals().player.info;
  ui::HudPlayer p;
  p.name_cp949 = c.name;
  p.level = c.level;
  p.grade = c.grade;
  p.exp_progress = c.exp_progress;
  p.grade_exp = c.grade_exp;
  p.hp = c.hp;
  p.hp_max = c.hp_max;
  p.gold = c.gold;
  p.strength = c.strength;          // L11: the character info window
  p.luck = c.luck;
  p.focus_power = c.focus_power;
  p.focus_rate = c.focus_rate;
  p.equip_capacity = c.equip_capacity;
  return p;
}

void HudContext::refresh_album() {
  if (ui_) ui::refresh_album(*ui_);
}

// L11: + index * 0x50 (net::GameGlobals::catalog).
ui::HudCatalogEntry HudContext::catalog_entry(int index) const {
  const net::GameGlobals& g = const_cast<ClientSession&>(session_).globals();
  ui::HudCatalogEntry e;
  if (index < 0 || index >= net::kCatalogSlots) return e;
  const net::CatalogSlot& s = g.catalog[static_cast<std::size_t>(index)];
  e.registered = s.registered != 0;
  e.fish_id = s.fish_id;
  e.length_cm = s.length_cm;
  e.date = s.date;
  e.caught_map = s.caught_map;
  return e;
}

int HudContext::map_index() const {
  const net::GameGlobals& g = const_cast<ClientSession&>(session_).globals();
  const int row = g.channel_row;
  if (row < 0 || row >= net::kChannelRows) return -1;
  return g.channels[static_cast<std::size_t>(row)].map_index;
}

int HudContext::server_slot() const { return const_cast<ClientSession&>(session_).globals().selected_server_slot; }
int HudContext::zone_id() const { return const_cast<ClientSession&>(session_).globals().zone_id; }
bool HudContext::pc_bang() const { return (const_cast<ClientSession&>(session_).globals().login_reply_u32 & 1) != 0; }

void HudContext::game_time(int& hour, int& minute) const {
  const net::GameGlobals& g = const_cast<ClientSession&>(session_).globals();
  hour = g.game_hour;      // FLApp
  minute = g.game_minute;  // FLApp
}

bool HudContext::take_game_time_changed() {
  std::uint32_t& f = session_.globals().game_time_received;
  const bool was = f != 0;
  f = 0;
  return was;
}

int HudContext::quick_slot_count() const {
  return static_cast<int>(const_cast<ClientSession&>(session_).globals().player.quick_slots.size());
}

ui::HudItem HudContext::quick_slot(int slot) const {
  ui::HudItem out;
  const auto& qs = const_cast<ClientSession&>(session_).globals().player.quick_slots;
  if (slot < 0 || slot >= static_cast<int>(qs.size())) return out;
  const net::ItemData& d = qs[static_cast<std::size_t>(slot)];
  out.key = d.item_key;
  out.count = d.count;
  if (data_ && d.item_key != 0) {
    const int i = data_->items.items.find_by_code(static_cast<std::uint32_t>(d.item_key));
    if (i >= 0) {
      const data::ItemRecord& r = data_->items.items.records[static_cast<std::size_t>(i)];
      out.item_category = static_cast<int>(r.v78);
      out.icon = r.texture;
    }
  }
  return out;
}

ui::HudPose HudContext::player_pose() const {
  if (avatar_.pose) return avatar_.pose();
  // Until G3: the avatar stands where ZoneJoinReply put it.
  const net::GameGlobals& g = const_cast<ClientSession&>(session_).globals();
  ui::HudPose p;
  p.valid = true;
  p.x = g.spawn_x;
  p.z = g.spawn_z;
  return p;
}

bool HudContext::avatar_busy() const { return avatar_.busy && avatar_.busy(); }
bool HudContext::avatar_flag_100() const { return avatar_.flag_100 && avatar_.flag_100(); }
bool HudContext::avatar_seated() const { return avatar_.seated && avatar_.seated(); }
bool HudContext::avatar_blocks_minimap() const { return avatar_.blocks_minimap && avatar_.blocks_minimap(); }

// ---------------------------------------------------------------- actions

// (type != 100): ChatReq on the game connection (limiter slot -1).
bool HudContext::send_chat(std::string_view text_cp949, int type) {
  net::msg::ChatReq m;
  m.text = std::string(text_cp949);
  m.channel = static_cast<std::uint8_t>(type);
  const bool ok = net::send_chat_req(session_.net(), m) == net::SendResult::kSent;
  log::linef("[hud] ChatReq type {}: {}{}", type, text::cp949_to_utf8(text_cp949), ok ? "" : " (not sent)");
  return ok;
}

bool HudContext::use_item(std::int32_t key, int container, int slot) {
  // per-category checks, then ItemUseReq. Item use is phase G6.
  log::linef("[hud] item use 0x{:06X} (container {}, slot {}): not available yet (G6, 0x46FB90)", key, container,
             slot);
  return false;
}

bool HudContext::action(ui::HudAction a, int arg) {
  if (avatar_.action && avatar_.action(a, arg)) return true;
  log::linef("[hud] {} ({}): not available yet", action_name(a), arg);
  return false;
}

void HudContext::chat_balloon(std::int32_t object_id, std::string_view text_cp949, int type) {
  if (avatar_.chat_balloon) avatar_.chat_balloon(object_id, text_cp949, type);
}

void HudContext::log(const std::string& line) { log::line("[hud] " + line); }

// ---------------------------------------------------------------- probe

nlohmann::json HudContext::hud_json() const {
  nlohmann::json j;
  ui::GameInControl* g = game_in();
  j["active"] = g != nullptr;
  j["typing"] = typing_;
  if (!g) return j;
  const ui::ChatLog& log = g->chat_log();
  nlohmann::json lines = nlohmann::json::array();
  for (const ui::ChatLine& l : log.lines(g->chat_tab())) lines.push_back(text::cp949_to_utf8(l.text_cp949));
  j["chat"] = {{"tab", g->chat_tab()},
               {"size", g->chat_size()},
               {"input_shown", g->chat_input_shown()},
               {"count", lines.size()},
               {"last", lines.empty() ? std::string() : lines.back().get<std::string>()},
               {"lines", lines}};
  nlohmann::json system = nlohmann::json::array();
  for (const ui::ChatLine& l : log.lines(3)) system.push_back(text::cp949_to_utf8(l.text_cp949));
  j["system"] = system;
  j["minimap_open"] = g->minimap_open();
  j["popup"] = ui_ ? ui_->common().popups().current() : 0;
  j["filter_loaded"] = g->word_filter().loaded();
  // FIX3: the Fish viewer (FlCRecentFishPannel), the fish card and the fish manual.
  if (ui::Control* root = g->page() ? g->page()->root() : nullptr) {
    using namespace ui::fishview;
    if (auto* v = dynamic_cast<RecentFishPanel*>(ui::frame_root::find(*root, kTagRecentFish))) {
      nlohmann::json cells = nlohmann::json::array();
      for (int i = 0; i < 3; ++i) {
        cells.push_back({{"entry", v->entry_of_cell(i)},
                         {"fish", v->drawn_fish()[static_cast<std::size_t>(i)]},
                         {"highlight", v->drawn_highlight()[static_cast<std::size_t>(i)]}});
      }
      j["fish_viewer"] = {{"visible", v->visible_on_screen()}, {"scroll", v->scroll()}, {"clicks", v->clicks()},
                          {"draws", v->draws()}, {"cells", cells}};
    }
    if (auto* c = dynamic_cast<FishInfoPanel*>(ui::frame_root::find(*root, kTagFishInfo))) {
      j["fish_info"] = {{"visible", c->visible_on_screen()}, {"name", c->text(3)}, {"length", c->text(4)},
                        {"place", c->text(5)}, {"date", c->text(6)}, {"album", c->album_button_shown()},
                        {"cook", c->cook_button_shown()}};
    }
    if (ui::Panel* m = ui::frame_root::find(*root, kTagFishMenu)) j["fish_menu"] = {{"visible", m->visible_on_screen()}};
  }
  return j;
}

std::optional<nlohmann::json> HudContext::query(std::string_view json_pointer) {
  if (json_pointer.starts_with("/hud")) {
    try {
      const nlohmann::json j{{"hud", hud_json()}};
      const nlohmann::json::json_pointer ptr{std::string(json_pointer)};
      if (!j.contains(ptr)) return std::nullopt;
      return j.at(ptr);
    } catch (const std::exception&) {
      return std::nullopt;
    }
  }
  return session_.query(json_pointer);
}

}  // namespace fc
