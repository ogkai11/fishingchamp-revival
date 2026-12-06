// L1c: the aquarium room on WARP from the REAL Aquarium.IGD (labels render; reads the install).
// AQ_ST01.AQU (the Basic Tank): every object model, the wall texture, the water and reflect ITF
// load; the room draws from camera 0 with two swimming fish; the frame matches the layout the
// original client shows (oracle/oracle_aquarium_tank.png: the tank spans the screen width
// between y 360 and 625, the dark background above).
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>
#include <vector>

#include "engine/assets/aqu.h"
#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/msvc_rand.h"
#include "engine/core/paths.h"
#include "fl_objects/aqua/aqua_fish_mng.h"
#include "fl_objects/aqua/aqua_render.h"
#include "fl_objects/aqua/aqua_tank.h"
#include "fl_main/procs/aquarium_scene.h"
#include "render_support.h"

using namespace fc;

namespace {

assets::Vfs& game_vfs() {
  static assets::Vfs vfs;
  static bool mounted = false;
  if (!mounted) {
    std::string err;
    const auto gd = config::resolve_game_dir(std::nullopt, paths::exe_dir());
    REQUIRE(gd.looks_valid);
    REQUIRE(vfs.mount(gd.path, err));
    mounted = true;
  }
  return vfs;
}

}  // namespace

TEST_CASE("render.aqua_room_st01", "[render][assets][aqua]") {
  assets::Vfs& vfs = game_vfs();
  std::vector<std::uint8_t> bytes;
  std::string err;
  REQUIRE(vfs.read(assets::ArchiveId::Aquarium, "AQ_ST01.AQU", bytes, err));
  assets::AquFile file;
  REQUIRE(assets::parse_aqu(bytes, file, err));

  test::WarpRig rig;
  rig.init(1024, 768);
  aqua::AquaRoom room;
  REQUIRE(room.load(rig.device.Get(), vfs, file, err));
  INFO(err);
  for (const std::string& w : room.warnings()) UNSCOPED_INFO(w);
  CHECK(room.warnings().empty());
  CHECK(room.view_count() == 6);

  // two Pale Chubs (FISH 36, mesh "F005500_H.i3d" -> "F005500_A.i3d") placed by the fish code
  aqua::AquaTank tank;
  REQUIRE(tank.init(aqua::tank_fields_from_aqu(file), &err));
  aqua::AquaFishMng fish;
  MsvcRand rng(1);
  aqua::AquaEnv env;
  env.tank = &tank;
  env.rng = &rng;
  env.time_ms = [] { return 0u; };
  for (float len : {15.57f, 18.5f}) {
    aqua::AquaFish::Spec spec;
    spec.fish_id = 36;
    spec.length_cm = len;
    REQUIRE(aqua_model_box(vfs, "F005500_A.i3d", spec.box_min, spec.box_max, err));
    fish.add_fish(spec, env);
  }
  room.set_fish_models(rig.device.Get(), vfs, {"F005500_A.i3d", "F005500_A.i3d"});
  CHECK(room.warnings().empty());
  for (int i = 0; i < 30; ++i) {
    fish.update(1.0f / 60.0f, env);
    room.update(1.0f / 60.0f, static_cast<std::uint64_t>(i) * 17u, rng);
  }

  rig.ffp.clear(0x3, 0xFF002244, 1.0f, 0);
  room.draw(rig.ffp, 0, fish, nullptr);
  CHECK(room.objects_drawn() == static_cast<int>(file.objects.size()));
  CHECK(room.fish_drawn() == 2);
  const render::Image img = rig.read();
  test::save_png(img, "l1c_aqua_room_st01");
  auto px = [&](int x, int y, int c) { return img.rgba[(static_cast<std::size_t>(y) * img.width + x) * 4 + c]; };
  // the background stays untouched above the tank; the tank (glass, plants, sand) below
  CHECK(px(512, 150, 0) == 0x00);
  CHECK(px(512, 150, 2) == 0x44);
  int changed = 0;
  for (int y = 380; y < 620; y += 8) {
    for (int x = 40; x < 980; x += 8) {
      if (px(x, y, 0) != 0x00 || px(x, y, 1) != 0x22 || px(x, y, 2) != 0x44) ++changed;
    }
  }
  CHECK(changed > 3000);  // ~3500 samples in that box
}
