// L4c on the REAL install (label "assets"): the tournament frames of GameInUI.mpd built as the
// ported panels (fl_2dui/panels/tmt_panels.*), driven through a recording Bridge: what each
// button asks for, what the
// frames print (the list cells) and
// where shows them.
#include <catch2/catch_test_macros.hpp>

#include <memory>
#include <string>
#include <typeinfo>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/panels/panel.h"
#include "fl_2dui/panels/tmt_panels.h"
#include "fl_2dui/ui_root.h"
#include "fl_2dui/widgets/control.h"

using namespace fc;
using namespace fc::ui;
namespace t = fc::ui::tmt;

namespace {

struct FakeBridge final : t::Bridge {
  t::View v;
  int flags[3] = {0, 0, 0};
  int review_row_ = 0, selected = -1;
  std::string pw;
  bool timer = false, shop = false, pending = false;
  std::vector<std::string> calls;
  std::vector<int> chats;
  // the last create
  std::string c_name, c_pw;
  int c_level = -1, c_users = -1, c_minutes = -1, c_fee = -1, c_mode = -1;
  bool create_ok = true;

  t::View view() const override { return v; }
  static int idx(t::Flag f) { return f == t::Flag::kListUp ? 0 : f == t::Flag::kRoomUp ? 1 : 2; }
  int flag(t::Flag f) const override { return flags[idx(f)]; }
  void set_flag(t::Flag f, int x) override { flags[idx(f)] = x; }
  void set_selected_room(int row) override { selected = row, v.selected_room = row; }
  void set_review_row(int row) override { review_row_ = row; }
  int review_row() const override { return review_row_; }
  void clear_review() override { v.review = {}; }
  void clear_users() override { v.users.clear(); }
  void set_password(const std::string& s) override { pw = s; }
  std::string password() const override { return pw; }
  bool timer_started() const override { return timer; }
  void start_timer() override { timer = true, calls.push_back("timer"); }
  void stop_timer() override { timer = false; }
  bool list() override { return calls.push_back("list"), true; }
  bool review(std::int32_t id) override { return calls.push_back("review " + std::to_string(id)), true; }
  bool join(int row, const std::string& p) override { return calls.push_back("join " + std::to_string(row) + " '" + p + "'"), true; }
  bool create(const std::string& name, const std::string& p, int level, int users, int minutes, int fee, int mode) override {
    c_name = name, c_pw = p, c_level = level, c_users = users, c_minutes = minutes, c_fee = fee, c_mode = mode;
    calls.push_back("create");
    return create_ok;
  }
  bool ready(bool on) override { return calls.push_back(on ? "ready 1" : "ready 0"), true; }
  bool start() override { return calls.push_back("start"), true; }
  void exit() override { calls.push_back("exit"); }
  bool purge(const std::string& name) override { return calls.push_back("purge " + name), true; }
  void chat(int id) override { chats.push_back(id); }
  bool shop_open() const override { return shop; }
  void set_shop_open(bool on) override { shop = on; }
  bool results_pending() const override { return pending; }
  void clear_results_pending() override { pending = false; }
  void log(const std::string&) override {}
};

Control* kid(Control& p, std::uint32_t id) {
  for (auto& c : p.children()) {
    if (c->control_id() == id) return c.get();
  }
  return nullptr;
}
std::string text_of(Control& p, std::uint32_t id) {
  auto* e = dynamic_cast<EditBox*>(kid(p, id));
  return e ? e->text_utf8() : std::string("<none>");
}
void click(Control& p, std::uint32_t id) {
  Control* c = kid(p, id);
  REQUIRE(c != nullptr);
  c->fire(kEventClick);
}

}  // namespace

TEST_CASE("assets.l4c_tournament_panels", "[assets]") {
  assets::Vfs vfs;
  const auto game = config::resolve_game_dir(std::nullopt, paths::exe_dir());
  std::string err;
  REQUIRE(vfs.mount(game.path, err));
  t::register_tmt_panels();
  UiServices sv;
  std::unique_ptr<Page> page = Page::load(vfs, "GameInUI.mpd", sv, err);
  REQUIRE(page);
  Control& root = *page->root();
  frame_root::hide_all(root);
  frame_root::init_all(root);
  FakeBridge b;
  t::set_bridge(&b);
  UiRoot ui;  // not created: the frames' broadcasts need a created root; does not

  // Every tournament class is a ported panel (not the generic Panel).
  for (std::uint32_t tag : {t::kList, t::kReview, t::kCreate, t::kUsers, t::kMaster, t::kRanking, t::kMyRanking,
                            t::kFinal, t::kPassword, t::kBadPassword, t::kMember, t::kTotal}) {
    INFO(std::hex << tag);
    Panel* p = frame_root::find(root, tag);
    REQUIRE(p != nullptr);
    CHECK(std::string(typeid(*p).name()) != std::string(typeid(Panel).name()));
  }

  SECTION("0x50A050: positions, flags, the list request") {
    REQUIRE(t::message(ui, root, t::kList, 2, 0, 0));
    Panel* list = frame_root::find(root, t::kList);
    CHECK(list->visible());
    CHECK(list->pos().x == 0);
    CHECK(list->pos().y == 0xF0);
    CHECK(b.flags[0] == 1);
    CHECK(b.calls == std::vector<std::string>{"list"});
    REQUIRE(t::message(ui, root, t::kList, 1, 0, 0));
    CHECK_FALSE(list->visible());
    CHECK(b.flags[0] == 0);
    const std::pair<std::uint32_t, Point> where[] = {
        {t::kReview, {0x140, 0xF0}}, {t::kCreate, {0x15F, 0xF0}}, {t::kUsers, {0xC3, 0xF0}}, {t::kMaster, {0, 0xF0}},
        {t::kMember, {0, 0xF0}},     {t::kRanking, {0, 0xF0}},    {t::kMyRanking, {0, 0xF0}}, {t::kFinal, {0x13A, 0xF0}},
        {t::kPassword, {0x55, 0xF0}}, {t::kBadPassword, {0x55, 0xF0}}, {t::kTotal, {0x2D0, 0xF0}}};
    for (const auto& [tag, pos] : where) {
      INFO(std::hex << tag);
      REQUIRE(t::message(ui, root, tag, 2, 0, 0));
      Panel* p = frame_root::find(root, tag);
      CHECK(p->visible());
      CHECK(p->pos().x == pos.x);
      CHECK(p->pos().y == pos.y);
    }
    CHECK(b.flags[1] == 1);  // the room frames
    CHECK(b.flags[2] == 1);  // the ranking
    CHECK(b.timer);          // started the clock
    REQUIRE(t::message(ui, root, t::kRanking, 1, 0, 0));
    CHECK(b.flags[2] == 0);
    CHECK_FALSE(b.timer);
    CHECK_FALSE(t::message(ui, root, 0x2082139, 2, 0, 0));  // not a tournament frame
  }

  SECTION("room list: Participate by the row state") {
    b.v.rooms = {{1, "Let's get fishin'!", 0}, {2, "Locked", 1}, {3, "Busy", 2}};
    t::message(ui, root, t::kList, 2, 0, 0);
    Panel* list = frame_root::find(root, t::kList);
    b.calls.clear();
    click(*list, 1);  // row 0: public, TMTJoinReq without a password
    CHECK(b.selected == 0);
    CHECK(b.calls == std::vector<std::string>{"join 0 ''"});
    b.flags[1] = 1;   // my room is up: "in progress" instead
    click(*list, 1);
    CHECK(b.chats == std::vector<int>{0x2A});
    b.flags[1] = 0;
    click(*list, 6);  // x: hidden, the list flag cleared
    CHECK_FALSE(list->visible());
    CHECK(b.flags[0] == 0);
  }

  SECTION("create panel: the choices, the values sent, the read-only boxes") {
    t::choices() = {};
    t::message(ui, root, t::kCreate, 2, 0, 0);
    Panel* mk = frame_root::find(root, t::kCreate);
    REQUIRE(mk->visible());
    click(*mk, 3);  // level 9 -> 0 (lv 10)
    click(*mk, 4);  // persons 3 -> 4 (10)
    click(*mk, 5);  // time 0 -> 1 (10 min)
    click(*mk, 6);  // rule 1 -> 2
    click(*mk, 6);  // 2 -> 3
    click(*mk, 6);  // 3 -> 1 (wraps 4 to 1)
    click(*mk, 7);  // fee 0 -> 1 (100)
    click(*mk, 2);  // level 0 -> 9 (all)
    auto* name = dynamic_cast<EditBox*>(kid(*mk, 17));
    REQUIRE(name != nullptr);
    CHECK(name->has_flag(flag::kReadOnly));
    name->set_text_cp949("Champ Cup");
    click(*mk, 8);
    CHECK(b.c_name == "Champ Cup");
    CHECK(b.c_level == 9);
    CHECK(b.c_users == 10);
    CHECK(b.c_minutes == 10);
    CHECK(b.c_fee == 100);
    CHECK(b.c_mode == 1);
    CHECK_FALSE(mk->visible());  // OK accepted: the panel hides
    // a refused create (the checks of tmt_create_room) keeps the panel up
    t::message(ui, root, t::kCreate, 2, 0, 0);
    b.create_ok = false;
    click(*mk, 8);
    CHECK(mk->visible());
    click(*mk, 9);  // Cancel
    CHECK_FALSE(mk->visible());
    CHECK(t::persons_of(5) == 20);
    CHECK(t::minutes_of(4) == 30);
    CHECK(t::fee_of(6) == 100000);
  }

  SECTION("room frames: ready, kick, start, exit; the participants' digits") {
    b.v.my_name = "Champ";
    b.v.gold = 1000;
    b.v.room.owner = "Marlin";
    b.v.room.name = "Let's get fishin'!";
    b.v.room.max_users = 5;
    b.v.room.minutes = 5;
    b.v.room.fee = 100;
    b.v.room.mode = 1;
    b.v.users = {{"Marlin", 2, 2}, {"Sculpin", 1, 1}, {"Gudgeon", 3, 1}, {"Champ", 1, 0}};
    t::choices() = {};
    t::message(ui, root, t::kMember, 2, 0, 0);
    t::message(ui, root, t::kUsers, 2, 0, 0);
    Panel* member = frame_root::find(root, t::kMember);
    Panel* users = frame_root::find(root, t::kUsers);
    b.calls.clear();
    click(*member, 3);  // Ready: the create panel's fee (10) against the gold, then TMTReadyReq 1
    click(*member, 3);  // again: 0
    CHECK(b.calls == std::vector<std::string>{"ready 1", "ready 0"});
    b.v.gold = 5;       // less than 10 ping: leave + GAMEIN 0x22
    click(*member, 3);
    CHECK(b.calls.back() == "exit");
    CHECK(b.chats.back() == 0x22);
    CHECK(users->visible());
    // master: kick the picked row, start
    b.v.room.owner = "Champ";
    t::message(ui, root, t::kMaster, 2, 0, 0);
    Panel* master = frame_root::find(root, t::kMaster);
    b.calls.clear();
    click(*master, 18);  // nobody picked: nothing
    CHECK(b.calls.empty());
    click(*master, 21);
    CHECK(b.calls == std::vector<std::string>{"start"});
    click(*master, 19);  // Exit
    CHECK(b.calls.back() == "exit");
    CHECK_FALSE(master->visible());
    CHECK(b.flags[1] == 0);
  }

  SECTION("result: rows with prizes, mine; the ranking list") {
    b.v.my_name = "Champ";
    b.v.room.mode = 1;
    b.v.ranks = {{1, "Sculpin", 87.68f, 2, 200, 0}, {2, "Marlin", 61.39f, 1, 120, 1}, {3, "Gudgeon", 28.89f, 1, 80, 2},
                 {4, "Champ", 0.0f, 0, 0, 0}};
    t::message(ui, root, t::kFinal, 2, 0, 0);
    Panel* fin = frame_root::find(root, t::kFinal);
    CHECK(text_of(*fin, 2) == "Sculpin");
    CHECK(text_of(*fin, 3) == "87.68Cm");
    CHECK(text_of(*fin, 4).rfind("200", 0) == 0);  // "200" + STRINGDATA 0x17 (no data here)
    CHECK(text_of(*fin, 5) == "Marlin");
    CHECK(text_of(*fin, 9) == "28.89Cm");
    CHECK(text_of(*fin, 17) == "4");
    CHECK(text_of(*fin, 18) == "0.00Cm");
    CHECK(text_of(*fin, 20) == "Champ");
    CHECK(b.flags[1] == 1);
    // the 10 s timer brings the room back
    fin->update(5.0f);
    CHECK(fin->visible());
    fin->update(5.1f);
    CHECK_FALSE(fin->visible());
    // the total list copies the ranking on show
    t::message(ui, root, t::kTotal, 2, 0, 0);
    Panel* total = frame_root::find(root, t::kTotal);
    REQUIRE(total->visible());
    click(*total, 1);
    CHECK_FALSE(total->visible());
  }

  SECTION("password box: the join with the typed password; the wrong-password message") {
    b.v.rooms = {{1, "Locked", 1}};
    b.v.selected_room = 0;
    t::message(ui, root, t::kPassword, 2, 0, 0);
    Panel* pw = frame_root::find(root, t::kPassword);
    auto* box = dynamic_cast<EditBox*>(kid(*pw, 1));
    REQUIRE(box != nullptr);
    box->set_text_cp949("1234");
    b.calls.clear();
    click(*pw, 2);
    CHECK(b.pw == "1234");
    CHECK(b.calls == std::vector<std::string>{"join 0 '1234'"});
    CHECK_FALSE(pw->visible());
    t::message(ui, root, t::kBadPassword, 2, 0, 0);
    Panel* bad = frame_root::find(root, t::kBadPassword);
    CHECK(bad->visible());
    bad->update(0.5f);
    CHECK(bad->visible());
    bad->update(0.6f);  // gone after 1 s
    CHECK_FALSE(bad->visible());
  }
  t::set_bridge(nullptr);
}
