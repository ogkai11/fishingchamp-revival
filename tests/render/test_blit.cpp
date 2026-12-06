// render.blit_exact (R1 acceptance): TB_BASE_000.TGA from the REAL Interface.IGD, drawn 1:1 at
// (100,100) on WARP. The read-back pixels must equal the decoded source pixels exactly, and an
// alpha-blended copy over a solid colour must equal a CPU-computed reference.
//
// TB_BASE_000 is the tension-bar background (loads it, 128x256, 32-bit, with a
// real alpha channel). The client draws it through ID3DXSprite-style code and pre-transformed
// XYZRHW quads; both paths are checked.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <format>

#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "engine/render/sprite2d.h"
#include "render_support.h"

using namespace fc::render;
using namespace fc::render::d3d9;

namespace {

constexpr int kW = 1024, kH = 768;  // the client's back buffer
constexpr int kX = 100, kY = 100;

fc::test::BgraImage load_tb_base() {
  const auto game = fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir());
  const auto igd = game.path / L"Models" / L"Interface.IGD";
  INFO("archive: " << fc::text::wide_to_utf8(igd.wstring()));
  REQUIRE(std::filesystem::is_regular_file(igd));
  const std::string file = fc::test::igd_read(igd, "TB_BASE_000.TGA");
  REQUIRE(file.size() == 131116u);  // 18-byte header + 128*256*4
  fc::test::BgraImage img;
  REQUIRE(fc::test::tga_decode(file, img));
  REQUIRE(img.width == 128);
  REQUIRE(img.height == 256);
  return img;
}

// Compares the blit region with the source and everything else with the clear colour.
// `expect(src_bgra, x, y)` returns the expected RGBA for a pixel inside the region.
template <class Expect>
int count_mismatches(const Image& got, const fc::test::BgraImage& src, std::uint32_t clear_argb,
                     Expect expect, std::string& first) {
  const ColorValue cc = color_from_argb(clear_argb);
  const std::uint8_t clear_rgba[4] = {static_cast<std::uint8_t>(std::lround(cc.r * 255)),
                                      static_cast<std::uint8_t>(std::lround(cc.g * 255)),
                                      static_cast<std::uint8_t>(std::lround(cc.b * 255)),
                                      static_cast<std::uint8_t>(std::lround(cc.a * 255))};
  int bad = 0;
  for (int y = 0; y < got.height; ++y)
    for (int x = 0; x < got.width; ++x) {
      const std::uint8_t* p = got.pixel(x, y);
      std::uint8_t want[4];
      const bool inside = x >= kX && x < kX + src.width && y >= kY && y < kY + src.height;
      if (inside) {
        expect(&src.bgra[(static_cast<size_t>(y - kY) * src.width + (x - kX)) * 4], want);
      } else {
        std::memcpy(want, clear_rgba, 4);
      }
      if (std::memcmp(p, want, 4) != 0) {
        if (bad == 0)
          first = std::format("({},{}) got {},{},{},{} want {},{},{},{}", x, y, p[0], p[1], p[2], p[3],
                              want[0], want[1], want[2], want[3]);
        ++bad;
      }
    }
  return bad;
}

void exact_copy(const std::uint8_t* s, std::uint8_t* want) {
  want[0] = s[2];
  want[1] = s[1];
  want[2] = s[0];
  want[3] = s[3];
}

}  // namespace

TEST_CASE("render.blit_exact", "[render][assets]") {
  const auto src = load_tb_base();
  fc::test::WarpRig rig;
  rig.init(kW, kH);
  Texture tex;
  std::string err;
  REQUIRE(tex.create(rig.device.Get(), TextureDesc{src.width, src.height, TextureFormat::A8R8G8B8, 1},
                     src.bgra.data(), 0, err));
  constexpr std::uint32_t kClear = 0xFF000000u;  // the client's frame clear

  SECTION("Sprite2D (ID3DXSprite path), opaque") {
    rig.ffp.clear(clear::TARGET | clear::ZBUFFER, kClear, 1.0f, 0);
    Sprite2D sprite(rig.ffp);
    sprite.begin(0);
    const SpriteVec3 pos{kX, kY, 0};
    sprite.draw(&tex, nullptr, nullptr, &pos, 0xFFFFFFFFu);
    sprite.end();
    INFO(rig.ffp.last_error());
    const Image got = rig.read();
    fc::test::save_png(got, "blit_exact_sprite");
    std::string first;
    const int bad = count_mismatches(got, src, kClear, exact_copy, first);
    INFO("first mismatch " << first);
    CHECK(bad == 0);
  }

  SECTION("XYZRHW|TEX1 quad at pixel - 0.5 (D3D9 convention), POINT and LINEAR") {
    for (std::uint32_t filter : {texf::POINT, texf::LINEAR}) {
      rig.ffp.clear(clear::TARGET | clear::ZBUFFER, kClear, 1.0f, 0);
      struct V { float x, y, z, rhw, u, v; };
      const float x0 = kX - 0.5f, y0 = kY - 0.5f, x1 = x0 + 128, y1 = y0 + 256;
      const V q[4] = {{x0, y0, 0, 1, 0, 0}, {x1, y0, 0, 1, 1, 0}, {x0, y1, 0, 1, 0, 1}, {x1, y1, 0, 1, 1, 1}};
      rig.ffp.set_render_state(rs::LIGHTING, 0);
      rig.ffp.set_render_state(rs::ZENABLE, 0);
      rig.ffp.set_sampler_state(0, samp::MAGFILTER, filter);
      rig.ffp.set_sampler_state(0, samp::MINFILTER, filter);
      rig.ffp.set_texture(0, &tex);
      rig.ffp.set_fvf(fvf::XYZRHW | fvf::TEX1);
      rig.ffp.draw_primitive_up(pt::TRIANGLESTRIP, 2, q, sizeof(V));
      INFO(rig.ffp.last_error());
      const Image got = rig.read();
      fc::test::save_png(got, filter == texf::POINT ? "blit_exact_rhw_point" : "blit_exact_rhw_linear");
      std::string first;
      const int bad = count_mismatches(got, src, kClear, exact_copy, first);
      INFO("filter " << filter << ", first mismatch " << first);
      CHECK(bad == 0);
    }
  }
}

TEST_CASE("render.blit_alpha", "[render][assets]") {
  const auto src = load_tb_base();
  fc::test::WarpRig rig;
  rig.init(kW, kH);
  Texture tex;
  std::string err;
  REQUIRE(tex.create(rig.device.Get(), TextureDesc{src.width, src.height, TextureFormat::A8R8G8B8, 1},
                     src.bgra.data(), 0, err));
  constexpr std::uint32_t kSolid = 0xFF3366CCu;
  rig.ffp.clear(clear::TARGET | clear::ZBUFFER, kSolid, 1.0f, 0);
  Sprite2D sprite(rig.ffp);
  sprite.begin(Sprite2D::kAlphaBlend);
  const SpriteVec3 pos{kX, kY, 0};
  sprite.draw(&tex, nullptr, nullptr, &pos, 0xFFFFFFFFu);
  sprite.end();
  const Image got = rig.read();
  fc::test::save_png(got, "blit_alpha_sprite");

  // CPU reference of D3DXSPRITE_ALPHABLEND: alpha test GREATER 0 (alpha 0 keeps the
  // destination), then SRCALPHA / INVSRCALPHA, BLENDOP ADD, on every channel including alpha.
  // The exact result is v = (s*a + d*(255-a)) / 255. A pixel matches when it equals v rounded to
  // nearest; when v is within 0.1 of a .5 tie, the D3D11 FLOAT->UNORM conversion tolerance
  // (0.6 ULP) allows either neighbour, and WARP's blender does round some of those down.
  const ColorValue dc = color_from_argb(kSolid);
  const int dst[4] = {static_cast<int>(std::lround(dc.r * 255)), static_cast<int>(std::lround(dc.g * 255)),
                      static_cast<int>(std::lround(dc.b * 255)), 255};
  int bad = 0, ties = 0, exact = 0;
  std::string first;
  for (int y = 0; y < got.height; ++y)
    for (int x = 0; x < got.width; ++x) {
      const std::uint8_t* p = got.pixel(x, y);
      const bool inside = x >= kX && x < kX + src.width && y >= kY && y < kY + src.height;
      const std::uint8_t* sp = inside ? &src.bgra[(static_cast<size_t>(y - kY) * src.width + (x - kX)) * 4] : nullptr;
      for (int c = 0; c < 4; ++c) {
        double v = dst[c];
        if (sp && sp[3] != 0) {
          const int sc = c == 3 ? sp[3] : sp[2 - c];
          v = (static_cast<double>(sc) * sp[3] + static_cast<double>(dst[c]) * (255 - sp[3])) / 255.0;
        }
        const int nearest = static_cast<int>(std::floor(v + 0.5));
        const double frac = v - std::floor(v);
        if (p[c] == nearest) {
          ++exact;
        } else if (std::abs(frac - 0.5) < 0.1 && (p[c] == static_cast<int>(std::floor(v)) ||
                                                   p[c] == static_cast<int>(std::ceil(v)))) {
          ++ties;
        } else {
          if (bad == 0) first = std::format("({},{}) channel {} got {} want {} (exact {:.4f})", x, y, c, p[c], nearest, v);
          ++bad;
        }
      }
    }
  INFO("first mismatch " << first);
  CHECK(bad == 0);
  WARN(std::format("blit_alpha: {} channel values exact, {} rounded the other way at a .5 tie, {} wrong",
                   exact, ties, bad));
}
