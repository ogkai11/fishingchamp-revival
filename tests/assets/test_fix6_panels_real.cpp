// FIX6 on the REAL install (label "assets"): FlCFightingContol / FlCFightingCombo from
// GameInUI.mpd driven through a test context backed by a real FLTensionSystem: Space at the
// right moment -> COOL / GOOD + combo; the user gee spent by the '1' key per tier
// the fish gee at 100 -> the fish skill, which stops the gee until it is
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "fl_2dui/fight/fight_panels.h"
#include "fl_2dui/mpd_binder.h"
#include "fl_data/fighting_data.h"
#include "fl_objects/tension/tension_system.h"

using namespace fc;
using namespace fc::ui;
namespace F = fc::ui::fight;
namespace X = fc::tension::skill_fx;

namespace {

struct Ctx final : F::FightPanelContext {
  tension::TensionSystem sys;
  fishing::FishOnHook fish;
  data::FightingData fd;
  MsvcRand rng;
  fishing::Events ev;
  int turn_a = 0, turn_b = 0;
  float progress = 0;
  int space_hint = 0, space_done_v = 0;
  std::vector<int> combos, sounds;
  int skills = 0;
  F::FightingControlPanel* control = nullptr;

  tension::SkillContext sc() {
    tension::SkillContext c;
    c.fish = &fish;
    c.turn_a = &turn_a;
    c.turn_b = &turn_b;
    c.ev = &ev;
    c.rng = &rng;
    return c;
  }
  // the glue of MainGameFight::on_event for the panel flags
  void drain() {
    for (const auto& e : ev.events) {
      if (e.kind == fishing::Ev::kUi && e.a == X::kUiFishSkillFlag && control) control->set_fish_skill_used(e.b);
      if (e.kind == fishing::Ev::kUi && e.a == X::kUiCriticalFlag && control) control->set_critical_flag(e.b);
    }
    ev.clear();
  }

  float fish_distance() const override { return fish.distance; }
  float fish_distance0() const override { return fish.distance0; }
  float line_hp() const override { return 1000; }
  float line_hp_max() const override { return 1000; }
  int level() const override { return 2; }
  int stat(int i) const override { return i == 2 ? 100 : 10; }  // focus power 100
  int char_type() const override { return 0; }
  int arrow_side() const override { return 0; }
  float arrow_x() const override { return 497; }
  float arrow_y() const override { return 484; }
  float pattern_progress() const override { return progress; }
  bool fish_is_boss() const override { return false; }
  const data::FightingData& fighting() const override { return fd; }
  int control_scheme() const override { return 0; }
  void set_extra_gain(float) override {}
  void set_reply_keyboard(double) override {}
  void set_reply_mouse(double) override {}
  void line_break() override {}
  void fish_skill() override {
    ++skills;
    auto c = sc();
    sys.skills.fish_skill(sys, 1, 0, false, c);
  }
  int critical(int tier) override {
    auto c = sc();
    return sys.skills.critical(sys, tier, stat(2), c);
  }
  void combo(int count) override { combos.push_back(count); }
  void effect(int) override {}
  void fight_sound(int id, bool) override { sounds.push_back(id); }
  void fight_sound_stop(int) override {}
  int space_done() const override { return space_done_v; }
  void set_space_hint(int on) override { space_hint = on; }
  void set_space_done(int on) override { space_done_v = on; }
  void log(const std::string&) override {}
};

}  // namespace

TEST_CASE("assets.fix6_gee_flow_panels", "[assets]") {
  assets::Vfs vfs;
  const auto game = config::resolve_game_dir(std::nullopt, paths::exe_dir());
  std::string err;
  REQUIRE(vfs.mount(game.path, err));
  F::register_fight_panels();
  std::unique_ptr<Page> page = Page::load(vfs, "GameInUI.mpd", UiServices{}, err);
  REQUIRE(page);
  auto* control = dynamic_cast<F::FightingControlPanel*>(page->find_panel(F::kFightControl));
  auto* combo = dynamic_cast<F::FightingComboPanel*>(page->find_panel(F::kFightCombo));
  REQUIRE(control != nullptr);
  REQUIRE(combo != nullptr);
  Ctx ctx;
  ctx.fish.set_distance(1100.0f);
  ctx.control = control;
  control->set_context(&ctx);
  combo->set_context(&ctx);
  REQUIRE(frame_root::show_at(*page->root(), F::kFightControl, {11, 20}) == control);
  REQUIRE(frame_root::show_at(*page->root(), F::kFightCombo, {0, 0}) == combo);
  CHECK(ctx.space_hint == 1);  // Space armed

  // Space in the ring's last 10 % -> COOL, 80..90 % -> GOOD, earlier -> BAD (combo reset).
  ctx.progress = 0.95f;
  ctx.space_done_v = 1;
  combo->tick(1.0f / 60.0f);
  CHECK(combo->judged() == 1);
  CHECK(ctx.combos == std::vector<int>{1});
  combo->new_pattern();
  ctx.progress = 0.85f;
  ctx.space_done_v = 1;
  combo->tick(1.0f / 60.0f);
  CHECK(combo->judged() == 2);
  CHECK(ctx.combos == std::vector<int>{1, 2});
  combo->new_pattern();
  ctx.progress = 0.5f;
  ctx.space_done_v = 1;
  combo->tick(1.0f / 60.0f);
  CHECK(combo->judged() == 3);
  CHECK(combo->combo_count() == 0);
  CHECK(ctx.combos.size() == 2);

  // The '1' key below 25 gee does nothing; 25..50 tier 0, 50..75 tier 1, 75..99 tier 2, 100 tier 3.
  CHECK(control->skill_key() == -1);
  CHECK(ctx.sys.skills.criticals_done == 0);
  const struct {
    float gee;
    int tier, damage;
  } rows[] = {{25, 0, 200}, {60, 1, 500}, {99, 2, 800}, {100, 3, 1100}};
  float distance = ctx.fish.distance;
  for (const auto& r : rows) {
    ctx.fish.distance = distance = 5000.0f;
    control->add_user_gee(r.gee);
    CHECK(control->skill_key() == r.tier);
    CHECK(control->user_gee() == 0.0f);
    CHECK(control->critical_on() == 1);
    CHECK(ctx.sys.skills.last_damage == r.damage);
    CHECK(ctx.fish.distance == distance - static_cast<float>(r.damage));
  }
  CHECK(std::count(ctx.sounds.begin(), ctx.sounds.end(), 0xD) == 1);  // tier 3 only
  auto c = ctx.sc();
  ctx.sys.skills.animate(ctx.sys, 1.0f, c);
  ctx.drain();
  CHECK(control->critical_on() == 0);

  // The fish gee: 2.857 per second; at 100 the skill (once), the gee frozen until it ends.
  ctx.fish.distance = 5000.0f;
  for (int s = 0; s < 34; ++s) control->tick(1.01f);
  CHECK(ctx.skills == 0);
  CHECK(control->fish_gee() > 90.0f);
  for (int s = 0; s < 3 && ctx.skills == 0; ++s) control->tick(1.01f);
  CHECK(ctx.skills == 1);
  CHECK(control->fish_skill_used() == 1);
  CHECK(control->fish_gee() == 0.0f);
  REQUIRE(ctx.sys.skills.skills().size() == 1);
  for (int s = 0; s < 3; ++s) control->tick(1.01f);
  CHECK(control->fish_gee() == 0.0f);
  ctx.sys.skills.animate(ctx.sys, 11.0f, c);  // every skill is over within 10 s
  ctx.drain();
  CHECK(control->fish_skill_used() == 0);
  control->tick(1.01f);
  CHECK(control->fish_gee() > 0.0f);
}
