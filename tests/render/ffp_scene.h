// The synthetic fixed-function scene behind render.ffp_lit (R1 acceptance).
//
// The scene is written once against a D3D9-shaped API (method names of IDirect3DDevice9) and
// rendered twice:
//   - a reference program renders it through the REAL Direct3D 9 fixed-function pipeline
//     and writes tests/render/golden/ffp_lit.png (the committed golden);
//   - tests/render/test_ffp.cpp renders it through FfpDevice on WARP and compares (RMSE <= 1).
// Everything is synthetic (procedural textures and meshes): no game content.
//
// It exercises the states of the R1 census (docs/ffp_states.md) the way the client uses them:
// LINEAR samplers set once, a directional sun + a point light with material and
// RS_AMBIENT, linear vertex fog with the client's fog
// colour 0xE3DDDD, specular, a projected texture on stage 1 through
// TCI_CAMERASPACEPOSITION + COUNT4|PROJECTED, a TFACTOR-faded alpha
// tested billboard, point sprites with POINTSCALE
// the lit untextured fishing-line strip, and pre-transformed 2D quads/fans with
// the D3D9 -0.5 pixel convention.
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_state.h"

namespace fc::test::ffp_scene {

inline constexpr int kWidth = 320;
inline constexpr int kHeight = 240;

using fc::render::Light;
using fc::render::Material;
using fc::render::Matrix;

inline Matrix perspective_fov_lh(float fovy, float aspect, float zn, float zf) {
  // D3DXMatrixPerspectiveFovLH
  Matrix m;
  const float ys = 1.0f / std::tan(fovy * 0.5f);
  const float xs = ys / aspect;
  m.m[0][0] = xs; m.m[0][1] = 0; m.m[0][2] = 0; m.m[0][3] = 0;
  m.m[1][0] = 0; m.m[1][1] = ys; m.m[1][2] = 0; m.m[1][3] = 0;
  m.m[2][0] = 0; m.m[2][1] = 0; m.m[2][2] = zf / (zf - zn); m.m[2][3] = 1;
  m.m[3][0] = 0; m.m[3][1] = 0; m.m[3][2] = -zn * zf / (zf - zn); m.m[3][3] = 0;
  return m;
}

inline Matrix look_at_lh(const float eye[3], const float at[3], const float up[3]) {
  // D3DXMatrixLookAtLH
  float z[3] = {at[0] - eye[0], at[1] - eye[1], at[2] - eye[2]};
  float zl = std::sqrt(z[0] * z[0] + z[1] * z[1] + z[2] * z[2]);
  for (float& v : z) v /= zl;
  float x[3] = {up[1] * z[2] - up[2] * z[1], up[2] * z[0] - up[0] * z[2], up[0] * z[1] - up[1] * z[0]};
  float xl = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
  for (float& v : x) v /= xl;
  const float y[3] = {z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
  Matrix m;
  for (int i = 0; i < 3; ++i) {
    m.m[i][0] = x[i];
    m.m[i][1] = y[i];
    m.m[i][2] = z[i];
    m.m[i][3] = 0;
  }
  m.m[3][0] = -(x[0] * eye[0] + x[1] * eye[1] + x[2] * eye[2]);
  m.m[3][1] = -(y[0] * eye[0] + y[1] * eye[1] + y[2] * eye[2]);
  m.m[3][2] = -(z[0] * eye[0] + z[1] * eye[1] + z[2] * eye[2]);
  m.m[3][3] = 1;
  return m;
}

inline Matrix translation(float x, float y, float z) {
  Matrix m;
  m.m[3][0] = x;
  m.m[3][1] = y;
  m.m[3][2] = z;
  return m;
}

inline Matrix rotation_y(float a) {
  Matrix m;
  m.m[0][0] = std::cos(a);
  m.m[0][2] = -std::sin(a);
  m.m[2][0] = std::sin(a);
  m.m[2][2] = std::cos(a);
  return m;
}

inline std::uint8_t to8(float v) {
  v = v < 0 ? 0 : (v > 1 ? 1 : v);
  return static_cast<std::uint8_t>(v * 255.0f + 0.5f);
}

// ---- synthetic textures (BGRA8, rows top to bottom)
struct TexData {
  int w = 0, h = 0;
  std::vector<std::uint8_t> bgra;
};

inline TexData make_pattern() {  // smooth bands and rings, opaque
  TexData t{64, 64, {}};
  t.bgra.resize(64 * 64 * 4);
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 64; ++x) {
      const float fx = x / 64.0f, fy = y / 64.0f;
      const float r = 0.55f + 0.35f * std::sin(fx * 6.2831853f * 2.0f);
      const float g = 0.50f + 0.30f * std::sin(fy * 6.2831853f * 3.0f + 1.0f);
      const float dx = fx - 0.5f, dy = fy - 0.5f;
      const float b = 0.45f + 0.40f * std::cos(std::sqrt(dx * dx + dy * dy) * 6.2831853f * 2.5f);
      std::uint8_t* p = &t.bgra[(y * 64 + x) * 4];
      p[0] = to8(b);
      p[1] = to8(g);
      p[2] = to8(r);
      p[3] = 255;
    }
  return t;
}

inline TexData make_spot() {  // projected light spot: white centre, black edge
  TexData t{64, 64, {}};
  t.bgra.resize(64 * 64 * 4);
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 64; ++x) {
      const float dx = (x + 0.5f) / 32.0f - 1.0f, dy = (y + 0.5f) / 32.0f - 1.0f;
      const float d = std::sqrt(dx * dx + dy * dy);
      const float v = 0.35f + 0.65f * (d < 1 ? (1 - d) * (1 - d) * 1.6f : 0.0f);
      std::uint8_t* p = &t.bgra[(y * 64 + x) * 4];
      p[0] = to8(v * 0.8f);
      p[1] = to8(v * 0.95f);
      p[2] = to8(v);
      p[3] = 255;
    }
  return t;
}

inline TexData make_sprite() {  // particle: white with a soft alpha falloff
  TexData t{32, 32, {}};
  t.bgra.resize(32 * 32 * 4);
  for (int y = 0; y < 32; ++y)
    for (int x = 0; x < 32; ++x) {
      const float dx = (x + 0.5f) / 16.0f - 1.0f, dy = (y + 0.5f) / 16.0f - 1.0f;
      const float d = std::sqrt(dx * dx + dy * dy);
      const float a = d < 1 ? (1 - d) * (1 - d) : 0.0f;
      std::uint8_t* p = &t.bgra[(y * 32 + x) * 4];
      p[0] = 255;
      p[1] = 240;
      p[2] = 200;
      p[3] = to8(a);
    }
  return t;
}

inline TexData make_ui() {  // 2D panel: colour gradient, alpha steps (incl. 0 and 255)
  TexData t{64, 32, {}};
  t.bgra.resize(64 * 32 * 4);
  for (int y = 0; y < 32; ++y)
    for (int x = 0; x < 64; ++x) {
      std::uint8_t* p = &t.bgra[(y * 64 + x) * 4];
      p[0] = static_cast<std::uint8_t>(x * 4);
      p[1] = static_cast<std::uint8_t>(255 - y * 8);
      p[2] = static_cast<std::uint8_t>((x * 4 + y * 8) & 0xFF);
      p[3] = static_cast<std::uint8_t>((x / 8) * 36 + (x >= 56 ? 3 : 0));  // 0, 36, ... 255
    }
  return t;
}

// ---- vertex structs (FVF layouts)
struct VNT { float x, y, z, nx, ny, nz, u, v; };                 // 0x112 XYZ|NORMAL|TEX1
struct VND { float x, y, z, nx, ny, nz; std::uint32_t c; };      // 0x052 XYZ|NORMAL|DIFFUSE
struct VDT { float x, y, z; std::uint32_t c; float u, v; };      // 0x142 XYZ|DIFFUSE|TEX1
struct VD { float x, y, z; std::uint32_t c; };                   // 0x042 XYZ|DIFFUSE
struct VRDT { float x, y, z, rhw; std::uint32_t c; float u, v; };  // 0x144 XYZRHW|DIFFUSE|TEX1
struct VRT { float x, y, z, rhw; float u, v; };                  // 0x104 XYZRHW|TEX1

template <class A>
void draw(A& d) {
  using namespace fc::render::d3d9;
  using fc::render::float_bits;
  const auto tex_pattern = d.create_texture(make_pattern(), 0);
  const auto tex_spot = d.create_texture(make_spot(), 1);
  const auto tex_sprite = d.create_texture(make_sprite(), 1);
  const auto tex_ui = d.create_texture(make_ui(), 1);

  d.Clear(clear::TARGET | clear::ZBUFFER, 0xFF304050u, 1.0f, 0);

  // device init states.
  d.SetRenderState(rs::ZENABLE, 1);
  d.SetRenderState(rs::ZWRITEENABLE, 1);
  for (std::uint32_t s = 0; s < 2; ++s) {
    d.SetSamplerState(s, samp::MAGFILTER, texf::LINEAR);
    d.SetSamplerState(s, samp::MINFILTER, texf::LINEAR);
  }
  d.SetSamplerState(0, samp::MIPFILTER, texf::LINEAR);

  const float eye[3] = {0.0f, 2.2f, -6.0f}, at[3] = {0.0f, 0.6f, 2.0f}, up[3] = {0, 1, 0};
  const Matrix view = look_at_lh(eye, at, up);
  // R02 §2.5: FOV pi/4, near 0.1, far 150.
  const Matrix proj = perspective_fov_lh(0.78539819f, static_cast<float>(kWidth) / kHeight, 0.1f, 150.0f);
  d.SetTransform(ts::VIEW, view);
  d.SetTransform(ts::PROJECTION, proj);

  // Lights and material.
  Light sun;
  sun.type = light::DIRECTIONAL;
  sun.diffuse = {1.0f, 0.95f, 0.85f, 1.0f};
  sun.specular = {1.0f, 1.0f, 1.0f, 1.0f};
  sun.ambient = {0.20f, 0.20f, 0.25f, 1.0f};
  sun.direction[0] = -0.45f; sun.direction[1] = -1.0f; sun.direction[2] = 0.55f;
  d.SetLight(0, sun);
  d.LightEnable(0, true);
  Light lamp;
  lamp.type = light::POINT;
  lamp.diffuse = {0.9f, 0.45f, 0.15f, 1.0f};
  lamp.specular = {0.5f, 0.3f, 0.1f, 1.0f};
  lamp.ambient = {0.05f, 0.02f, 0.0f, 1.0f};
  lamp.position[0] = 2.2f; lamp.position[1] = 1.6f; lamp.position[2] = -0.8f;
  lamp.range = 9.0f;
  lamp.attenuation0 = 0.4f; lamp.attenuation1 = 0.25f; lamp.attenuation2 = 0.04f;
  d.SetLight(1, lamp);
  d.LightEnable(1, true);
  Material mat;
  mat.diffuse = {1, 1, 1, 1};
  mat.ambient = {1, 1, 1, 1};
  mat.specular = {0.7f, 0.7f, 0.7f, 1.0f};
  mat.emissive = {0.02f, 0.02f, 0.05f, 0.0f};
  mat.power = 20.0f;
  d.SetMaterial(mat);
  d.SetRenderState(rs::AMBIENT, 0xFF282830u);
  d.SetRenderState(rs::LIGHTING, 1);

  // linear vertex fog, colour 0xE3DDDD.
  d.SetRenderState(rs::FOGENABLE, 1);
  d.SetRenderState(rs::FOGCOLOR, 0x00E3DDDDu);
  d.SetRenderState(rs::FOGVERTEXMODE, fog::LINEAR);
  d.SetRenderState(rs::FOGSTART, float_bits(5.0f));
  d.SetRenderState(rs::FOGEND, float_bits(26.0f));

  // ---- ground: lit vertex colours (COLOR1), projected spot texture on stage 1.
  {
    std::vector<VND> v;
    std::vector<std::uint16_t> idx;
    const int n = 24;
    for (int j = 0; j <= n; ++j)
      for (int i = 0; i <= n; ++i) {
        const float x = -9.0f + 18.0f * i / n, z = -3.0f + 34.0f * j / n;
        const float y = 0.15f * std::sin(x * 0.9f) * std::cos(z * 0.5f);
        const float r = 0.35f + 0.25f * std::sin(x * 0.7f), g = 0.55f + 0.2f * std::cos(z * 0.4f);
        const std::uint32_t c = 0xFF000000u | (std::uint32_t{to8(r)} << 16) |
                                (std::uint32_t{to8(g)} << 8) | to8(0.3f);
        // Analytic normal of the height field.
        const float dydx = 0.15f * 0.9f * std::cos(x * 0.9f) * std::cos(z * 0.5f);
        const float dydz = -0.15f * 0.5f * std::sin(x * 0.9f) * std::sin(z * 0.5f);
        float nx = -dydx, ny = 1.0f, nz = -dydz;
        const float l = std::sqrt(nx * nx + ny * ny + nz * nz);
        nx /= l; ny /= l; nz /= l;
        v.push_back({x, y, z, nx, ny, nz, c});
      }
    for (int j = 0; j < n; ++j)
      for (int i = 0; i < n; ++i) {
        const auto a = static_cast<std::uint16_t>(j * (n + 1) + i);
        const auto b = static_cast<std::uint16_t>(a + 1);
        const auto c = static_cast<std::uint16_t>(a + n + 1);
        const auto e = static_cast<std::uint16_t>(c + 1);
        // Clockwise when seen from above (front faces in D3D9).
        idx.insert(idx.end(), {a, c, b, b, c, e});
      }
    d.SetTransform(ts::WORLD, Matrix::identity());
    d.SetRenderState(rs::SPECULARENABLE, 0);
    d.SetTexture(0, nullptr);
    d.SetTextureStageState(0, tss::COLOROP, top::SELECTARG1);
    d.SetTextureStageState(0, tss::COLORARG1, ta::DIFFUSE);
    d.SetTextureStageState(0, tss::ALPHAOP, top::SELECTARG1);
    d.SetTextureStageState(0, tss::ALPHAARG1, ta::DIFFUSE);
    // Stage 1: spot projected from above (camera space position -> light clip -> [0,1]).
    const float leye[3] = {1.0f, 9.0f, 3.0f}, lat[3] = {0.5f, 0.0f, 4.0f}, lup[3] = {0, 0, 1};
    const Matrix lview = look_at_lh(leye, lat, lup);
    const Matrix lproj = perspective_fov_lh(0.9f, 1.0f, 1.0f, 50.0f);
    Matrix bias;
    bias.m[0][0] = 0.5f; bias.m[1][1] = -0.5f; bias.m[3][0] = 0.5f; bias.m[3][1] = 0.5f;
    Matrix inv_view;
    fc::render::invert(view, inv_view);
    d.SetTransform(ts::TEXTURE1, inv_view * lview * lproj * bias);
    d.SetTexture(1, tex_spot);
    d.SetTextureStageState(1, tss::TEXCOORDINDEX, tci::CAMERASPACEPOSITION);
    d.SetTextureStageState(1, tss::TEXTURETRANSFORMFLAGS, ttff::COUNT4 | ttff::PROJECTED);
    d.SetTextureStageState(1, tss::COLOROP, top::MODULATE);
    d.SetTextureStageState(1, tss::COLORARG1, ta::TEXTURE);
    d.SetTextureStageState(1, tss::COLORARG2, ta::CURRENT);
    d.SetTextureStageState(1, tss::ALPHAOP, top::DISABLE);
    d.SetSamplerState(1, samp::ADDRESSU, taddr::CLAMP);
    d.SetSamplerState(1, samp::ADDRESSV, taddr::CLAMP);
    d.SetFVF(fvf::XYZ | fvf::NORMAL | fvf::DIFFUSE);
    d.DrawIndexedPrimitiveUP(pt::TRIANGLELIST, 0, static_cast<std::uint32_t>(v.size()),
                             static_cast<std::uint32_t>(idx.size() / 3), idx.data(), fmt::INDEX16,
                             v.data(), sizeof(VND));
    d.SetTexture(1, nullptr);
    d.SetTextureStageState(1, tss::COLOROP, top::DISABLE);
    d.SetTextureStageState(1, tss::TEXCOORDINDEX, 1);
    d.SetTextureStageState(1, tss::TEXTURETRANSFORMFLAGS, ttff::DISABLE);
  }

  // ---- sphere: textured (mipmapped LINEAR), lit, specular.
  {
    std::vector<VNT> v;
    std::vector<std::uint16_t> idx;
    const int sl = 32, st = 20;
    for (int j = 0; j <= st; ++j) {
      const float ph = 3.14159265f * j / st;
      for (int i = 0; i <= sl; ++i) {
        const float th = 6.2831853f * i / sl;
        const float nx = std::sin(ph) * std::cos(th), ny = std::cos(ph), nz = std::sin(ph) * std::sin(th);
        v.push_back({nx * 1.1f, ny * 1.1f, nz * 1.1f, nx, ny, nz, 2.0f * i / sl, 1.0f * j / st});
      }
    }
    for (int j = 0; j < st; ++j)
      for (int i = 0; i < sl; ++i) {
        const auto a = static_cast<std::uint16_t>(j * (sl + 1) + i);
        const auto b = static_cast<std::uint16_t>(a + 1);
        const auto c = static_cast<std::uint16_t>(a + sl + 1);
        const auto e = static_cast<std::uint16_t>(c + 1);
        idx.insert(idx.end(), {a, b, c, b, e, c});
      }
    d.SetTransform(ts::WORLD, rotation_y(0.6f) * translation(-0.9f, 1.25f, 1.5f));
    d.SetRenderState(rs::SPECULARENABLE, 1);
    d.SetTexture(0, tex_pattern);
    d.SetTextureStageState(0, tss::COLOROP, top::MODULATE);
    d.SetTextureStageState(0, tss::COLORARG1, ta::TEXTURE);
    d.SetTextureStageState(0, tss::COLORARG2, ta::DIFFUSE);
    d.SetTextureStageState(0, tss::ALPHAOP, top::SELECTARG1);
    d.SetTextureStageState(0, tss::ALPHAARG1, ta::TEXTURE);
    d.SetFVF(fvf::XYZ | fvf::NORMAL | fvf::TEX1);
    d.DrawIndexedPrimitiveUP(pt::TRIANGLELIST, 0, static_cast<std::uint32_t>(v.size()),
                             static_cast<std::uint32_t>(idx.size() / 3), idx.data(), fmt::INDEX16,
                             v.data(), sizeof(VNT));
    d.SetRenderState(rs::SPECULARENABLE, 0);
    // A second, far sphere deep in the fog.
    d.SetTransform(ts::WORLD, translation(4.0f, 1.6f, 15.0f));
    d.DrawIndexedPrimitiveUP(pt::TRIANGLELIST, 0, static_cast<std::uint32_t>(v.size()),
                             static_cast<std::uint32_t>(idx.size() / 3), idx.data(), fmt::INDEX16,
                             v.data(), sizeof(VNT));
  }

  // ---- fishing line: lighting on, no texture, XYZ|DIFFUSE line strip.
  {
    std::vector<VD> v;
    for (int i = 0; i <= 24; ++i) {
      const float t = i / 24.0f;
      v.push_back({1.2f + 1.6f * t, 2.6f - 2.6f * t * t + 0.3f * t, -1.0f + 5.0f * t, 0xC0FFFFFFu});
    }
    d.SetTransform(ts::WORLD, Matrix::identity());
    d.SetRenderState(rs::LIGHTING, 1);
    d.SetRenderState(rs::ALPHABLENDENABLE, 0);
    d.SetTexture(0, nullptr);
    d.SetTextureStageState(0, tss::COLOROP, top::MODULATE);
    d.SetTextureStageState(0, tss::COLORARG1, ta::TEXTURE);
    d.SetTextureStageState(0, tss::COLORARG2, ta::CURRENT);
    d.SetFVF(fvf::XYZ | fvf::DIFFUSE);
    d.DrawPrimitiveUP(pt::LINESTRIP, 24, v.data(), sizeof(VD));
  }

  d.SetRenderState(rs::LIGHTING, 0);

  // ---- billboard (style): TFACTOR alpha fade, alpha test, blend.
  {
    const VDT q[4] = {{-2.6f, 2.4f, 3.0f, 0xFFFFFFFFu, 0, 0},
                      {-0.6f, 2.4f, 3.0f, 0xFFFFFFFFu, 1, 0},
                      {-2.6f, 1.4f, 3.0f, 0xFFFFFFFFu, 0, 1},
                      {-0.6f, 1.4f, 3.0f, 0xFFFFFFFFu, 1, 1}};
    d.SetTexture(0, tex_ui);
    d.SetRenderState(rs::ALPHABLENDENABLE, 1);
    d.SetRenderState(rs::SRCBLEND, blend::SRCALPHA);
    d.SetRenderState(rs::DESTBLEND, blend::INVSRCALPHA);
    d.SetRenderState(rs::ALPHATESTENABLE, 1);
    d.SetRenderState(rs::ALPHAREF, 8);
    d.SetRenderState(rs::ALPHAFUNC, cmp::GREATEREQUAL);
    d.SetRenderState(rs::ZWRITEENABLE, 0);
    d.SetRenderState(rs::TEXTUREFACTOR, 0xA0FFFFFFu);
    d.SetTextureStageState(0, tss::COLOROP, top::MODULATE);
    d.SetTextureStageState(0, tss::COLORARG1, ta::TEXTURE);
    d.SetTextureStageState(0, tss::COLORARG2, ta::DIFFUSE);
    d.SetTextureStageState(0, tss::ALPHAOP, top::MODULATE);
    d.SetTextureStageState(0, tss::ALPHAARG1, ta::TFACTOR);
    d.SetTextureStageState(0, tss::ALPHAARG2, ta::TEXTURE);
    d.SetRenderState(rs::CULLMODE, cull::NONE);
    d.SetFVF(fvf::XYZ | fvf::DIFFUSE | fvf::TEX1);
    d.DrawPrimitiveUP(pt::TRIANGLESTRIP, 2, q, sizeof(VDT));
    d.SetRenderState(rs::ALPHATESTENABLE, 0);
    d.SetRenderState(rs::CULLMODE, cull::CCW);
  }

  // ---- point sprites (style): additive, scaled with distance.
  {
    std::vector<VD> v;
    for (int i = 0; i < 14; ++i) {
      const float a = i * 0.45f;
      v.push_back({1.8f + 0.9f * std::cos(a), 0.6f + 0.12f * i, 2.0f + 0.9f * std::sin(a),
                   0xFF000000u | (std::uint32_t{to8(0.5f + 0.035f * i)} << 16) | 0x00A06000u});
    }
    d.SetTexture(0, tex_sprite);
    d.SetRenderState(rs::SRCBLEND, blend::SRCALPHA);
    d.SetRenderState(rs::DESTBLEND, blend::ONE);
    d.SetRenderState(rs::POINTSPRITEENABLE, 1);
    d.SetRenderState(rs::POINTSCALEENABLE, 1);
    d.SetRenderState(rs::POINTSIZE, float_bits(0.35f));
    d.SetRenderState(rs::POINTSIZE_MIN, float_bits(1.0f));
    d.SetRenderState(rs::POINTSCALE_A, float_bits(0.0f));
    d.SetRenderState(rs::POINTSCALE_B, float_bits(0.0f));
    d.SetRenderState(rs::POINTSCALE_C, float_bits(1.0f));
    d.SetTextureStageState(0, tss::COLOROP, top::MODULATE);
    d.SetTextureStageState(0, tss::COLORARG1, ta::TEXTURE);
    d.SetTextureStageState(0, tss::COLORARG2, ta::DIFFUSE);
    d.SetTextureStageState(0, tss::ALPHAOP, top::MODULATE);
    d.SetTextureStageState(0, tss::ALPHAARG1, ta::TEXTURE);
    d.SetTextureStageState(0, tss::ALPHAARG2, ta::DIFFUSE);
    d.SetFVF(fvf::XYZ | fvf::DIFFUSE);
    d.DrawPrimitiveUP(pt::POINTLIST, static_cast<std::uint32_t>(v.size()), v.data(), sizeof(VD));
    d.SetRenderState(rs::POINTSPRITEENABLE, 0);
    d.SetRenderState(rs::POINTSCALEENABLE, 0);
    d.SetRenderState(rs::ZWRITEENABLE, 1);
  }

  // ---- 2D (the client turns fog off before its 2D passes).
  d.SetRenderState(rs::FOGENABLE, 0);
  d.SetRenderState(rs::ZENABLE, 0);
  d.SetRenderState(rs::SRCBLEND, blend::SRCALPHA);
  d.SetRenderState(rs::DESTBLEND, blend::INVSRCALPHA);
  {
    // XYZRHW|DIFFUSE|TEX1 quad at integer pixels - 0.5, POINT filtered: an exact 64x32 blit
    // modulated by a vertex colour.
    const float x = 8 - 0.5f, y = 200 - 0.5f;
    const VRDT q[4] = {{x, y, 0, 1, 0xFFFFFFFFu, 0, 0},
                       {x + 64, y, 0, 1, 0xFFFFC080u, 1, 0},
                       {x, y + 32, 0, 1, 0xFF80C0FFu, 0, 1},
                       {x + 64, y + 32, 0, 1, 0xFFFFFFFFu, 1, 1}};
    d.SetSamplerState(0, samp::MAGFILTER, texf::POINT);
    d.SetSamplerState(0, samp::MINFILTER, texf::POINT);
    d.SetSamplerState(0, samp::MIPFILTER, texf::NONE);
    d.SetTexture(0, tex_ui);
    d.SetTextureStageState(0, tss::ALPHAOP, top::SELECTARG1);
    d.SetTextureStageState(0, tss::ALPHAARG1, ta::TEXTURE);
    d.SetFVF(fvf::XYZRHW | fvf::DIFFUSE | fvf::TEX1);
    d.DrawPrimitiveUP(pt::TRIANGLESTRIP, 2, q, sizeof(VRDT));
  }
  {
    // XYZRHW|TEX1 triangle fan (tension HUD style): TFACTOR-faded, CLAMP.
    const float cx = 250, cy = 205, r = 28;
    VRT f[10];
    f[0] = {cx - 0.5f, cy - 0.5f, 0, 1, 0.5f, 0.5f};
    for (int i = 0; i < 9; ++i) {
      const float a = -2.4f + 4.8f * i / 8.0f;
      f[i + 1] = {cx - 0.5f + r * std::sin(a), cy - 0.5f - r * std::cos(a), 0, 1,
                  0.5f + 0.5f * std::sin(a), 0.5f - 0.5f * std::cos(a)};
    }
    d.SetSamplerState(0, samp::MAGFILTER, texf::LINEAR);
    d.SetSamplerState(0, samp::MINFILTER, texf::LINEAR);
    d.SetSamplerState(0, samp::ADDRESSU, taddr::CLAMP);
    d.SetSamplerState(0, samp::ADDRESSV, taddr::CLAMP);
    d.SetTexture(0, tex_pattern);
    d.SetRenderState(rs::TEXTUREFACTOR, 0xC0FFFFFFu);
    d.SetTextureStageState(0, tss::COLOROP, top::MODULATE);
    d.SetTextureStageState(0, tss::COLORARG1, ta::TEXTURE);
    d.SetTextureStageState(0, tss::COLORARG2, ta::CURRENT);
    d.SetTextureStageState(0, tss::ALPHAOP, top::MODULATE);
    d.SetTextureStageState(0, tss::ALPHAARG1, ta::TFACTOR);
    d.SetTextureStageState(0, tss::ALPHAARG2, ta::TEXTURE);
    d.SetFVF(fvf::XYZRHW | fvf::TEX1);
    d.DrawPrimitiveUP(pt::TRIANGLEFAN, 8, f, sizeof(VRT));
  }
  {
    // No texture bound, default stage 0 (MODULATE TEXTURE x CURRENT): what does D3D9 read?
    const VRDT q[4] = {{295.5f, 8.5f, 0, 1, 0xFFFF4020u, 0, 0},
                       {311.5f, 8.5f, 0, 1, 0xFFFF4020u, 1, 0},
                       {295.5f, 24.5f, 0, 1, 0xFF20FF40u, 0, 1},
                       {311.5f, 24.5f, 0, 1, 0xFF20FF40u, 1, 1}};
    d.SetRenderState(rs::ALPHABLENDENABLE, 0);
    d.SetTexture(0, nullptr);
    d.SetTextureStageState(0, tss::COLOROP, top::MODULATE);
    d.SetTextureStageState(0, tss::COLORARG1, ta::TEXTURE);
    d.SetTextureStageState(0, tss::COLORARG2, ta::CURRENT);
    d.SetTextureStageState(0, tss::ALPHAOP, top::SELECTARG1);
    d.SetTextureStageState(0, tss::ALPHAARG1, ta::TEXTURE);
    d.SetFVF(fvf::XYZRHW | fvf::DIFFUSE | fvf::TEX1);
    d.DrawPrimitiveUP(pt::TRIANGLESTRIP, 2, q, sizeof(VRDT));
  }
}

}  // namespace fc::test::ffp_scene
