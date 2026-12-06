// HUD on the REAL install (label "assets"): the word filters on ABUSE.TXT / CHATWORD.TXT and the
// in-game UI manager on GameInUI.mpd driven through a fake context (no renderer: the logic only).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "fl_2dui/managers/game_in_control.h"
#include "fl_2dui/panels/game_in_panels.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"

using namespace fc;
using namespace fc::ui;

namespace {

struct Env {
  assets::Vfs vfs;
  data::GameData data;
  Env() {
    const auto game = config::resolve_game_dir(std::nullopt, paths::exe_dir());
    std::string err;
    REQUIRE(vfs.mount(game.path, err));
    data::LoadLog lg;
    REQUIRE(data::load_game_data(vfs, data, lg));
  }
};

Env& env() {
  static Env e;
  return e;
}

class FakeContext final : public GameInContext {
 public:
  HudPlayer p;
  int hour = 14, minute = 37;
  bool time_changed = true;
  bool typing = false;
  bool seated = false;
  std::vector<std::pair<std::string, int>> sent;
  std::vector<std::pair<HudAction, int>> actions;
  int seed = 1;
  FakeContext() {
    p.name_cp949 = "Tester";
    p.level = 3;
    p.grade = 2;
    p.exp_progress = 55.0f;
    p.grade_exp = 250;
    p.hp = 70;
    p.hp_max = 100;
  }
  HudPlayer player() const override { return p; }
  int map_index() const override { return 6; }
  int server_slot() const override { return 0; }
  int zone_id() const override { return 0; }
  void game_time(int& h, int& m) const override { h = hour, m = minute; }
  bool take_game_time_changed() override {
    const bool was = time_changed;
    time_changed = false;
    return was;
  }
  int rand() override {  // MSVC LCG, seed 1
    seed = seed * 214013 + 2531011;
    return (seed >> 16) & 0x7FFF;
  }
  bool send_chat(std::string_view t, int type) override {
    sent.emplace_back(std::string(t), type);
    return true;
  }
  void set_chat_typing(bool on) override { typing = on; }
  bool chat_typing() const override { return typing; }
  bool avatar_seated() const override { return seated; }
  bool action(HudAction a, int arg) override {
    actions.emplace_back(a, arg);
    return true;
  }
  // quick slots (container 6): slot 1 holds an item
  std::vector<std::tuple<std::int32_t, int, int>> used;
  int quick_slot_count() const override { return 2; }
  HudItem quick_slot(int slot) const override {
    HudItem i;
    if (slot == 1) {
      i.key = 0x0B0101;
      i.count = 3;
    }
    return i;
  }
  bool use_item(std::int32_t key, int container, int slot) override {
    used.emplace_back(key, container, slot);
    return true;
  }
};

class FakeKeyboard final : public HudKeyboard {
 public:
  std::vector<int> down, pressed_once;
  bool is_down(int dik) override { return std::find(down.begin(), down.end(), dik) != down.end(); }
  bool pressed(int dik) override {
    auto it = std::find(pressed_once.begin(), pressed_once.end(), dik);
    if (it == pressed_once.end()) return false;
    pressed_once.erase(it);
    return true;
  }
};

std::string edit_utf8(Control* panel, std::uint32_t id) {
  auto* e = panel ? panel->find_by_id_as<EditBox>(id) : nullptr;
  return e ? e->text_utf8() : std::string("<none>");
}

int frame_of(Control* panel, std::uint32_t id) {
  Control* c = panel ? panel->find_by_id(id) : nullptr;
  return c ? c->frame() : -1;
}

struct Hud {
  UiRoot ui;
  FakeContext ctx;
  GameInControl* gi = nullptr;
  Hud() {
    UiRoot::Config cfg;
    cfg.vfs = &env().vfs;
    cfg.data = &env().data;
    std::string err;
    REQUIRE(ui.create(cfg, err));
    REQUIRE(ui.set_state_ui(std::make_unique<GameInControl>(ui, ctx), err));
    gi = dynamic_cast<GameInControl*>(ui.state_ui());
    REQUIRE(gi != nullptr);
  }
  Control* panel(std::uint32_t tag) const { return gi->page()->find_panel(tag); }
  void key(int vk) { ui.input(UiInput{UiInput::Kind::KeyDown, ui.cursor(), 0, vk, 0}); }
  void chr(wchar_t c) { ui.input(UiInput{UiInput::Kind::Char, ui.cursor(), 0, 0, c}); }
};

}  // namespace

TEST_CASE("assets.hud_word_filter: ABUSE.TXT and CHATWORD.TXT as the original reads them", "[assets]") {
  WordFilter f;
  std::string err;
  REQUIRE(f.load(env().vfs, err));
  REQUIRE(f.abuse_words().size() == 36);
  REQUIRE(f.abuse_words().back() == L"PUSS");  // the last line has no newline
  CHECK(f.is_abusive("fuck you"));
  CHECK(f.is_abusive("I am a bastard"));
  CHECK(f.is_abusive("RAPE"));
  CHECK_FALSE(f.is_abusive("SHIT"));     // 'S' run = Sex/SEX/S3X only
  CHECK_FALSE(f.is_abusive("shit"));     // 's' run = s3x only
  CHECK_FALSE(f.is_abusive("FUCKING"));  // 'F' run = Fuck only
  CHECK_FALSE(f.is_abusive("hello"));
  REQUIRE(f.chat_words().size() == 18);
  CHECK(f.chat_motion("hi") == 0x2F);
  CHECK(f.chat_motion("sorrow") == 0x31);
  CHECK_FALSE(f.chat_motion("sorry"));  // 's' run = "sorrow" only: "sorry" (motion 6) is never found
  CHECK_FALSE(f.chat_motion("sob"));
  CHECK(f.chat_motion("cry") == 0x31);
  CHECK_FALSE(f.chat_motion("surprised"));  // 9 bytes: never an emote
}

TEST_CASE("assets.hud_gamein: state-7 HUD panels, player box, clock", "[assets]") {
  Hud h;
  for (std::uint32_t tag : {gamein::kMainPanel, gamein::kBottom, gamein::kMyChaInfo, gamein::kGameTime, gamein::kMiniMap,
                            gamein::kChatList6, gamein::kChatEdit, gamein::kSystemChat}) {
    INFO(std::hex << tag);
    REQUIRE(h.panel(tag) != nullptr);
    CHECK(h.panel(tag)->visible());
  }
  CHECK_FALSE(h.panel(gamein::kChatList9)->visible());
  CHECK_FALSE(h.panel(gamein::kChatList13)->visible());
  CHECK(h.panel(gamein::kMainPanel)->screen_pos().x == 0x2b0);
  CHECK(h.panel(gamein::kGameTime)->screen_pos().x == 0x22c);
  CHECK(h.panel(gamein::kGameTime)->screen_pos().y == 0x2de);
  CHECK(h.gi->minimap_open());
  // FlCGameInMyChaInfo OnShow
  Control* info = h.panel(gamein::kMyChaInfo);
  CHECK(edit_utf8(info, 5) == "The Sanctuary 1");
  CHECK(edit_utf8(info, 9) == "LV.3\n");
  CHECK(edit_utf8(info, 8) == "250/400\n");
  CHECK(edit_utf8(info, 7).empty());
  CHECK(frame_of(info, 1) == 0);
  CHECK(frame_of(info, 2) == 5);
  CHECK(frame_of(info, 3) == 5);
  auto* bar = info->find_by_id_as<ProgressBar>(4);
  REQUIRE(bar);
  CHECK(bar->value() == 55);
  CHECK(bar->range_max() == 100);
  auto* hp = info->find_by_id_as<ProgressBar>(0x20);
  REQUIRE(hp);
  CHECK(hp->value() == 70);
  CHECK(hp->range_max() == 100);
  // FlCGameInTime OnShow: 14 h -> "02", PM
  Control* clock = h.panel(gamein::kGameTime);
  CHECK(frame_of(clock, 1) == 0);
  CHECK(frame_of(clock, 2) == 2);
  CHECK(frame_of(clock, 5) == 1);
  // the main panel's minimap button is "disabled" while the minimap is open
  auto* mm_button = h.panel(gamein::kMainPanel)->find_by_id_as<Button>(1);
  REQUIRE(mm_button);
  CHECK(mm_button->state() == Button::kDisable);
  // the chat tab bar moves with the window size
  Control* bottom = h.panel(gamein::kBottom);
  CHECK(bottom->find_by_id(0x101)->pos().y == -144);
  h.gi->set_chat_size(2);
  CHECK(bottom->find_by_id(0x101)->pos().y == -233);
  CHECK(bottom->find_by_id(0x11)->pos().y == -230);
  CHECK(h.panel(gamein::kChatList13)->visible());
  CHECK_FALSE(h.panel(gamein::kChatList6)->visible());
}

TEST_CASE("assets.hud_gamein: chat typing, send, echo, filter, emotes", "[assets]") {
  Hud h;
  auto* edit_panel = dynamic_cast<ChatEditPanel*>(h.panel(gamein::kChatEdit));
  REQUIRE(edit_panel);
  REQUIRE(h.gi->chat_input_shown());
  // Enter: typing mode (focus)
  h.chr(13);
  h.ui.update(0.016f);
  CHECK(h.ctx.typing);
  REQUIRE(edit_panel->edit());
  edit_panel->edit()->insert(L"hello");
  h.chr(13);  // the edit box fires its click
  REQUIRE(h.ctx.sent.size() == 1);
  CHECK(h.ctx.sent[0].first == "hello");
  CHECK(h.ctx.sent[0].second == 0);
  CHECK(edit_panel->edit()->text().empty());
  h.ui.update(0.016f);
  CHECK(h.ctx.typing);  // still typing after a sent line
  // the world's echo (ChatNotify)
  h.gi->on_chat_notify(1001, "Tester", "hello", 0);
  REQUIRE(h.gi->chat_log().lines(0).size() == 1);
  CHECK(h.gi->chat_log().lines(0).back().text_cp949 == "Tester : hello");
  // a filtered line goes out as a FILTERINGMESSAGE line minus its last character
  edit_panel->edit()->insert(L"fuck you");
  h.chr(13);
  REQUIRE(h.ctx.sent.size() == 2);
  const auto& filt = env().data.filtering.entries;
  bool from_list = false;
  for (const auto& e : filt) {
    if (!e.empty() && e.substr(0, e.size() - 1) == h.ctx.sent[1].first) from_list = true;
  }
  CHECK(from_list);
  // an emote word while standing: type 10 (0x2F)
  edit_panel->edit()->insert(L"hi");
  h.chr(13);
  REQUIRE(h.ctx.sent.size() == 3);
  CHECK(h.ctx.sent[2].second == 10);
  // the same while seated: a normal line
  h.ctx.seated = true;
  edit_panel->edit()->insert(L"hi");
  h.chr(13);
  CHECK(h.ctx.sent[3].second == 0);
  // an empty Enter ends the typing mode
  h.chr(13);
  h.ui.update(0.016f);
  CHECK_FALSE(h.ctx.typing);
  // a system line goes to the current tab (orange)
  h.gi->system_line("note");
  CHECK(h.gi->chat_log().lines(0).back().type == 100);
}

TEST_CASE("assets.hud_gamein: hot-key help, exit prompt, minimap toggle", "[assets]") {
  Hud h;
  FakeKeyboard kb;
  kb.down = {0x23};  // H held
  h.gi->hotkeys(kb);
  CHECK(h.ui.common().popups().current() == 2);
  Panel* hot = h.ui.common().popups().page() ? h.ui.common().popups().page()->find_panel(gamein::kHotKeyFrame) : nullptr;
  REQUIRE(hot);
  CHECK(hot->visible());
  CHECK(hot->screen_pos().x == 0x2c);
  CHECK(hot->screen_pos().y == 0x9a);
  CHECK(h.ui.popup_up() == 1);
  kb.down.clear();
  kb.pressed_once = {0x23};  // released
  h.gi->hotkeys(kb);
  CHECK(h.ui.common().popups().current() == 0);
  // Escape: the popup flag swallows one, then the exit prompt at (14, 231), then it closes
  h.key(0x1B);
  CHECK(h.ui.popup_up() == 0);
  Panel* menu = h.ui.common().page()->find_panel(gamein::kGameSystemMenu);
  REQUIRE(menu);
  CHECK_FALSE(menu->visible());
  h.key(0x1B);
  CHECK(menu->visible());
  CHECK(menu->screen_pos().x == 0xe);
  CHECK(menu->screen_pos().y == 0xe7);
  h.key(0x1B);
  CHECK_FALSE(menu->visible());
  // Tab: the minimap closes and opens again
  h.chr(9);
  CHECK_FALSE(h.gi->minimap_open());
  CHECK_FALSE(h.panel(gamein::kMiniMap)->visible());
  CHECK(h.panel(gamein::kMainPanel)->find_by_id_as<Button>(1)->state() == Button::kNormal);
  h.chr(9);
  CHECK(h.gi->minimap_open());
  // typing blocks the letter hotkeys, not F1/F2. I = the clothes page of the inventory (G5UI's
  // item UI); T = tournament (a context action)
  Control* inventory = h.panel(0x2082113);
  REQUIRE(inventory);
  CHECK_FALSE(inventory->visible());
  h.ctx.typing = true;
  kb.pressed_once = {0x17, 0x14};  // I, T
  h.gi->hotkeys(kb);
  CHECK_FALSE(inventory->visible());
  CHECK(h.ctx.actions.empty());
  h.ctx.typing = false;
  kb.pressed_once = {0x17, 0x14};
  h.gi->hotkeys(kb);
  CHECK(inventory->visible());
  REQUIRE(h.ctx.actions.size() == 1);
  CHECK(h.ctx.actions[0].first == HudAction::kTournament);
  // F1 (empty slot 0) sends nothing, F2 uses quick slot 1
  // also while typing
  h.ctx.typing = true;
  kb.pressed_once = {0x3B, 0x3C};
  h.gi->hotkeys(kb);
  REQUIRE(h.ctx.used.size() == 1);
  CHECK(std::get<0>(h.ctx.used[0]) == 0x0B0101);
  CHECK(std::get<1>(h.ctx.used[0]) == 6);
  CHECK(std::get<2>(h.ctx.used[0]) == 1);
}
