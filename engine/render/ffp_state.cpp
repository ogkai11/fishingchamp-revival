#include "engine/render/ffp_state.h"

#include <bit>
#include <cmath>
#include <format>

namespace fc::render {

using namespace d3d9;

Matrix operator*(const Matrix& a, const Matrix& b) {
  Matrix r;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) {
      float s = 0;
      for (int k = 0; k < 4; ++k) s += a.m[i][k] * b.m[k][j];
      r.m[i][j] = s;
    }
  return r;
}

Matrix transpose(const Matrix& in) {
  Matrix r;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) r.m[i][j] = in.m[j][i];
  return r;
}

bool invert(const Matrix& in, Matrix& out) {
  // Gauss-Jordan with partial pivoting, in double for stability.
  double a[4][8];
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) {
      a[i][j] = in.m[i][j];
      a[i][j + 4] = (i == j) ? 1.0 : 0.0;
    }
  for (int c = 0; c < 4; ++c) {
    int p = c;
    for (int r = c + 1; r < 4; ++r)
      if (std::fabs(a[r][c]) > std::fabs(a[p][c])) p = r;
    if (std::fabs(a[p][c]) < 1e-30) return false;
    if (p != c)
      for (int j = 0; j < 8; ++j) std::swap(a[p][j], a[c][j]);
    const double inv = 1.0 / a[c][c];
    for (int j = 0; j < 8; ++j) a[c][j] *= inv;
    for (int r = 0; r < 4; ++r) {
      if (r == c) continue;
      const double f = a[r][c];
      if (f == 0.0) continue;
      for (int j = 0; j < 8; ++j) a[r][j] -= f * a[c][j];
    }
  }
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) out.m[i][j] = static_cast<float>(a[i][j + 4]);
  return true;
}

ColorValue color_from_argb(std::uint32_t argb) {
  return ColorValue{static_cast<float>((argb >> 16) & 0xFF) / 255.0f,
                    static_cast<float>((argb >> 8) & 0xFF) / 255.0f,
                    static_cast<float>(argb & 0xFF) / 255.0f,
                    static_cast<float>((argb >> 24) & 0xFF) / 255.0f};
}

std::uint32_t float_bits(float f) { return std::bit_cast<std::uint32_t>(f); }
float bits_float(std::uint32_t u) { return std::bit_cast<float>(u); }

FfpState FfpState::defaults() {
  FfpState s;
  auto& r = s.render;
  r.fill(0);
  // D3D9 SDK, "D3DRENDERSTATETYPE" default values.
  r[rs::ZENABLE] = 1;  // TRUE: the device is created with an automatic depth buffer
  r[rs::FILLMODE] = fill::SOLID;
  r[rs::SHADEMODE] = shade::GOURAUD;
  r[rs::ZWRITEENABLE] = 1;
  r[rs::LASTPIXEL] = 1;
  r[rs::SRCBLEND] = blend::ONE;
  r[rs::DESTBLEND] = blend::ZERO;
  r[rs::CULLMODE] = cull::CCW;
  r[rs::ZFUNC] = cmp::LESSEQUAL;
  r[rs::ALPHAFUNC] = cmp::ALWAYS;
  r[rs::FOGEND] = float_bits(1.0f);
  r[rs::FOGDENSITY] = float_bits(1.0f);
  r[53] = r[54] = r[55] = 1;                  // STENCILFAIL/ZFAIL/PASS = KEEP
  r[56] = cmp::ALWAYS;                        // STENCILFUNC
  r[58] = r[59] = 0xFFFFFFFFu;                // STENCILMASK, STENCILWRITEMASK
  r[rs::TEXTUREFACTOR] = 0xFFFFFFFFu;
  r[rs::CLIPPING] = 1;
  r[rs::LIGHTING] = 1;
  r[rs::COLORVERTEX] = 1;
  r[rs::LOCALVIEWER] = 1;
  r[rs::DIFFUSEMATERIALSOURCE] = mcs::COLOR1;
  r[rs::SPECULARMATERIALSOURCE] = mcs::COLOR2;
  r[rs::AMBIENTMATERIALSOURCE] = mcs::MATERIAL;
  r[rs::EMISSIVEMATERIALSOURCE] = mcs::MATERIAL;
  r[rs::POINTSIZE] = float_bits(1.0f);
  r[rs::POINTSIZE_MIN] = float_bits(1.0f);
  r[rs::POINTSCALE_A] = float_bits(1.0f);
  r[rs::MULTISAMPLEANTIALIAS] = 1;
  r[162] = 0xFFFFFFFFu;                       // MULTISAMPLEMASK
  r[rs::POINTSIZE_MAX] = float_bits(64.0f);
  r[rs::COLORWRITEENABLE] = 0xF;
  r[rs::BLENDOP] = blendop::ADD;
  r[172] = 3;                                 // POSITIONDEGREE = CUBIC
  r[173] = 1;                                 // NORMALDEGREE = LINEAR
  r[178] = r[179] = float_bits(1.0f);         // MIN/MAXTESSELLATIONLEVEL
  r[182] = float_bits(1.0f);                  // ADAPTIVETESS_Z
  r[186] = r[187] = r[188] = 1;               // CCW_STENCILFAIL/ZFAIL/PASS = KEEP
  r[189] = cmp::ALWAYS;                       // CCW_STENCILFUNC
  r[190] = r[191] = r[192] = 0xF;             // COLORWRITEENABLE1..3
  r[193] = 0xFFFFFFFFu;                       // BLENDFACTOR
  r[rs::SRCBLENDALPHA] = blend::ONE;
  r[rs::DESTBLENDALPHA] = blend::ZERO;
  r[rs::BLENDOPALPHA] = blendop::ADD;

  for (int i = 0; i < kFfpStages; ++i) {
    auto& t = s.stage[i];
    t.fill(0);
    t[tss::COLOROP] = i == 0 ? top::MODULATE : top::DISABLE;
    t[tss::COLORARG1] = ta::TEXTURE;
    t[tss::COLORARG2] = ta::CURRENT;
    t[tss::ALPHAOP] = i == 0 ? top::SELECTARG1 : top::DISABLE;
    t[tss::ALPHAARG1] = ta::TEXTURE;
    t[tss::ALPHAARG2] = ta::CURRENT;
    t[tss::TEXCOORDINDEX] = static_cast<std::uint32_t>(i);
    t[tss::TEXTURETRANSFORMFLAGS] = ttff::DISABLE;
    t[tss::COLORARG0] = ta::CURRENT;
    t[tss::ALPHAARG0] = ta::CURRENT;
    t[tss::RESULTARG] = ta::CURRENT;

    auto& sm = s.sampler[i];
    sm.fill(0);
    sm[samp::ADDRESSU] = sm[samp::ADDRESSV] = sm[samp::ADDRESSW] = taddr::WRAP;
    sm[samp::MAGFILTER] = texf::POINT;
    sm[samp::MINFILTER] = texf::POINT;
    sm[samp::MIPFILTER] = texf::NONE;
    sm[samp::MAXANISOTROPY] = 1;
  }
  // D3D9 default material and lights are all zero; the default light (if enabled without
  // SetLight) is a white directional light pointing down +Z.
  for (auto& l : s.lights) l = Light{};
  return s;
}

Support render_state_support(std::uint32_t state) {
  switch (state) {
    case rs::ZENABLE: case rs::FILLMODE: case rs::ZWRITEENABLE: case rs::ALPHATESTENABLE:
    case rs::SRCBLEND: case rs::DESTBLEND: case rs::CULLMODE: case rs::ZFUNC:
    case rs::ALPHAREF: case rs::ALPHAFUNC: case rs::ALPHABLENDENABLE: case rs::FOGENABLE:
    case rs::SPECULARENABLE: case rs::FOGCOLOR: case rs::FOGTABLEMODE: case rs::FOGSTART:
    case rs::FOGEND: case rs::FOGDENSITY: case rs::RANGEFOGENABLE: case rs::TEXTUREFACTOR:
    case rs::LIGHTING: case rs::AMBIENT: case rs::FOGVERTEXMODE: case rs::COLORVERTEX:
    case rs::LOCALVIEWER: case rs::NORMALIZENORMALS: case rs::DIFFUSEMATERIALSOURCE:
    case rs::SPECULARMATERIALSOURCE: case rs::AMBIENTMATERIALSOURCE:
    case rs::EMISSIVEMATERIALSOURCE: case rs::POINTSIZE: case rs::POINTSIZE_MIN:
    case rs::POINTSPRITEENABLE: case rs::POINTSCALEENABLE: case rs::POINTSCALE_A:
    case rs::POINTSCALE_B: case rs::POINTSCALE_C: case rs::POINTSIZE_MAX:
    case rs::COLORWRITEENABLE: case rs::BLENDOP: case rs::SEPARATEALPHABLENDENABLE:
    case rs::SRCBLENDALPHA: case rs::DESTBLENDALPHA: case rs::BLENDOPALPHA:
      return Support::Emulated;
    case rs::CLIPPING: case rs::DITHERENABLE: case rs::LASTPIXEL:
    case rs::MULTISAMPLEANTIALIAS: case 162 /* MULTISAMPLEMASK */:
      return Support::Ignored;
    default:
      return Support::DefaultOnly;
  }
}

Support stage_state_support(std::uint32_t type) {
  switch (type) {
    case tss::COLOROP: case tss::COLORARG1: case tss::COLORARG2: case tss::ALPHAOP:
    case tss::ALPHAARG1: case tss::ALPHAARG2: case tss::TEXCOORDINDEX:
    case tss::TEXTURETRANSFORMFLAGS: case tss::COLORARG0: case tss::ALPHAARG0:
      return Support::Emulated;
    default:
      return Support::DefaultOnly;
  }
}

Support sampler_state_support(std::uint32_t type) {
  switch (type) {
    case samp::ADDRESSU: case samp::ADDRESSV: case samp::ADDRESSW: case samp::BORDERCOLOR:
    case samp::MAGFILTER: case samp::MINFILTER: case samp::MIPFILTER: case samp::MIPMAPLODBIAS:
    case samp::MAXMIPLEVEL: case samp::MAXANISOTROPY:
      return Support::Emulated;
    default:
      return Support::DefaultOnly;
  }
}

const char* render_state_name(std::uint32_t state) {
  switch (state) {
#define FC_RS(n) case rs::n: return #n;
    FC_RS(ZENABLE) FC_RS(FILLMODE) FC_RS(SHADEMODE) FC_RS(ZWRITEENABLE) FC_RS(ALPHATESTENABLE)
    FC_RS(LASTPIXEL) FC_RS(SRCBLEND) FC_RS(DESTBLEND) FC_RS(CULLMODE) FC_RS(ZFUNC)
    FC_RS(ALPHAREF) FC_RS(ALPHAFUNC) FC_RS(DITHERENABLE) FC_RS(ALPHABLENDENABLE)
    FC_RS(FOGENABLE) FC_RS(SPECULARENABLE) FC_RS(FOGCOLOR) FC_RS(FOGTABLEMODE) FC_RS(FOGSTART)
    FC_RS(FOGEND) FC_RS(FOGDENSITY) FC_RS(RANGEFOGENABLE) FC_RS(STENCILENABLE)
    FC_RS(TEXTUREFACTOR) FC_RS(WRAP0) FC_RS(CLIPPING) FC_RS(LIGHTING) FC_RS(AMBIENT)
    FC_RS(FOGVERTEXMODE) FC_RS(COLORVERTEX) FC_RS(LOCALVIEWER) FC_RS(NORMALIZENORMALS)
    FC_RS(DIFFUSEMATERIALSOURCE) FC_RS(SPECULARMATERIALSOURCE) FC_RS(AMBIENTMATERIALSOURCE)
    FC_RS(EMISSIVEMATERIALSOURCE) FC_RS(VERTEXBLEND) FC_RS(CLIPPLANEENABLE) FC_RS(POINTSIZE)
    FC_RS(POINTSIZE_MIN) FC_RS(POINTSPRITEENABLE) FC_RS(POINTSCALEENABLE) FC_RS(POINTSCALE_A)
    FC_RS(POINTSCALE_B) FC_RS(POINTSCALE_C) FC_RS(MULTISAMPLEANTIALIAS) FC_RS(POINTSIZE_MAX)
    FC_RS(INDEXEDVERTEXBLENDENABLE) FC_RS(COLORWRITEENABLE) FC_RS(BLENDOP)
    FC_RS(SCISSORTESTENABLE) FC_RS(ENABLEADAPTIVETESSELLATION) FC_RS(SRGBWRITEENABLE)
    FC_RS(SEPARATEALPHABLENDENABLE) FC_RS(SRCBLENDALPHA) FC_RS(DESTBLENDALPHA)
    FC_RS(BLENDOPALPHA)
#undef FC_RS
    default: {
      static thread_local std::string buf;
      buf = std::format("RS_{}", state);
      return buf.c_str();
    }
  }
}

}  // namespace fc::render
