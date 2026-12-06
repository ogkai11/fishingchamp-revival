// What the world-side windows of phase LUI (quests L2, bait collection / cooking L3, cash shop,
// item use, lucky box, rename and the Kinyo/Sena unlock L5) need from the client. fl_2dui sits
// below fl_network, so the original's direct reads of FLQuestData, FLItemManager
// the cash globals and its Send* calls go through this interface;
// fl_main/lui_glue.* implements it over net::GameGlobals and the ported senders / client rules
// of fl_network/handlers/{quest,cook,cash}_handlers. One instance, reached through bridge().
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fc::ui::lui {

// One QUESTDATA row as the quest windows show it.
struct QuestRowView {
  int index = -1;           // row index (FLQuestData vector)
  int number = 0;           // QuestNumber
  std::string name_cp949;
  int req_level = 0;
  int req_grade = 0;        // (EM_GRADE_%03d.TGA index)
  std::array<int, 5> reward{};  // REWARDATA numbers
};

// The FLQuestPannel fields the frame reads (QuestClient in fl_network/handlers/quest_client.h).
struct QuestPanelView {
  bool open = false;
  int quest = 0;
  int index = -1;
  int mode = 0;             // 1 offer, 2 progress, 3 complete, 4 timed out
  int current = 0;
  std::string progress_cp949;
  int speech_quest = 0, speech_type = 0;  // FLCQuestBox
  bool hud = false;         // opened by the HUD Quest button (Give up on, Complete off)
  bool timer = false;       // FLCQuestTime running
  float timer_left = 0;     // FLCQuestTime
};

struct RewardView {
  std::string image;        // REWARDATA image, e.g. "Quest Money.tga"
  std::string text_cp949;   // REWARDATA text
};

// The pending temporary-inventory record (FLItemManager).
struct TempItemView {
  bool valid = false;
  std::int32_t key = 0;
  int count = 0;
};

// A stat-food bar (FLCBuffCookingFrame, GameGlobals::cash.stat_bars).
struct StatBarView {
  int steps = 0;
  float step_s = 0;
  float elapsed = 0;
};

class LuiBridge {
 public:
  virtual ~LuiBridge() = default;

  // ---- quests (FLQuestData / FLQuestPannel)
  virtual int quest_available_count() const = 0;
  virtual std::optional<QuestRowView> quest_available(int row) const = 0;
  virtual std::optional<QuestRowView> quest_row(int index) const = 0;
  virtual QuestPanelView quest_panel() const = 0;
  // SPEECHDATA lines of (quest, type) in line order.
  virtual std::vector<std::string> quest_speech(int quest, int type) const = 0;
  virtual std::optional<RewardView> quest_reward(int number) const = 0;  // REWARDATA
  virtual void quest_pick(int list_row) = 0;
  virtual void quest_button(int control_id) = 0;
  virtual void quest_close_all() = 0;
  virtual bool quest_time_left() const = 0;

  // ---- bait collection, cooking, temporary inventory
  // The bait-collection gauge (FLCBaitCollectionFrame): avatar counter, as
  // `done` of `total` BC002 loops; total 0 = not collecting.
  virtual void bait_progress(int& done, int& total) const = 0;
  // The cooking frame's gauge (net::CookingGauge) ticks here: the glue sends
  // FinishCookingReq and closes the frame. Returns the gauge value 0..100.
  virtual int cook_gauge_tick(float dt) = 0;
  virtual int cook_gauge_target() const = 0;
  virtual bool cook_gauge_active() const = 0;
  virtual TempItemView temp_item() const = 0;              // FLItemManager
  // command 2 (take) / 3 (discard). True when the record left the frame.
  virtual bool temp_take() = 0;
  virtual bool temp_discard() = 0;
  // OK of box 0x2089100 text 0xC7 ("Start cooking?").
  virtual void start_cooking_confirmed() = 0;
  // param 1 (a press on keep-net fish `slot`): the cooking gate; true = the
  // press was taken by cooking (box shown / refused), false = the normal pick.
  virtual bool fish_net_press(int slot) = 0;

  // ---- cash shop, item use, lucky box, rename
  virtual std::int64_t cash() const = 0;
  virtual std::int64_t gold() const = 0;
  virtual int cash_zone() const = 0;
  virtual bool cash_waiting() const = 0;
  virtual void cash_refresh() = 0;
  virtual void cash_buy(std::int32_t key, int column) = 0;
  virtual void cash_charge() = 0;                         // (offline: free cash)
  // (consumables page, right press on `slot`): renamer -> rename window, lucky
  // box -> LuckyBoxUsedStartReq, anything else ItemUseReq(key, 4, slot).
  virtual void use_consumable(int slot) = 0;
  virtual void lucky_box_finish() = 0;
  virtual void name_check(const std::string& name_cp949) = 0;
  virtual void change_name(const std::string& name_cp949) = 0;
  virtual int name_check_status() const = 0;              // last CharNameCheckReply (-1 none)
  virtual void name_check_reset() = 0;
  virtual std::string my_name_cp949() const = 0;
  virtual StatBarView stat_bar(int i) const = 0;          // 0..3
  virtual void stat_bars_tick(float dt) = 0;
  virtual bool special_active(int i) const = 0;           // 0..2 (ExpPower, PingPower, Shoestring)
  virtual std::uint32_t special_expiry(int i) const = 0;
  virtual void log(const std::string& line) = 0;
};

LuiBridge* bridge();
void set_bridge(LuiBridge* b);

}  // namespace fc::ui::lui
