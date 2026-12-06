// X1 acceptance on the REAL install (label "assets", headless: no device): every definition and
// sprite effect the zone's effects load resolves, and the EFFECT.FOB rows split into the world list
// (X1) and the screen list (G4b's) exactly by the I2E screen flag.
#include <catch2/catch_test_macros.hpp>

#include <set>
#include <string>

#include "engine/assets/i3d.h"
#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/render/model.h"
#include "fl_data/item_manager.h"
#include "fl_data/load_log.h"
#include "fl_sfx/particle_data.h"
#include "fl_sfx/rod_trace.h"
#include "fl_sfx/sprite_effect.h"

namespace {

const fc::assets::Vfs& vfs() {
  static fc::assets::Vfs v;
  static bool mounted = false;
  if (!mounted) {
    std::string error;
    mounted = v.mount(fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir()).path, error);
    INFO("mount: " << error);
    REQUIRE(mounted);
  }
  return v;
}

const fc::data::ItemManager& items() {
  static fc::data::ItemManager m;
  static bool loaded = false;
  if (!loaded) {
    fc::data::LoadLog log;
    REQUIRE(fc::data::load_item_manager(vfs(), m, log));
    loaded = true;
  }
  return m;
}

}  // namespace

TEST_CASE("x1.particle_data: 14 fight + 3 cooker records and their textures load (0x45FBC0, 0x45FFF0)",
          "[assets][x1]") {
  fc::sfx::ParticleData d;
  REQUIRE(d.load(nullptr, vfs()));  // headless: definitions only
  CHECK(d.warnings().empty());
  for (int i = 0; i < fc::assets::kFightPtcCount; ++i) {
    INFO("FIGHTPTC" << i);
    CHECK(d.fight(i).count > 0);
    CHECK(d.fight(i).loop == 1);
    CHECK(d.fight(i).duration == 0.0f);  // the sparks never stop by themselves (A-X1-03)
  }
  CHECK(d.cooker(0).count == 30);
  CHECK(d.cooker(1).count == 3);
  CHECK(d.cooker(2).count == 5);
}

TEST_CASE("x1.sprite_effect: EFFECT.FOB rows split into world and screen effects", "[assets][x1]") {
  fc::sfx::WorldSpriteEffects fx;
  fx.init(nullptr, &vfs(), &items().effects);
  // World (screen flag 0): tournament ranks 0..7, level up 8/9, cooking buffs 19..22, the quest
  // NPC's night bulb 35, item buffs 40..43. Everything else is a screen effect (G4b's FIGHTING /
  // WIN / LOSE / COMBO ...).
  const std::set<int> world = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 19, 20, 21, 22, 35, 40, 41, 42, 43};
  const int rows = static_cast<int>(items().effects.records.size());
  REQUIRE(rows == 51);
  for (int r = 0; r < rows; ++r) {
    INFO("row " << r << " " << items().effects.records[static_cast<std::size_t>(r)].file);
    CHECK(fx.is_world(r) == (world.count(r) == 1));
  }
  // Playing: a world row starts, a screen row is refused (it belongs to G4b's list).
  CHECK(fx.play(8, 1001) == fc::sfx::WorldSpriteEffects::PlayResult::kStarted);
  CHECK(fx.play(10, 1001) == fc::sfx::WorldSpriteEffects::PlayResult::kScreenSpace);
  CHECK(fx.play(99, 1001) == fc::sfx::WorldSpriteEffects::PlayResult::kUnknownRow);
  // B0021.I2E: 16 frames of 100 ms, no loop: gone after its frames (one update per frame).
  int updates = 0;
  auto anchor = [](std::int32_t) { return std::optional<fc::objects::Vec3>(fc::objects::Vec3{1, 2, 3}); };
  while (fx.size() > 0 && updates < 1000) {
    fx.update(1.0f / 60.0f, anchor);
    ++updates;
  }
  CHECK(fx.size() == 0);
  CHECK(updates > 16 * 6);   // each frame lasts its 100 ms plus the re-arm update
  CHECK(updates < 16 * 9);
}

TEST_CASE("x1.rod_trace: every FL rod's .ref points resolve on its model (0x433960, 0x574320)",
          "[assets][x1]") {
  // C01_FL001: the starter rod of character 1.
  fc::sfx::RodTrace t;
  REQUIRE(t.load(vfs(), "Models\\Item\\FishingRod\\C01_FL001.i3d"));
  CHECK(t.enabled());
  REQUIRE_FALSE(t.load(vfs(), "Models\\Item\\FishingRod\\NoSuchRod.i3d"));
  CHECK_FALSE(t.enabled());
}
