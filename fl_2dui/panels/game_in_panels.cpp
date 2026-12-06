#include "fl_2dui/panels/game_in_panels.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "engine/core/text.h"
#include "fl_2dui/managers/chat_log.h"
#include "fl_2dui/managers/game_in_control.h"
#include "fl_2dui/panels/system_menu.h"
#include "fl_2dui/panels/options_panel.h"
#include "fl_2dui/text_renderer.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"

namespace fc::ui {

namespace {
// (ftol): truncation toward zero of the x87 value.
int ftol(double v) { return static_cast<int>(v); }

void frame_of(Control& panel, std::uint32_t id, int frame) {
  if (Control* c = panel.find_by_id(id)) c->set_frame(frame);  // MResource2DInfo
}

void edit_text(Control& panel, std::uint32_t id, std::string_view cp949) {
  if (auto* e = panel.find_by_id_as<EditBox>(id)) e->set_text_cp949(cp949);
}

// TXTDATA list entry (LETxtData: NULL past the count -> empty here).
std::string_view txt_entry(const UiRoot* r, data::TxtList list, int i) {
  if (!r || !r->data() || i < 0) return {};
  const auto& l = r->data()->txt.list(list);
  return i < static_cast<int>(l.size()) ? std::string_view(l[static_cast<std::size_t>(i)]) : std::string_view();
}

// table: the exp a grade needs (12 entries; entry 0 holds the bits of 50.0f).
constexpr std::array<std::int32_t, 12> kGradeExp = {1112014848, 100, 400, 800, 1600, 3200,
                                                    6400, 12800, 32000, 80000, 240000, 720000};
}  // namespace

GameInControl* GameInPanel::gi() const {
  UiRoot* r = ui();
  return r ? dynamic_cast<GameInControl*>(r->state_ui()) : nullptr;
}

// ---------------------------------------------------------------- FlCMainPannel

void MainPanel::on_init() {
  if (UiRoot* r = ui()) r->box_mode() = 0;
  minimap_ = find_by_id_as<Button>(1);
  help_ = find_by_id_as<Button>(2);
  if (minimap_) minimap_->set_state(Button::kDisable);
}

bool MainPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick) return false;
  GameInControl* g = gi();
  UiRoot* r = ui();
  const std::uint32_t id = src.control_id();
  if (id == 1 || id == 2) {
    if (g) g->log("sound 2 (button)");
  }
  if (id == 1) {
    if (r && !(g && g->ctx().avatar_blocks_minimap())) r->broadcast(gamein::kMiniMap, 2, 0, 0);
    return true;
  }
  if (id == 2 && r) {
    CommonPopups& p = r->common().popups();
    if (p.current() == 4) {
      r->broadcast(gamein::kFishingOnHelp, 1, 0, 0);
    } else if (p.load(4)) {
      r->broadcast(gamein::kFishingOnHelp, 2, 0, 0);
    }
    return true;
  }
  return false;
}

// ---------------------------------------------------------------- FlCMainPannelBottom

Control* BottomPanel::by_id(std::uint32_t id) const { return const_cast<BottomPanel*>(this)->find_by_id(id); }

// children by id; 6, 7, 8 disabled.
void BottomPanel::on_init() {
  for (std::uint32_t id : {6u, 7u, 8u}) {
    if (Control* c = by_id(id)) c->set_enabled(false);
  }
}

void BottomPanel::on_show() {
  for (std::uint32_t id : {5u, 6u, 7u, 8u, 0x17u, 4u, 1u, 2u, 3u, 0x10u, 0x11u, 0x12u, 0x13u, 0x14u, 0x18u, 0x15u,
                           0x16u}) {
    if (Control* c = by_id(id)) c->set_enabled(true);
  }
  for (std::uint32_t id : {7u, 8u}) {
    if (Control* c = by_id(id)) c->set_enabled(false);
  }
  if (GameInControl* g = gi()) layout_chat(g->chat_size());
}

// the chat window for and the y of the chat buttons (2, 3, tabs
// 0x10..0x14) and the tab bar (0x101), parent-relative.
void BottomPanel::layout_chat(int size) {
  UiRoot* r = ui();
  if (!r) return;
  static constexpr std::uint32_t kLists[3] = {gamein::kChatList6, gamein::kChatList9, gamein::kChatList13};
  static constexpr int kButtonY[4] = {-141, -172, -230, -49};  // 0xFFFFFF73, 0x..54, 0x..1A, 0x..CF
  static constexpr int kBarY[4] = {-144, -175, -233, -52};     // 0xFFFFFF70, 0x..51, 0x..17, 0x..CC
  if (size < 0 || size > 3) return;
  for (int i = 0; i < 3; ++i) {
    if (i != size) r->broadcast(kLists[i], 1, 0, 0);
  }
  if (size < 3) r->broadcast(kLists[size], 2, 0, 0);
  for (std::uint32_t id : {2u, 3u, 0x10u, 0x11u, 0x12u, 0x13u, 0x14u}) {
    if (Control* c = by_id(id)) c->set_pos(c->pos().x, kButtonY[size]);  // GetPos, SetPos
  }
  if (Control* bar = by_id(0x101)) bar->set_pos(bar->pos().x, kBarY[size]);
}

// the quick-slot cooldown (not below 0).
void BottomPanel::tick(float dt) {
  if (GameInControl* g = gi()) {
    float& cd = g->item_cooldown();
    cd -= dt;
    if (cd < 0.0f) cd = 0.0f;
  }
}

bool BottomPanel::handle(Control& src, std::uint32_t event) {
  GameInControl* g = gi();
  UiRoot* r = ui();
  if (r && !g && event == kEventClick) {  // under G5UI's stand-in manager: its item buttons only
    switch (src.control_id()) {
      case 5: return item_action(*r, HudAction::kOpenShop, 0);
      case 6: return item_action(*r, HudAction::kOpenCashShop, 0);
      case 0x15: return item_action(*r, HudAction::kInventoryPage, 1);
      case 0x16: return item_action(*r, HudAction::kKeepNetToggle, 0);
      default: return false;
    }
  }
  if (!g || !r) return false;
  const std::uint32_t id = src.control_id();
  if (id >= 0x20 && id < 0x25) {  // quick slots F1..F5 (no trade window)
    const int slot = static_cast<int>(id) - 0x20;
    if (event == 5) g->use_quick_slot(slot);
    else if (event == kEventClick || event == 2) g->action(HudAction::kQuickSlotPick, slot);
  }
  if (event != kEventClick && event != 2) return false;
  switch (id) {
    case 1: case 5: case 6: case 0x15: case 0x16: case 0x17:
      g->log("sound 1 (button)");
      break;
    default: break;
  }
  switch (id) {
    case 1: g->action(HudAction::kFriendsToggle, 0); return true;
    case 2: g->set_chat_size(3); return true;                                // hide the chat window
    case 3: g->set_chat_size(g->chat_size() + 1 == 4 ? 0 : g->chat_size() + 1); return true;
    case 4:
      if (g->ctx().avatar_seated()) g->action(HudAction::kStandUp, 0);  // RiseChair (G3)
      return true;
    case 5: g->action(HudAction::kOpenShop, 0); return true;
    case 6: g->action(HudAction::kOpenCashShop, 0); return true;
    case 7:
    case 8: r->broadcast(gamein::kInfoBox, 2, 0x43, 0); return true;     // "not available yet" box
    case 0x10: g->set_chat_tab(3); return true;  // MainGame
    case 0x11: g->set_chat_tab(0); return true;
    case 0x12: g->set_chat_tab(1); return true;
    case 0x13: g->set_chat_tab(8); return true;
    case 0x14: g->set_chat_tab(4); return true;
    case 0x15: g->action(HudAction::kInventoryPage, 1); return true;  // MainPannel
    case 0x16: g->action(HudAction::kKeepNetToggle, 0); return true;
    case 0x17: {  // MENU: the state-7 exit prompt
      if (r->popup_up() != 0) r->common().popups().release();
      if (g->ctx().avatar_busy()) {
        g->system_line(r->gamein_raw(0x42));  // (GAMEINMESSAGE 0x42)
        return true;
      }
      if (r->box_mode() == 0) {
        if (g->ctx().avatar_flag_100()) return true;
        r->set_exit_pos(gamein::kGameSystemMenu, {0xe, 0xe7});
        r->broadcast(gamein::kGameSystemMenu, 2, 0, 0);
      } else {
        r->broadcast(gamein::kGameSystemMenu, 1, 0, 0);
      }
      return true;
    }
    case 0x18: g->action(HudAction::kQuest, 0); return true;
    default: return false;
  }
}

const render::Texture* BottomPanel::icon(const std::string& name) {
  auto it = icons_.find(name);
  if (it == icons_.end()) {
    render::Texture t;
    if (UiRoot* r = ui()) load_archive_texture(*r, kArchiveItemIcon, name, t);
    it = icons_.emplace(name, std::move(t)).first;
  }
  return it->second.valid() ? &it->second : nullptr;
}

void BottomPanel::draw(UiRenderer& r, int ox, int oy) {
  GameInControl* g = gi();
  if (g && visible()) {
    // chat tab buttons: the current tab's button pushed (SetState)
    static constexpr std::pair<std::uint32_t, int> kTabButtons[] = {{0x10, 3}, {0x11, 0}, {0x12, 1}, {0x13, 8}, {0x14, 4}};
    for (const auto& [id, tab] : kTabButtons) {
      if (auto* b = find_by_id_as<Button>(id)) b->set_state(tab == g->chat_tab() ? Button::kPush : Button::kNormal);
    }
  }
  Panel::draw(r, ox, oy);
  if (!g || !visible()) return;
  // quick-slot icons at the radios 0x20.., 32x32, count "%d" when > 1
  const int n = std::min(5, g->ctx().quick_slot_count());
  for (int slot = 0; slot < n; ++slot) {
    const HudItem item = g->ctx().quick_slot(slot);
    Control* radio = by_id(0x20 + static_cast<std::uint32_t>(slot));
    if (item.key == 0 || !radio) continue;
    const Point p = radio->screen_pos();
    const render::Texture* tex = item.icon.empty() ? nullptr : icon(item.icon);
    if (item.item_category == 4 && g->item_cooldown() != 0.0f) {
      // the cooldown overlay (0x4C4F..: a darkened part of the icon) is not ported (A-HUD-09)
      if (tex) r.draw(*tex, p.x, p.y, 0xFF808080);
      continue;
    }
    if (tex) r.draw(*tex, p.x, p.y);
    if (item.count > 1) {
      if (GdiFont* f = page().default_font()) {
        const std::wstring s = std::to_wstring(item.count);
        f->draw(r, p.x + 0x14, p.y - 5, s, 0xFFFFFFFF, Rect{p.x + 0x14, p.y - 5, p.x + 0x14 + 10, p.y + 5});
      }
    }
  }
  // "out of sit" (4) is enabled only while the avatar is seated
  if (Control* stand = by_id(4)) stand->set_enabled(g->ctx().avatar_seated());
}

// ---------------------------------------------------------------- FlCGameInMyChaInfo

// exp bar range 100; digits frame 0.
void MyChaInfoPanel::on_init() {
  if (auto* bar = find_by_id_as<ProgressBar>(4)) bar->set_range_max(100);
  for (std::uint32_t id : {1u, 2u, 3u}) frame_of(*this, id, 0);
}

void MyChaInfoPanel::on_show() {
  GameInControl* g = gi();
  UiRoot* r = ui();
  if (!g || !r) return;
  const HudPlayer p = g->ctx().player();
  // 5: "%s %d": TXTDATA ;MapName, zone + 1
  const std::string_view map = txt_entry(r, data::TxtList::MapName, g->ctx().server_slot());
  edit_text(*this, 5, std::format("{} {}", map, g->ctx().zone_id() + 1));
  // exp percentage digits and bar
  const int pct = ftol(p.exp_progress);
  int d1 = 0, d2 = 0, d3 = 0;
  if (pct == 100) {
    d1 = 1;
  } else {
    d2 = ftol(static_cast<double>(p.exp_progress) * static_cast<double>(0.1f));
    d3 = ftol(p.exp_progress) % 10;
  }
  frame_of(*this, 1, d1);
  frame_of(*this, 2, d2);
  frame_of(*this, 3, d3);
  if (auto* bar = find_by_id_as<ProgressBar>(4)) {
    bar->set_range_max(100);
    bar->set_value(static_cast<std::uint32_t>(pct));
  }
  // 9: "%s%d\n" "LV."
  edit_text(*this, 9, std::format("LV.{}\n", p.level & 0xFF));
  // 8: "%d/%d\n" grade exp / table [grade]
  const int grade = p.grade & 0xFF;
  const std::int32_t need = grade < static_cast<int>(kGradeExp.size()) ? kGradeExp[static_cast<std::size_t>(grade)] : 0;
  edit_text(*this, 8, std::format("{}/{}\n", static_cast<std::int32_t>(p.grade_exp), need));
  // 6: "%s\n" TXTDATA ;PlayClass[grade - 1]
  edit_text(*this, 6, std::string(txt_entry(r, data::TxtList::PlayClass, grade - 1)) + "\n");
  // 7: the PC-bang mark (STRINGDATA 0x30) when LoginReply has bit 0
  edit_text(*this, 7, g->ctx().pc_bang() ? r->string_text(0x30) : std::string_view());
  // HP bar
  if (auto* hp = find_by_id_as<ProgressBar>(0x20)) {
    hp->set_range_max(static_cast<std::uint32_t>(p.hp_max));
    hp->set_value(static_cast<std::uint32_t>(p.hp));
  }
}

// the base draw first, then the HP bar (so a change shows on the next frame).
void MyChaInfoPanel::draw(UiRenderer& r, int ox, int oy) {
  Panel::draw(r, ox, oy);
  if (GameInControl* g = gi()) {
    if (auto* hp = find_by_id_as<ProgressBar>(0x20)) {
      const HudPlayer p = g->ctx().player();
      hp->set_range_max(static_cast<std::uint32_t>(p.hp_max));
      hp->set_value(static_cast<std::uint32_t>(p.hp));
    }
  }
}

bool MyChaInfoPanel::handle(Control& src, std::uint32_t event) {
  UiRoot* r = ui();
  if (event != kEventClick || !r) return false;
  const std::uint32_t id = src.control_id();
  if (id != 0x10 && id != 0x11) return false;
  // 0x10 -> grade info 0x2082530 (level info hidden), 0x11 -> level info 0x2082520 (grade info
  // hidden); popup 3 = LEVEL_GRADE_INFO.mpd, loaded first when another popup is up
  CommonPopups& p = r->common().popups();
  const std::uint32_t show = id == 0x10 ? gamein::kGradeInfo : gamein::kLevelInfo;
  const std::uint32_t other = id == 0x10 ? gamein::kLevelInfo : gamein::kGradeInfo;
  if (p.current() == 3) {
    r->broadcast(other, 1, 0, 0);
  } else if (!p.load(3)) {
    return true;
  }
  r->broadcast(show, 2, 0, 0);
  return true;
}

// ---------------------------------------------------------------- FlCGameInTime

namespace {
void set_clock(Control& panel, int hour, bool minutes_zero) {
  const int h12 = hour < 13 ? hour : hour - 12;  // (byte)hour < 0xD
  frame_of(panel, 1, h12 / 10);
  frame_of(panel, 2, h12 % 10);
  if (minutes_zero) {
    frame_of(panel, 3, 0);
    frame_of(panel, 4, 0);
  }
  frame_of(panel, 5, hour > 12 ? 1 : 0);  // AMPM: 0xC < hour -> frame 1
}
}  // namespace

void GameTimePanel::on_show() {
  GameInControl* g = gi();
  if (!g) return;
  int h = 0, m = 0;
  g->ctx().game_time(h, m);
  set_clock(*this, h & 0xFF, false);
}

void GameTimePanel::draw(UiRenderer& r, int ox, int oy) {
  if (GameInControl* g = gi(); g && g->ctx().take_game_time_changed()) {
    int h = 0, m = 0;
    g->ctx().game_time(h, m);
    set_clock(*this, h & 0xFF, true);  // minute digits 0 (0)
  }
  Panel::draw(r, ox, oy);
}

// ---------------------------------------------------------------- FlCGameInMiniMap

namespace {
Button* main_panel_minimap_button(Panel& any) {
  auto* mp = dynamic_cast<MainPanel*>(any.page().find_panel(gamein::kMainPanel));
  return mp ? mp->minimap_button() : nullptr;
}
}  // namespace

void MiniMapPanel::on_show() {
  if (GameInControl* g = gi()) g->set_minimap_open(true);  // MainGame (FLMiniMap)
  if (Button* b = main_panel_minimap_button(*this)) b->set_state(Button::kDisable);
}

void MiniMapPanel::close() {
  if (GameInControl* g = gi()) g->set_minimap_open(false);
  set_visible(false);
  shown = 0;
  if (Button* b = main_panel_minimap_button(*this)) b->set_state(Button::kNormal);
}

bool MiniMapPanel::handle(Control& src, std::uint32_t event) {
  if (event == kEventClick && src.control_id() == 1) {
    close();
    return true;
  }
  return false;
}

// ---------------------------------------------------------------- chat list boxes

// FlCChatListBox6/9/13 (0x2070001/2/3, ctor...): an MListBox whose rows come from the
// chat log of a tab (cell callback: "%s" of the record text, colour by the line type).
class ChatListBox : public ListBox {
 public:
  using ListBox::ListBox;
  void set_source(const ChatLog* log, int tab) {
    log_ = log;
    tab_ = tab;
  }
  int line_count() const { return log_ ? static_cast<int>(log_->lines(tab_).size()) : 0; }
  void draw(UiRenderer& r, int ox, int oy) override {
    if (!visible()) return;
    const int sx = ox + x_, sy = oy + y_;
    draw_image(r, sx, sy);
    if (log_ && !columns().empty()) {
      const Column& col = columns().front();
      GdiFont* f = page_.font(col.resource);
      if (!f) f = page_.default_font();
      const auto& lines = log_->lines(tab_);
      for (int row = 0; row < row_count() && f; ++row) {
        const int i = top() + row;
        if (i < 0 || i >= static_cast<int>(lines.size())) break;
        const ChatLine& l = lines[static_cast<std::size_t>(i)];
        const Rect cell{sx + col.x, sy + row * row_height(), sx + col.x + col.width, sy + (row + 1) * row_height()};
        f->draw(r, cell.left, cell.top, cp949_to_wide(l.text_cp949), ChatLog::row_color(tab_, l.type, 0xFFFFFFFF), cell);
      }
    }
    draw_children(r, sx, sy);
  }

 private:
  const ChatLog* log_ = nullptr;
  int tab_ = 0;
};

// FlCSysTemChatListBox (0x2070004, ctor; cell callback): the system log (tab
// 3); only type-3 lines have text, in 0xFFFFFF71.
class SystemChatListBox : public ListBox {
 public:
  using ListBox::ListBox;
  void set_source(const ChatLog* log) { log_ = log; }
  int line_count() const { return log_ ? static_cast<int>(log_->lines(3).size()) : 0; }
  void draw(UiRenderer& r, int ox, int oy) override {
    if (!visible()) return;
    const int sx = ox + x_, sy = oy + y_;
    if (log_ && !columns().empty()) {
      const Column& col = columns().front();
      GdiFont* f = page_.font(col.resource);
      if (!f) f = page_.default_font();
      const auto& lines = log_->lines(3);
      for (int row = 0; row < row_count() && f; ++row) {
        const int i = top() + row;
        if (i < 0 || i >= static_cast<int>(lines.size())) break;
        const ChatLine& l = lines[static_cast<std::size_t>(i)];
        if (l.type != 3) continue;
        const Rect cell{sx + col.x, sy + row * row_height(), sx + col.x + col.width, sy + (row + 1) * row_height()};
        f->draw(r, cell.left, cell.top, cp949_to_wide(l.text_cp949), 0xFFFFFF71, cell);
      }
    }
    draw_children(r, sx, sy);
  }

 private:
  const ChatLog* log_ = nullptr;
};

// ---------------------------------------------------------------- chat windows

// the list box child (class), top line 0.
void ChatListPanel::on_init() {
  list_ = nullptr;
  for (auto& c : children()) {
    if (auto* l = dynamic_cast<ChatListBox*>(c.get())) list_ = l;
  }
  if (list_) list_->set_top(0);
}

// set the rows, show the last ones.
void ChatListPanel::set_lines(const ChatLog* log, int tab) {
  if (!list_) return;
  list_->set_source(log, tab);
  const int n = list_->line_count();
  list_->set_top(std::max(0, n - list_->row_count()));
}

// ---------------------------------------------------------------- FlCChattingEditPannel

void ChatEditPanel::on_init() {
  edit_ = find_by_id_as<EditBox>(1);
  if (edit_) {
    // ImmSetConversionStatus(IME_CMODE_NATIVE = 1): the IME is not emulated
    edit_->set_text(L"");
    edit_->set_flag(flag::kReadOnly, true);
  }
}

void ChatEditPanel::tick(float) {
  GameInControl* g = gi();
  if (!g || !visible() || !edit_) return;
  g->ctx().set_chat_typing(page().focus() == edit_);
}

bool ChatEditPanel::handle(Control& src, std::uint32_t event) {
  if (event != kEventClick || src.control_id() != 1 || !edit_) return false;
  if (GameInControl* g = gi()) {
    const std::string text = text::utf8_to_cp949(edit_->text_utf8());
    if (!g->submit_chat(text)) empty_submit = true;
    edit_->set_text(L"");                              // the text is reset to ""
  }
  return true;
}

void ChatEditPanel::set_editable(bool on) {
  if (!edit_) return;
  if (!on) {
    edit_->set_text(L"");
    if (GameInControl* g = gi()) g->ctx().set_chat_typing(false);
    edit_->set_flag(flag::kReadOnly, true);
    unfocus();
  } else {
    edit_->set_flag(flag::kReadOnly, false);
  }
}

void ChatEditPanel::focus() {
  if (edit_) page().set_focus(edit_);
}

void ChatEditPanel::unfocus() {
  if (edit_ && page().focus() == edit_) page().set_focus(nullptr);
}

// ---------------------------------------------------------------- FlCSystemChattingPannel

void SystemChatPanel::on_init() {
  list_ = nullptr;
  for (auto& c : children()) {
    if (auto* l = dynamic_cast<SystemChatListBox*>(c.get())) list_ = l;
  }
  if (list_) list_->set_flag(flag::kReadOnly, true);
  alarm_on_ = false;
}

void SystemChatPanel::set_lines(const ChatLog* log) {
  if (!list_) return;
  list_->set_source(log);
  list_->set_top(std::max(0, list_->line_count() - list_->row_count()));
}

// (the tip branch; server notices, are not sent offline)
void SystemChatPanel::tick(float dt) {
  GameInControl* g = gi();
  UiRoot* r = ui();
  if (!g || !r || !visible()) return;
  if (!alarm_on_) {  // LeCAlarm::Set(10.0, 0)
    alarm_on_ = true;
    alarm_s_ = 0.0f;
  }
  alarm_s_ += dt;
  if (alarm_s_ >= 10.0f) {  // LeCAlarm::Alarm: rings once, then is re-armed on the next tick
    alarm_on_ = false;
    g->chat_log().clear(3);
    const int id = 0x89 + g->ctx().rand() % 0x3B;
    g->chat_log().add(3, r->gamein_raw(id), g->chat_tab());  // "%s" of GAMEINMESSAGE[id], type 3
    r->broadcast(gamein::kSystemChat, 5, 0, 0);
  }
  if ((g->ctx().player().level & 0xFF) > 10) {
    g->chat_log().clear(3);
    r->broadcast(gamein::kSystemChat, 1, 0, 0);
  }
}

// ---------------------------------------------------------------- FlCGameSystemMenu

bool GameSystemMenuPanel::handle(Control& src, std::uint32_t event) {
  UiRoot* r = ui();
  if (event != kEventClick || !r) return false;
  const std::uint32_t id = src.control_id();
  auto* g = dynamic_cast<GameInControl*>(r->state_ui());
  if (id >= 1 && id <= 0x11) {
    r->broadcast(gamein::kGameSystemMenu, 1, 0, 0);
    if (g) g->log("sound 1 (button)");
  }
  if (g && g->ctx().avatar_seated() && id > 9 && id < 0xe) {
    g->system_line(r->gamein_raw(0x6B));  // "This can not be done while sitting."
    set_visible(false);
    return true;
  }
  auto act = [&](HudAction a, int arg) {
    if (g) g->action(a, arg);
  };
  switch (id) {
    case 1: act(HudAction::kInventoryPage, 1); break;  // MainPannel
    case 2: act(HudAction::kInventoryPage, 2); break;
    case 3: act(HudAction::kInventoryPage, 4); break;
    case 4: act(HudAction::kKeepNetToggle, 0); break;
    case 5: act(HudAction::kCharacterInfo, 0); break;
    case 6:
      if (g) g->toggle_album();
      break;
    case 7: act(HudAction::kTournament, 0); break;
    case 8: act(HudAction::kFishingPoleOption, 0); break;
    case 9: act(HudAction::kOpenCashShop, 0); break;
    case 10: act(HudAction::kOpenShop, 0); break;
    case 0xb: system_map_select(*r); break;            // map select (FIX2)
    case 0xc: system_aquarium(*r); break;              // aquarium (FIX2)
    case 0xd: system_char_select(*r); break;           // character select (FIX2)
    case 0xe:
      r->broadcast(0x2089901, 1, 0, 0);
      system_options(*r);
      break;
    case 0xf:
      r->broadcast(0x2089901, 1, 0, 0);
      r->broadcast(0x2089100, 2, 0x37, 0);
      break;
    default: break;
  }
  return id >= 1 && id <= 0x11;
}

// ---------------------------------------------------------------- registration

void register_game_in_panel_classes() {
  static bool done = false;
  if (done) return;
  done = true;
  register_panel(gamein::kMainPanel, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<MainPanel>(p, n);
  });
  register_panel(gamein::kBottom, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<BottomPanel>(p, n);
  });
  register_panel(gamein::kMyChaInfo, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<MyChaInfoPanel>(p, n);
  });
  register_panel(gamein::kGameTime, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<GameTimePanel>(p, n);
  });
  register_panel(gamein::kMiniMap, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<MiniMapPanel>(p, n);
  });
  for (std::uint32_t t : {gamein::kChatList6, gamein::kChatList9, gamein::kChatList13}) {
    register_panel(t, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
      return std::make_unique<ChatListPanel>(p, n);
    });
  }
  register_panel(gamein::kChatEdit, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<ChatEditPanel>(p, n);
  });
  register_panel(gamein::kSystemChat, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<SystemChatPanel>(p, n);
  });
  for (std::uint32_t t : {0x2070001u, 0x2070002u, 0x2070003u}) {  // FlCChatListBox6 / 9 / 13
    register_control(t, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Control> {
      return std::make_unique<ChatListBox>(p, n);
    });
  }
  register_control(0x2070004, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Control> {
    return std::make_unique<SystemChatListBox>(p, n);
  });
  register_panel(gamein::kGameSystemMenu, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> {
    return std::make_unique<GameSystemMenuPanel>(p, n);
  });
}

}  // namespace fc::ui
