// The Direct3D 9 fixed-function state the original client drives (R1 census, docs/ffp_states.md).
//
// FfpState is a plain copy of the D3D9 device state that matters: render states, texture stage
// states and sampler states for 2 stages, the transforms, the material and the lights. It starts
// with the D3D9 defaults (D3D9 SDK "Render States" / "Texture Stage States" default values), so a
// ported call sequence produces the same effective state as on the original device.
//
// The structs Matrix, ColorValue, Material and Light have the same memory layout as D3DMATRIX,
// D3DCOLORVALUE, D3DMATERIAL9 and D3DLIGHT9 (the D3D9 reference tool static_asserts this).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "engine/render/d3d9_enums.h"

namespace fc::render {

inline constexpr int kFfpStages = 2;     // census: only stages 0 and 1 are ever set
inline constexpr int kFfpMaxLights = 8;  // D3D9 hardware limit for simultaneously enabled lights
inline constexpr int kFfpLightSlots = 16;

// D3DMATRIX: row-major, row vectors (v' = v * M), like D3DX.
struct Matrix {
  float m[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};

  static Matrix identity() { return Matrix{}; }
  friend bool operator==(const Matrix&, const Matrix&) = default;
};
Matrix operator*(const Matrix& a, const Matrix& b);  // a then b (D3DXMatrixMultiply)
bool invert(const Matrix& in, Matrix& out);          // false when singular
Matrix transpose(const Matrix& in);

struct ColorValue {  // D3DCOLORVALUE
  float r = 0, g = 0, b = 0, a = 0;
  friend bool operator==(const ColorValue&, const ColorValue&) = default;
};

struct Material {  // D3DMATERIAL9
  ColorValue diffuse, ambient, specular, emissive;
  float power = 0;
  friend bool operator==(const Material&, const Material&) = default;
};

struct Light {  // D3DLIGHT9
  std::uint32_t type = d3d9::light::DIRECTIONAL;
  ColorValue diffuse{1, 1, 1, 0}, specular, ambient;
  float position[3] = {0, 0, 0};
  float direction[3] = {0, 0, 1};
  float range = 0, falloff = 0;
  float attenuation0 = 0, attenuation1 = 0, attenuation2 = 0;
  float theta = 0, phi = 0;
  friend bool operator==(const Light&, const Light&) = default;
};

struct Viewport {  // D3DVIEWPORT9
  std::uint32_t x = 0, y = 0, width = 0, height = 0;
  float min_z = 0.0f, max_z = 1.0f;
  friend bool operator==(const Viewport&, const Viewport&) = default;
};

// D3DCOLOR (0xAARRGGBB) -> float RGBA.
ColorValue color_from_argb(std::uint32_t argb);

struct FfpState {
  std::array<std::uint32_t, d3d9::rs::kCount> render{};
  std::array<std::array<std::uint32_t, d3d9::tss::kCount>, kFfpStages> stage{};
  std::array<std::array<std::uint32_t, d3d9::samp::kCount>, kFfpStages> sampler{};
  Matrix world, view, projection;
  std::array<Matrix, kFfpStages> texture_transform;
  Material material;
  std::array<Light, kFfpLightSlots> lights{};
  std::array<bool, kFfpLightSlots> light_enabled{};

  // The D3D9 device defaults (what a freshly created device reports).
  static FfpState defaults();
};

// Float render states (FOGSTART, POINTSIZE, ...) are passed as the bit pattern of a float.
std::uint32_t float_bits(float f);
float bits_float(std::uint32_t u);

// How the emulation treats each state, as listed in docs/ffp_states.md.
enum class Support : std::uint8_t {
  Emulated,      // implemented in FfpDevice / ffp.hlsl
  Ignored,       // accepted, has no visible effect on D3D11 (e.g. CLIPPING, DITHERENABLE)
  DefaultOnly,   // only the D3D9 default value is supported; other values are reported
};
Support render_state_support(std::uint32_t state);
Support stage_state_support(std::uint32_t type);
Support sampler_state_support(std::uint32_t type);
const char* render_state_name(std::uint32_t state);  // "ALPHABLENDENABLE" or "RS_<n>"

}  // namespace fc::render
