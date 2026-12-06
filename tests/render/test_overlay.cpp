// render.debug_overlay: the Dear ImGui overlay (--debug-ui) renders into a target on WARP.
#include <catch2/catch_test_macros.hpp>

#include "engine/render/debug_overlay.h"
#include "render_support.h"

using namespace fc::render;

TEST_CASE("render.debug_overlay", "[render]") {
  fc::test::WarpRig rig;
  rig.init(320, 200);
  rig.ffp.clear(d3d9::clear::TARGET, 0xFF000000u, 1.0f, 0);
  DebugOverlay overlay;
  std::string err;
  REQUIRE(overlay.init(nullptr, rig.device.Get(), rig.context.Get(), 320, 200, err));
  OverlayInfo info;
  info.frame = 42;
  info.adapter = "WARP test";
  info.warp = true;
  // Two frames: ImGui sizes auto-resize windows on the first one.
  overlay.render(rig.context.Get(), rig.target.rtv(), info, &rig.ffp);
  rig.ffp.clear(d3d9::clear::TARGET, 0xFF000000u, 1.0f, 0);
  overlay.render(rig.context.Get(), rig.target.rtv(), info, &rig.ffp);
  const Image got = rig.read();
  fc::test::save_png(got, "debug_overlay");
  int lit = 0;
  for (size_t i = 0; i < got.rgba.size(); i += 4) lit += (got.rgba[i] | got.rgba[i + 1] | got.rgba[i + 2]) != 0;
  CHECK(lit > 2000);  // window background + title + text
  overlay.shutdown();
}
