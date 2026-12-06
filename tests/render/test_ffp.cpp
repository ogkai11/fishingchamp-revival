// Fixed-function emulation tests on WARP (label "render").
//
// render.ffp_lit (R1 acceptance): the synthetic scene of ffp_scene.h rendered through FfpDevice
// must match tests/render/golden/ffp_lit.png with RMSE <= 1.0. The golden was rendered by
// a reference program through real Direct3D 9 (software vertex processing, HAL rasterizer),
// so this compares the emulation with D3D9 itself.
#include <catch2/catch_test_macros.hpp>

#include <format>
#include <memory>

#include "engine/render/sprite2d.h"
#include "ffp_scene.h"
#include "render_support.h"

using namespace fc::render;
using namespace fc::render::d3d9;

namespace {

// ffp_scene.h API on top of FfpDevice.
struct FfpApi {
  FfpDevice& dev;
  ID3D11Device* d3d;
  std::vector<std::unique_ptr<Texture>> owned;
  using Tex = const Texture*;

  Tex create_texture(const fc::test::ffp_scene::TexData& t, int mip_levels) {
    auto tex = std::make_unique<Texture>();
    std::string err;
    REQUIRE(tex->create(d3d, TextureDesc{t.w, t.h, TextureFormat::A8R8G8B8, mip_levels}, t.bgra.data(), 0, err));
    owned.push_back(std::move(tex));
    return owned.back().get();
  }
  void Clear(std::uint32_t f, std::uint32_t c, float z, std::uint32_t s) { dev.clear(f, c, z, s); }
  void SetRenderState(std::uint32_t s, std::uint32_t v) { dev.set_render_state(s, v); }
  void SetTextureStageState(std::uint32_t st, std::uint32_t t, std::uint32_t v) { dev.set_texture_stage_state(st, t, v); }
  void SetSamplerState(std::uint32_t st, std::uint32_t t, std::uint32_t v) { dev.set_sampler_state(st, t, v); }
  void SetTransform(std::uint32_t t, const Matrix& m) { dev.set_transform(t, m); }
  void SetMaterial(const Material& m) { dev.set_material(m); }
  void SetLight(std::uint32_t i, const Light& l) { dev.set_light(i, l); }
  void LightEnable(std::uint32_t i, bool e) { dev.light_enable(i, e); }
  void SetTexture(std::uint32_t s, Tex t) { dev.set_texture(s, t); }
  void SetFVF(std::uint32_t f) { REQUIRE(dev.set_fvf(f)); }
  void DrawPrimitiveUP(std::uint32_t t, std::uint32_t n, const void* v, std::uint32_t stride) {
    dev.draw_primitive_up(t, n, v, stride);
  }
  void DrawIndexedPrimitiveUP(std::uint32_t t, std::uint32_t mi, std::uint32_t nv, std::uint32_t pc,
                              const void* idx, std::uint32_t fmt, const void* v, std::uint32_t stride) {
    dev.draw_indexed_primitive_up(t, mi, nv, pc, idx, fmt, v, stride);
  }
};

std::filesystem::path golden_dir() { return std::filesystem::path(FC_SOURCE_DIR) / L"tests" / L"render" / L"golden"; }

int count_rgb(const Image& img, int x0, int y0, int x1, int y1, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
  int n = 0;
  for (int y = y0; y < y1; ++y)
    for (int x = x0; x < x1; ++x) {
      const auto* p = img.pixel(x, y);
      n += p[0] == r && p[1] == g && p[2] == b;
    }
  return n;
}

}  // namespace

TEST_CASE("render.ffp_lit", "[render]") {
  using namespace fc::test::ffp_scene;
  fc::test::WarpRig rig;
  rig.init(kWidth, kHeight);
  FfpApi api{rig.ffp, rig.device.Get(), {}};
  draw(api);
  INFO("last error: " << rig.ffp.last_error());
  CHECK(rig.ffp.last_error().empty());
  for (const auto& u : rig.ffp.unsupported()) WARN("unsupported: " << u);
  CHECK(rig.ffp.unsupported().empty());
  const Image got = rig.read();
  fc::test::save_png(got, "ffp_lit");

  const Image golden = fc::test::load_png(golden_dir() / L"ffp_lit.png");
  REQUIRE(golden.width == kWidth);
  REQUIRE(golden.height == kHeight);
  int max_diff = 0;
  const double rmse = fc::test::rmse_rgb(got, golden, &max_diff);
  // Difference image for inspection (x8 amplified).
  Image diff = got;
  for (size_t i = 0; i < diff.rgba.size(); i += 4)
    for (int c = 0; c < 3; ++c)
      diff.rgba[i + c] = static_cast<std::uint8_t>(std::min(255, 8 * std::abs(got.rgba[i + c] - golden.rgba[i + c])));
  fc::test::save_png(diff, "ffp_lit_diff_x8");
  INFO(std::format("RMSE vs D3D9 golden = {:.4f} (max channel diff {})", rmse, max_diff));
  CHECK(rmse <= 1.0);
  WARN(std::format("ffp_lit: RMSE vs D3D9 golden = {:.4f}, max channel diff {}", rmse, max_diff));
}

TEST_CASE("render.ffp_census_formats", "[render]") {
  // Every vertex format of the census compiles and draws (one triangle each), plus the two-stream
  // declaration through vertex/index buffers.
  fc::test::WarpRig rig;
  rig.init(64, 64);
  rig.ffp.clear(clear::TARGET | clear::ZBUFFER, 0xFF000000u, 1.0f, 0);
  rig.ffp.set_render_state(rs::LIGHTING, 0);
  rig.ffp.set_render_state(rs::CULLMODE, cull::NONE);
  const std::uint32_t census[] = {0x002, 0x012, 0x042, 0x052, 0x102, 0x104, 0x112, 0x142, 0x144};
  for (std::uint32_t f : census) {
    INFO(std::format("FVF 0x{:X}", f));
    REQUIRE(rig.ffp.set_fvf(f));
    const std::uint32_t stride = fvf_vertex_size(f);
    std::vector<std::uint8_t> v(stride * 3, 0);
    // Positions: a triangle inside the view (for XYZRHW: pixels).
    const float pos[3][4] = {{-0.5f, -0.5f, 0.5f, 1}, {0.0f, 0.5f, 0.5f, 1}, {0.5f, -0.5f, 0.5f, 1}};
    const float rhw[3][4] = {{8, 56, 0.5f, 1}, {32, 8, 0.5f, 1}, {56, 56, 0.5f, 1}};
    const bool is_rhw = (f & fvf::POSITION_MASK) == fvf::XYZRHW;
    for (int i = 0; i < 3; ++i) std::memcpy(&v[i * stride], is_rhw ? rhw[i] : pos[i], is_rhw ? 16 : 12);
    rig.ffp.draw_primitive_up(pt::TRIANGLELIST, 1, v.data(), stride);
    CHECK(rig.ffp.last_error().empty());
  }
  // Two-stream declaration: stream 0 = position + normal, stream 1 = texcoord.
  VertexLayout decl;
  std::string err;
  REQUIRE(VertexLayout::from_elements({{0, 0, DeclType::Float3, DeclUsage::Position, 0},
                                       {0, 12, DeclType::Float3, DeclUsage::Normal, 0},
                                       {1, 0, DeclType::Float2, DeclUsage::TexCoord, 0}},
                                      decl, err));
  const float s0[] = {-1, -1, 0.5f, 0, 1, 0, -1, 1, 0.5f, 0, 1, 0, 1, -1, 0.5f, 0, 1, 0, 1, 1, 0.5f, 0, 1, 0};
  const float s1[] = {0, 1, 0, 0, 1, 1, 1, 0};
  const std::uint16_t idx[] = {0, 1, 2, 2, 1, 3};
  VertexBuffer vb0, vb1;
  IndexBuffer ib;
  REQUIRE(vb0.create(rig.device.Get(), sizeof(s0), s0, err));
  REQUIRE(vb1.create(rig.device.Get(), sizeof(s1), s1, err));
  REQUIRE(ib.create(rig.device.Get(), sizeof(idx), fmt::INDEX16, idx, err));
  rig.ffp.set_vertex_declaration(&decl);
  rig.ffp.set_stream_source(0, &vb0, 0, 24);
  rig.ffp.set_stream_source(1, &vb1, 0, 8);
  rig.ffp.set_indices(&ib);
  rig.ffp.draw_indexed_primitive(pt::TRIANGLELIST, 0, 0, 4, 0, 2);
  CHECK(rig.ffp.last_error().empty());
  CHECK(rig.ffp.stats().shader_variants == 9);  // 0x112 and the two-stream declaration share one
  CHECK(rig.ffp.unsupported().empty());
  // The whole target is covered by the last (white, unlit, untextured) quad.
  const Image got = rig.read();
  CHECK(count_rgb(got, 0, 0, 64, 64, 255, 255, 255) == 64 * 64);
}

TEST_CASE("render.half_pixel_rule", "[render]") {
  // D3D9 pre-transformed vertices at (x - 0.5, y - 0.5) cover exactly the pixels x..x+w-1,
  // and a vertex at an integer coordinate puts the edge through pixel centres (top-left rule).
  fc::test::WarpRig rig;
  rig.init(32, 32);
  rig.ffp.clear(clear::TARGET, 0xFF000000u, 1.0f, 0);
  rig.ffp.set_render_state(rs::LIGHTING, 0);
  rig.ffp.set_render_state(rs::ZENABLE, 0);
  rig.ffp.set_fvf(fvf::XYZRHW | fvf::DIFFUSE);
  struct V { float x, y, z, rhw; std::uint32_t c; };
  auto quad = [&](float x, float y, float w, float h, std::uint32_t c) {
    const V q[4] = {{x, y, 0, 1, c}, {x + w, y, 0, 1, c}, {x, y + h, 0, 1, c}, {x + w, y + h, 0, 1, c}};
    rig.ffp.draw_primitive_up(pt::TRIANGLESTRIP, 2, q, sizeof(V));
  };
  quad(3.5f, 4.5f, 5, 3, 0xFFFF0000u);   // covers x 4..8, y 5..7 (D3D9: pixel centres inside)
  quad(19.5f, 19.5f, 4, 4, 0xFF00FF00u);  // covers 20..23 x 20..23
  const Image got = rig.read();
  CHECK(count_rgb(got, 0, 0, 32, 32, 255, 0, 0) == 15);
  CHECK(count_rgb(got, 4, 5, 9, 8, 255, 0, 0) == 15);
  CHECK(count_rgb(got, 0, 0, 32, 32, 0, 255, 0) == 16);
  CHECK(count_rgb(got, 20, 20, 24, 24, 0, 255, 0) == 16);
}

TEST_CASE("render.buffers_and_fans", "[render]") {
  // The same fan drawn from user memory, from a vertex buffer and from an index buffer gives the
  // same pixels; a viewport clear touches only the viewport.
  fc::test::WarpRig rig;
  rig.init(64, 64);
  rig.ffp.set_render_state(rs::LIGHTING, 0);
  rig.ffp.set_render_state(rs::ZENABLE, 0);
  struct V { float x, y, z, rhw; std::uint32_t c; };
  std::vector<V> fan = {{31.5f, 31.5f, 0, 1, 0xFFFFFFFFu}};
  for (int i = 0; i <= 12; ++i) {
    const float a = i * 6.2831853f / 12;
    fan.push_back({31.5f + 24 * std::cos(a), 31.5f - 24 * std::sin(a), 0, 1, 0xFF000000u | (i * 20u << 8) | 0xFF0000u});
  }
  rig.ffp.set_render_state(rs::CULLMODE, cull::NONE);
  rig.ffp.set_fvf(fvf::XYZRHW | fvf::DIFFUSE);
  rig.ffp.clear(clear::TARGET, 0xFF000000u, 1.0f, 0);
  rig.ffp.draw_primitive_up(pt::TRIANGLEFAN, 12, fan.data(), sizeof(V));
  const Image a = rig.read();

  std::string err;
  VertexBuffer vb;
  REQUIRE(vb.create(rig.device.Get(), static_cast<std::uint32_t>(fan.size() * sizeof(V)), nullptr, err));
  void* p = vb.lock();
  REQUIRE(p);
  std::memcpy(p, fan.data(), fan.size() * sizeof(V));
  vb.unlock(rig.context.Get());
  rig.ffp.set_stream_source(0, &vb, 0, sizeof(V));
  rig.ffp.clear(clear::TARGET, 0xFF000000u, 1.0f, 0);
  rig.ffp.draw_primitive(pt::TRIANGLEFAN, 0, 12);
  const Image b = rig.read();

  std::vector<std::uint32_t> idx(fan.size());
  for (std::uint32_t i = 0; i < idx.size(); ++i) idx[i] = i;
  IndexBuffer ib;
  REQUIRE(ib.create(rig.device.Get(), static_cast<std::uint32_t>(idx.size() * 4), fmt::INDEX32, idx.data(), err));
  rig.ffp.set_indices(&ib);
  rig.ffp.clear(clear::TARGET, 0xFF000000u, 1.0f, 0);
  rig.ffp.draw_indexed_primitive(pt::TRIANGLEFAN, 0, 0, static_cast<std::uint32_t>(fan.size()), 0, 12);
  const Image c = rig.read();
  CHECK(a.rgba == b.rgba);
  CHECK(a.rgba == c.rgba);
  CHECK(count_rgb(a, 0, 0, 64, 64, 0, 0, 0) < 64 * 64 - 1500);  // the fan covers ~1800 pixels

  rig.ffp.set_viewport(Viewport{8, 8, 16, 16, 0, 1});
  rig.ffp.clear(clear::TARGET, 0xFF0000FFu, 1.0f, 0);
  const Image d = rig.read();
  CHECK(count_rgb(d, 0, 0, 64, 64, 0, 0, 255) == 256);
  CHECK(count_rgb(d, 8, 8, 24, 24, 0, 0, 255) == 256);
}

TEST_CASE("render.sprite_state_restore", "[render]") {
  // ID3DXSprite::End restores the state Begin saw (no D3DXSPRITE_DONOTSAVESTATE).
  fc::test::WarpRig rig;
  rig.init(16, 16);
  rig.ffp.set_render_state(rs::FOGENABLE, 1);
  rig.ffp.set_render_state(rs::LIGHTING, 1);
  rig.ffp.set_fvf(fvf::XYZ | fvf::NORMAL);
  const FfpState before = rig.ffp.state();
  Sprite2D sprite(rig.ffp);
  sprite.begin(Sprite2D::kAlphaBlend);
  CHECK(rig.ffp.get_render_state(rs::LIGHTING) == 0);
  CHECK(rig.ffp.get_render_state(rs::ALPHABLENDENABLE) == 1);
  sprite.end();
  CHECK(rig.ffp.state().render == before.render);
  CHECK(rig.ffp.get_fvf() == (fvf::XYZ | fvf::NORMAL));
  // Projection of D3DXSprite::Begin for the 1024x768 client viewport.
  const Matrix p = Sprite2D::projection_for(Viewport{0, 0, 1024, 768, 0, 1});
  CHECK(p.m[0][0] == 2.0f / 1024);
  CHECK(p.m[1][1] == -2.0f / 768);
  CHECK(p.m[3][0] == -1.0f / 1024 - 1.0f);
  CHECK(p.m[3][1] == 1.0f / 768 + 1.0f);
}
