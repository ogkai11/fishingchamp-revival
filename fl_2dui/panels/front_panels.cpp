#include "fl_2dui/panels/front_panels.h"

#include <format>

#include "engine/core/text.h"
#include "fl_2dui/front_game.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"

namespace fc::ui {

namespace {
constexpr std::uint32_t kMsgBoxOne = 0x2089000, kMsgBoxTwo = 0x2089100, kMapSystemMenu = 0x2089901;
constexpr std::uint32_t kServerWait = 0x2082203, kZoneSelect = 0x2082302;

void child_frame(Control& panel, std::uint32_t id, int frame) {
  if (Control* c = panel.find_by_id(id)) c->set_frame(frame);
}
void child_visible(Control& panel, std::uint32_t id, bool on) {
  if (Control* c = panel.find_by_id(id)) c->set_visible(on);
}
void child_enabled(Control& panel, std::uint32_t id, bool on) {
  if (Control* c = panel.find_by_id(id)) c->set_enabled(on);
}
void edit_text(Control& panel, std::uint32_t id, std::string_view cp949) {
  if (auto* e = panel.find_by_id_as<EditBox>(id)) e->set_text_cp949(cp949);
}
void bar(Control& panel, std::uint32_t id, std::uint32_t value) {
  if (auto* b = panel.find_by_id_as<ProgressBar>(id)) b->set_value(value);
}
void bar_range(Control& panel, std::uint32_t id, std::uint32_t max) {
  if (auto* b = panel.find_by_id_as<ProgressBar>(id)) b->set_range_max(max);
}

// The map system menu (exit prompt) toggle every MENU button uses (box mode,
// position = (0x2d, 0x1d5)).
void exit_prompt(UiRoot* r) {
  if (!r) return;
  if (r->box_mode() == 0) {
    r->set_exit_pos(kMapSystemMenu, {0x2d, 0x1d5});
    r->broadcast(kMapSystemMenu, 2, 0, 0);
  } else {
    r->broadcast(kMapSystemMenu, 1, 0, 0);
  }
}

FrontGame* game_of(const Panel& p) { return p.ui() ? p.ui()->game() : nullptr; }

// The CharSelect panel of a class on the same page (FLCFrameRoot lookup).
Panel* sibling(const Panel& p, std::uint32_t tag) {
  Control* root = p.parent();
  return root ? frame_root::find(*root, tag) : nullptr;
}
}  // namespace

int& zone_page() {
  static int page = 0;
  return page;
}

// (character part). Per byte b:
//   b < 0x80: only [a-z], [0-9], [A-Z];
//   0xA1 <= b <= 0xFE: lead byte; below 0xC7 the trail may also be a letter or 0x81..0xA0;
//     otherwise the lead must be >= 0xB0 and the trail >= 0xA1 (and not 0xFF);
//   0x81 <= b <= 0xA0: lead byte, trail a letter or >= 0x81 (and not 0xFF);
//   anything else (0x80, 0xFF): refused.
bool char_name_chars_ok(std::string_view s) {
  const auto at = [&](std::size_t i) -> unsigned { return i < s.size() ? static_cast<unsigned char>(s[i]) : 0u; };
  const auto letter = [](unsigned b) { return (b > 0x40 && b < 0x5B) || (b > 0x60 && b < 0x7B); };
  std::size_t i = 0;
  while (i < s.size()) {
    const unsigned b = at(i);
    if (b == 0) break;
    std::size_t next = i;
    if ((b & 0x80) == 0) {
      const bool ok = (b >= 0x61 && b <= 0x7A) || (b >= 0x30 && b <= 0x39) || (b >= 0x41 && b <= 0x5A);
      if (!ok) return false;
    } else if (b < 0xA1 || b == 0xFF) {
      if (b < 0x81 || b > 0xA0) return false;
      const unsigned t = at(i + 1);
      next = i + 1;
      if (!letter(t)) {
        if (t < 0x81) return false;
        if (t == 0xFF) return false;
      }
    } else {
      bool done = false;
      if (b < 199) {
        const unsigned t = at(i + 1);
        if (letter(t) || (t > 0x80 && t < 0xA1)) {
          next = i + 1;
          done = true;
        }
      }
      if (!done) {
        if (b < 0xB0) return false;
        const unsigned t = at(i + 1);
        if (t < 0xA1) return false;
        next = i + 1;
        if (t == 0xFF) return false;
      }
    }
    i = next + 1;
  }
  return true;
}

// ---------------------------------------------------------------- FlCServerFrame (Map Select)

void ServerFramePanel::on_init() {
  // caches the 11 tiles and MENU by ControlID; lookups go through find_by_id here.
  timer_on_ = false;
}

bool ServerFramePanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  FrontGame* g = game_of(*this);
  const int id = static_cast<int>(src.control_id());
  const int slot = id - 1;
  if (slot >= 0 && slot < 0xB) {
    if (g) {
      g->ui_sound(1);
      // (checked in), the empty-slot test, the "slot full" box 0x38 (slot*4,
      // never set offline: ASSUMPTION A-G2-03), the connect and the wait box: the game side.
      if (g->map_select_click(slot)) {
        timer_len_s_ = 20.0f;  // (0x41A00000)
        timer_repeat_ = 0;
        timer_on_ = true;
        timer_s_ = 0.0f;
      }
    }
    return true;
  }
  if (id == 0x20) {  // MENU
    if (g) g->ui_sound(2);
    exit_prompt(ui());
    return true;
  }
  return false;  // Ready (ControlID 0) and the rest: the base handler only
}

void ServerFramePanel::tick(float dt) {
  if (!timer_on_) return;
  timer_s_ += dt;
  if (timer_s_ < timer_len_s_) return;
  if (--timer_repeat_ >= 0) {
    timer_s_ = 0.0f;
    return;
  }
  timer_on_ = false;
  // The wait box: progress bar hidden, the "Reconnect" picture shown.
  if (Panel* wait = sibling(*this, kServerWait)) {
    child_visible(*wait, 1, false);
    child_visible(*wait, 2, true);
  }
  if (FrontGame* g = game_of(*this)) g->map_select_reconnect();
}

// ---------------------------------------------------------------- FLCServerWait

void ServerWaitPanel::on_init() {
  bar_range(*this, 1, 100);
  bar(*this, 1, 0);
  child_visible(*this, 2, false);
  timer_on_ = false;
  step_ = 0;
}

// (gated by the panel's flag; here: while the box is visible).
void ServerWaitPanel::tick(float dt) {
  if (!visible()) return;
  if (!timer_on_) {
    timer_on_ = true;  // repeats, start = now
    timer_s_ = 0.0f;
    return;
  }
  timer_s_ += dt;
  if (timer_s_ < 0.5f) return;
  timer_on_ = false;
  if (++step_ > 3) step_ = 0;
  static constexpr std::uint32_t kSteps[4] = {0, 0x1E, 0x42, 100};
  bar(*this, 1, kSteps[step_]);
}

// ---------------------------------------------------------------- FlCCharacterChoice

// portraits 6,7,8,9,0x10 to frame 0.
void CharacterChoicePanel::on_init() {
  for (std::uint32_t id : {6u, 7u, 8u, 9u, 0x10u}) child_frame(*this, id, 0);
}

namespace {
constexpr std::uint32_t kPortraits[5] = {6, 7, 8, 9, 0x10};
constexpr std::uint32_t kSlotButtons[5] = {1, 2, 3, 4, 5};
}  // namespace

void CharacterChoicePanel::on_show() {
  FrontGame* g = game_of(*this);
  for (int i = 0; i < 5; ++i) {
    const bool has = g && i < 4 && g->char_slot(i).exists;
    child_enabled(*this, kSlotButtons[i], has);
    child_frame(*this, kPortraits[i], has ? i * 3 + 1 : 0xC);
  }
  // (the channel row; only ever 0)
  if (g) {
    const int sel = g->selected_char();
    if (sel >= 0 && sel <= 3) select(sel);
  }
}

void CharacterChoicePanel::select(int index) {
  FrontGame* g = game_of(*this);
  if (!g || index < 0 || index > 3 || !g->char_slot(index).exists) return;
  g->select_char(index);
  for (int j = 0; j < 5; ++j) {
    const bool has = j < 4 && g->character_enabled(j) && g->char_slot(j).exists;
    child_frame(*this, kPortraits[j], has ? j * 3 + 1 : 0xC);
  }
  child_frame(*this, kPortraits[index], index * 3 + 2);
  // the zone frame's OnShow (FLCFrameRoot lookup of FlCZoneSelectFrame)
  if (Panel* z = sibling(*this, kZoneSelect)) z->on_show();
}

bool CharacterChoicePanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  const int id = static_cast<int>(src.control_id());
  if (id > 0 && id < 5) {
    if (FrontGame* g = game_of(*this)) g->ui_sound(1);
    select(id - 1);
    return true;
  }
  return false;
}

// ---------------------------------------------------------------- FlCZoneSelectFrame

namespace {
constexpr std::uint32_t kChannelButtons[6] = {2, 3, 4, 5, 6, 7};
constexpr std::uint32_t kChannelStatus[6] = {8, 9, 0x10, 0x11, 0x12, 0x13};
constexpr std::uint32_t kChannelGrade[6] = {0x14, 0x15, 0x16, 0x17, 0x18, 0x19};
constexpr std::uint32_t kChannelNumber[6] = {0x20, 0x21, 0x22, 0x23, 0x24, 0x25};
// The 24 buttons cached: channels, page arrows (index 6, 7), grade filters.
constexpr std::uint32_t kZoneButtons[24] = {2,    3,    4,    5,    6,    7,    0x26, 0x27,
                                            0x28, 0x29, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35,
                                            0x36, 0x37, 0x38, 0x39, 0x40, 0x41, 0x42, 0x43};
}  // namespace

int zone_load_frame(int value, int max) {
  const float f = static_cast<float>(value) / static_cast<float>(max);
  if (f <= 0.0f) return 0;  // (0/0 = NaN fails every test and ends as 5, like the x87 code)
  if (f < 0.2f) return 1;
  if (f < 0.4f) return 2;
  if (f < 0.6f) return 3;
  if (f < 0.8f) return 4;
  return 1.0f <= f ? 6 : 5;
}

void ZoneSelectPanel::on_init() {
  child_frame(*this, 1, 0);
  for (int i = 0; i < 6; ++i) {
    child_frame(*this, kChannelStatus[i], 0);
    child_frame(*this, kChannelNumber[i], 0);
    child_frame(*this, kChannelGrade[i], 0);
    child_visible(*this, kChannelGrade[i], false);
    child_enabled(*this, kChannelGrade[i], false);
  }
}

void ZoneSelectPanel::on_show() {
  for (int i = 0; i < 24; ++i) {
    if (i != 6 && i != 7) child_enabled(*this, kZoneButtons[i], false);
  }
  FrontGame* g = game_of(*this);
  if (!g) return;
  const int slot = g->selected_server_slot();
  child_frame(*this, 1, slot);  // the map picture of the Map Select tile
  for (int i = 0; i < 6; ++i) {
    const int k = i + zone_page() * 6;
    // The original tests `&zones[k].name == NULL` (test): never true, so every
    // channel button is enabled whatever the zone table holds.
    child_enabled(*this, kChannelButtons[i], true);
    child_frame(*this, kChannelStatus[i], zone_load_frame(g->zone(k).f2, g->channel_load_a()));
    child_frame(*this, kChannelGrade[i], slot == 5 ? 0xF : g->channel_load_b());
    child_frame(*this, kChannelNumber[i], k);
  }
}

// "Go" (enter the selected channel).
static void enter_channel(Panel& p) {
  FrontGame* g = game_of(p);
  UiRoot* r = p.ui();
  if (!g || !r) return;
  if (g->selected_char() == 0xFF) {
    r->broadcast(kMsgBoxOne, 2, 0x47, 0);  // "Please choose a character."
    return;
  }
  if (g->zone_id() == -1) {
    r->broadcast(kMsgBoxOne, 2, 0x4A, 0);  // "Channel does not exist."
    return;
  }
  g->ui_sound(1);
  if (g->char_slot(g->selected_char()).exists) {
    g->enter_game();  // resets + CharSelectReq
    return;
  }
  r->broadcast(kMsgBoxOne, 2, 2, 0);
}

bool ZoneSelectPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  FrontGame* g = game_of(*this);
  const std::uint32_t id = src.control_id();
  if (g && ((id >= 0x28 && id <= 0x29) || (id >= 0x30 && id <= 0x39) || (id >= 0x40 && id <= 0x42))) {
    g->ui_sound(1);
  }
  if (id >= 2 && id <= 7) {
    const int i = static_cast<int>(id) - 2;
    if (g) g->set_zone_id(g->zone(zone_page() * 6 + i).id);
    for (std::uint32_t b : kChannelButtons) {
      if (auto* btn = find_by_id_as<Button>(b)) btn->set_state(Button::kNormal);
    }
    if (auto* btn = find_by_id_as<Button>(id)) btn->set_state(Button::kPush);
    enter_channel(*this);
    return true;
  }
  switch (id) {
    case 0x26:
      if (zone_page() != 0) {
        --zone_page();
        on_show();
      }
      return true;
    case 0x27:
      if (g && zone_page() < (g->zone_count() - 1) / 6) {
        ++zone_page();
        on_show();
      }
      return true;
    case 0x43:
      if (g) g->request_zone_list();
      return true;
    default:
      return (id >= 0x28 && id <= 0x42);
  }
}

// ---------------------------------------------------------------- FlCCharacter_Main_Menu

// button 7 hidden.
void CharMainMenuPanel::on_init() { child_visible(*this, 7, false); }

void CharMainMenuPanel::on_show() { zone_page() = 0; }

bool CharMainMenuPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  FrontGame* g = game_of(*this);
  UiRoot* r = ui();
  const std::uint32_t id = src.control_id();
  if (g && (id == 1 || id == 2 || id == 3 || id == 5 || id == 6)) g->ui_sound(2);
  switch (id) {
    case 1:  // Back: CheckOutReq once
      if (g) g->check_out();
      return true;
    case 2:  // Delete: "If you delete this character ... Delete character?"
      if (r) r->broadcast(kMsgBoxTwo, 2, 4, 0);
      return true;
    case 3:  // Create
      if (r && r->character_ui()) r->character_ui()->open_create();
      return true;
    case 5:
      exit_prompt(r);
      return true;
    case 6:  // Aquarium
      if (!g) return true;
      if (g->selected_char() == 0xFF) {
        if (r) r->broadcast(kMsgBoxOne, 2, 0x47, 0);
        return true;
      }
      g->enter_aquarium();
      return true;
    default:
      return false;
  }
}

// ---------------------------------------------------------------- FlCCharacter_Info_Frame

namespace {
constexpr std::uint32_t kInfoStatics[15] = {1, 2, 3, 8, 9, 0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19};
}

// statics frame 0; the unused 4th digits (0x11, 0x15, 0x19) hidden.
void CharInfoPanel::on_init() {
  for (std::uint32_t id : kInfoStatics) child_frame(*this, id, 0);
  for (std::uint32_t id : {0x11u, 0x15u, 0x19u}) child_visible(*this, id, false);
}

void CharInfoPanel::on_show() {
  bar_range(*this, 4, 0x32);
  bar_range(*this, 5, 100);
  bar_range(*this, 6, 500);
  bar_range(*this, 7, 300);
  for (std::uint32_t id : {4u, 5u, 6u, 7u}) bar(*this, id, 0);
  for (std::uint32_t id : kInfoStatics) child_frame(*this, id, 0);
  for (std::uint32_t id : {0x20u, 0x21u, 0x27u, 0x28u}) edit_text(*this, id, "");
}

// (the panel's draw, interface)
void CharInfoPanel::draw_state() {
  FrontGame* g = game_of(*this);
  if (!g) return;
  const int sel = g->selected_char();
  if (sel == 0xFF) return;
  const FrontCharView c = g->char_slot(sel);
  if (!c.exists) {
    for (std::uint32_t id : {4u, 5u, 6u, 7u}) bar(*this, id, 0);
    edit_text(*this, 0x20, "");
    edit_text(*this, 0x21, "");
    return;
  }
  edit_text(*this, 0x20, c.name_cp949 + "\r\n");          // "%s\r\n"
  edit_text(*this, 0x21, std::format("{}", c.level));
  // on LETxtData: TXTDATA PlayClass entry, NULL out of range.
  std::string grade = "(null)";
  if (UiRoot* r = ui(); r && r->data()) {
    const auto& names = r->data()->txt.list(data::TxtList::PlayClass);
    const int gi = c.grade - 1;
    if (gi >= 0 && gi < static_cast<int>(names.size())) grade = names[static_cast<std::size_t>(gi)];
  }
  edit_text(*this, 0x27, grade + "\n");                                // "%s\n"
  edit_text(*this, 0x28, std::format("{}\n", c.equip_capacity));       // "%d\n"
  // strength: 0, v/10, v%10
  int v = c.strength;
  child_frame(*this, 1, 0);
  child_frame(*this, 2, v / 10);
  child_frame(*this, 3, v % 10);
  bar(*this, 4, static_cast<std::uint32_t>(v));
  // luck: 100 -> "100", else 0, v/10, v%10
  v = c.luck;
  child_frame(*this, 8, v == 100 ? 1 : 0);
  child_frame(*this, 9, v == 100 ? 0 : v / 10);
  child_frame(*this, 0x10, v == 100 ? 0 : v % 10);
  bar(*this, 5, static_cast<std::uint32_t>(v));
  // focus power: v/100, (v/10)%10, v%10
  v = c.focus_power;
  child_frame(*this, 0x12, v / 100);
  child_frame(*this, 0x13, (v / 10) % 10);
  child_frame(*this, 0x14, v % 10);
  bar(*this, 6, static_cast<std::uint32_t>(v));
  // focus rate: same digits
  v = c.focus_rate;
  child_frame(*this, 0x16, v / 100);
  child_frame(*this, 0x17, (v / 10) % 10);
  child_frame(*this, 0x18, v % 10);
  bar(*this, 7, static_cast<std::uint32_t>(v));
}

bool CharInfoPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  int mode = -1;
  switch (src.control_id()) {
    case 0x22: mode = 3; break;  // << fast
    case 0x23: mode = 1; break;  // <
    case 0x24: mode = 0; break;  // pause
    case 0x25: mode = 2; break;  // >
    case 0x26: mode = 4; break;  // >> fast
    default: return false;
  }
  if (FrontGame* g = game_of(*this)) g->preview_rotation(mode);
  return true;
}

// ---------------------------------------------------------------- FlCCharacter_SysChat_Frame

// SetText(empty).
void CharSysChatPanel::on_show() { edit_text(*this, 1, ""); }

// ---------------------------------------------------------------- FlCCharCreateFrame

void CharCreateFramePanel::on_show() {
  edit_text(*this, 3, "");
  edit_text(*this, 4, "");
  name_.clear();  // 0x10 dwords
  if (Control* e = find_by_id(3)) page().set_focus(e);  // interface
}

bool CharCreateFramePanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  FrontGame* g = game_of(*this);
  const std::uint32_t id = src.control_id();
  if (g && (id == 1 || id == 2)) g->ui_sound(1);
  if (id == 1) {
    auto* edit = find_by_id_as<EditBox>(3);
    name_ = edit ? text::utf8_to_cp949(edit->text_utf8()) : std::string();
    if (name_.empty()) return true;
    const bool ok = char_name_chars_ok(name_) && !(g && g->name_filtered(name_));
    if (!ok) {
      if (UiRoot* r = ui()) r->broadcast(kMsgBoxOne, 2, 6, 0);  // "Invalid character name."
      edit_text(*this, 3, "");
      edit_text(*this, 4, "");
      return true;
    }
    if (g) g->create_character(name_, g->preview_selected() + 1);
    return true;
  }
  if (id == 2) {
    set_visible(false);  // interface
    return true;
  }
  return false;
}

// ---------------------------------------------------------------- registration

void register_front_panels() {
  auto reg = [](std::uint32_t tag, auto make) { register_panel(tag, make); };
  reg(0x2082201, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<ServerFramePanel>(p, n);
  });
  reg(0x2082203, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<ServerWaitPanel>(p, n);
  });
  reg(0x2082301, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CharSysChatPanel>(p, n);
  });
  reg(0x2082302, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<ZoneSelectPanel>(p, n);
  });
  reg(0x2082303, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CharacterChoicePanel>(p, n);
  });
  reg(0x2082305, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CharMainMenuPanel>(p, n);
  });
  reg(0x2082306, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CharInfoPanel>(p, n);
  });
  reg(0x2082603, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<CharCreateFramePanel>(p, n);
  });
}

}  // namespace fc::ui
