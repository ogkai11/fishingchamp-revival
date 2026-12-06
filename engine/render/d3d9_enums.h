// Direct3D 9 fixed-function constants, with the exact numeric values of d3d9types.h.
//
// The original client is pure fixed-function D3D9 (R02 §3.2). Ported call sites pass the same
// numbers they passed to IDirect3DDevice9 (for example SetRenderState(0x1b, 1) is
// set_render_state(rs::ALPHABLENDENABLE, TRUE)), so these names keep the D3D9 spelling.
// Only the subset that docs/ffp_states.md lists (the R1 census) is emulated; the rest is named
// so an unsupported value can be reported by name.
#pragma once

#include <cstdint>

namespace fc::render::d3d9 {

// D3DRENDERSTATETYPE
namespace rs {
enum : std::uint32_t {
  ZENABLE = 7, FILLMODE = 8, SHADEMODE = 9, ZWRITEENABLE = 14, ALPHATESTENABLE = 15,
  LASTPIXEL = 16, SRCBLEND = 19, DESTBLEND = 20, CULLMODE = 22, ZFUNC = 23, ALPHAREF = 24,
  ALPHAFUNC = 25, DITHERENABLE = 26, ALPHABLENDENABLE = 27, FOGENABLE = 28,
  SPECULARENABLE = 29, FOGCOLOR = 34, FOGTABLEMODE = 35, FOGSTART = 36, FOGEND = 37,
  FOGDENSITY = 38, RANGEFOGENABLE = 48, STENCILENABLE = 52, TEXTUREFACTOR = 60, WRAP0 = 128,
  CLIPPING = 136, LIGHTING = 137, AMBIENT = 139, FOGVERTEXMODE = 140, COLORVERTEX = 141,
  LOCALVIEWER = 142, NORMALIZENORMALS = 143, DIFFUSEMATERIALSOURCE = 145,
  SPECULARMATERIALSOURCE = 146, AMBIENTMATERIALSOURCE = 147, EMISSIVEMATERIALSOURCE = 148,
  VERTEXBLEND = 151, CLIPPLANEENABLE = 152, POINTSIZE = 154, POINTSIZE_MIN = 155,
  POINTSPRITEENABLE = 156, POINTSCALEENABLE = 157, POINTSCALE_A = 158, POINTSCALE_B = 159,
  POINTSCALE_C = 160, MULTISAMPLEANTIALIAS = 161, POINTSIZE_MAX = 166,
  INDEXEDVERTEXBLENDENABLE = 167, COLORWRITEENABLE = 168, BLENDOP = 171,
  SCISSORTESTENABLE = 174, ENABLEADAPTIVETESSELLATION = 184, SRGBWRITEENABLE = 194,
  SEPARATEALPHABLENDENABLE = 206, SRCBLENDALPHA = 207, DESTBLENDALPHA = 208,
  BLENDOPALPHA = 209,
  kCount = 210,  // array size (largest D3DRS value + 1)
};
}  // namespace rs

// D3DTEXTURESTAGESTATETYPE
namespace tss {
enum : std::uint32_t {
  COLOROP = 1, COLORARG1 = 2, COLORARG2 = 3, ALPHAOP = 4, ALPHAARG1 = 5, ALPHAARG2 = 6,
  TEXCOORDINDEX = 11, TEXTURETRANSFORMFLAGS = 24, COLORARG0 = 26, ALPHAARG0 = 27,
  RESULTARG = 28, CONSTANT = 32,
  kCount = 33,
};
}  // namespace tss

// D3DSAMPLERSTATETYPE
namespace samp {
enum : std::uint32_t {
  ADDRESSU = 1, ADDRESSV = 2, ADDRESSW = 3, BORDERCOLOR = 4, MAGFILTER = 5, MINFILTER = 6,
  MIPFILTER = 7, MIPMAPLODBIAS = 8, MAXMIPLEVEL = 9, MAXANISOTROPY = 10, SRGBTEXTURE = 11,
  kCount = 14,
};
}  // namespace samp

// D3DTRANSFORMSTATETYPE
namespace ts {
enum : std::uint32_t { VIEW = 2, PROJECTION = 3, TEXTURE0 = 16, TEXTURE1 = 17, WORLD = 256 };
}

// D3DTEXTUREOP
namespace top {
enum : std::uint32_t {
  DISABLE = 1, SELECTARG1 = 2, SELECTARG2 = 3, MODULATE = 4, MODULATE2X = 5, MODULATE4X = 6,
  ADD = 7, ADDSIGNED = 8, ADDSIGNED2X = 9, SUBTRACT = 10, ADDSMOOTH = 11,
  BLENDDIFFUSEALPHA = 12, BLENDTEXTUREALPHA = 13, BLENDFACTORALPHA = 14,
  BLENDTEXTUREALPHAPM = 15, BLENDCURRENTALPHA = 16, MODULATEALPHA_ADDCOLOR = 18,
  MODULATECOLOR_ADDALPHA = 19, MULTIPLYADD = 27, LERP = 28,
};
}  // namespace top

// D3DTA_* texture arguments
namespace ta {
enum : std::uint32_t {
  DIFFUSE = 0, CURRENT = 1, TEXTURE = 2, TFACTOR = 3, SPECULAR = 4, TEMP = 5, CONSTANT = 6,
  SELECTMASK = 0x0F, COMPLEMENT = 0x10, ALPHAREPLICATE = 0x20,
};
}  // namespace ta

// D3DBLEND
namespace blend {
enum : std::uint32_t {
  ZERO = 1, ONE = 2, SRCCOLOR = 3, INVSRCCOLOR = 4, SRCALPHA = 5, INVSRCALPHA = 6,
  DESTALPHA = 7, INVDESTALPHA = 8, DESTCOLOR = 9, INVDESTCOLOR = 10, SRCALPHASAT = 11,
  BOTHSRCALPHA = 12, BOTHINVSRCALPHA = 13, BLENDFACTOR = 14, INVBLENDFACTOR = 15,
};
}  // namespace blend

// D3DBLENDOP
namespace blendop {
enum : std::uint32_t { ADD = 1, SUBTRACT = 2, REVSUBTRACT = 3, MIN = 4, MAX = 5 };
}

// D3DCMPFUNC
namespace cmp {
enum : std::uint32_t {
  NEVER = 1, LESS = 2, EQUAL = 3, LESSEQUAL = 4, GREATER = 5, NOTEQUAL = 6, GREATEREQUAL = 7,
  ALWAYS = 8,
};
}  // namespace

// D3DCULL, D3DFILLMODE, D3DSHADEMODE, D3DZBUFFERTYPE, D3DFOGMODE, D3DMATERIALCOLORSOURCE
namespace cull { enum : std::uint32_t { NONE = 1, CW = 2, CCW = 3 }; }
namespace fill { enum : std::uint32_t { POINT = 1, WIREFRAME = 2, SOLID = 3 }; }
namespace shade { enum : std::uint32_t { FLAT = 1, GOURAUD = 2 }; }
namespace fog { enum : std::uint32_t { NONE = 0, EXP = 1, EXP2 = 2, LINEAR = 3 }; }
namespace mcs { enum : std::uint32_t { MATERIAL = 0, COLOR1 = 1, COLOR2 = 2 }; }

// D3DTEXTUREFILTERTYPE, D3DTEXTUREADDRESS
namespace texf { enum : std::uint32_t { NONE = 0, POINT = 1, LINEAR = 2, ANISOTROPIC = 3 }; }
namespace taddr {
enum : std::uint32_t { WRAP = 1, MIRROR = 2, CLAMP = 3, BORDER = 4, MIRRORONCE = 5 };
}

// D3DTSS_TCI_* (high word of TEXCOORDINDEX) and D3DTEXTURETRANSFORMFLAGS
namespace tci {
enum : std::uint32_t {
  PASSTHRU = 0x00000, CAMERASPACENORMAL = 0x10000, CAMERASPACEPOSITION = 0x20000,
  CAMERASPACEREFLECTIONVECTOR = 0x30000, SPHEREMAP = 0x40000,
};
}  // namespace tci
namespace ttff {
enum : std::uint32_t { DISABLE = 0, COUNT1 = 1, COUNT2 = 2, COUNT3 = 3, COUNT4 = 4, PROJECTED = 256 };
}

// D3DPRIMITIVETYPE
namespace pt {
enum : std::uint32_t {
  POINTLIST = 1, LINELIST = 2, LINESTRIP = 3, TRIANGLELIST = 4, TRIANGLESTRIP = 5,
  TRIANGLEFAN = 6,
};
}  // namespace pt

// D3DLIGHTTYPE
namespace light { enum : std::uint32_t { POINT = 1, SPOT = 2, DIRECTIONAL = 3 }; }

// D3DFVF_* flexible vertex format bits
namespace fvf {
enum : std::uint32_t {
  XYZ = 0x002, XYZRHW = 0x004, POSITION_MASK = 0x400E, NORMAL = 0x010, PSIZE = 0x020,
  DIFFUSE = 0x040, SPECULAR = 0x080, TEXCOUNT_MASK = 0xF00, TEXCOUNT_SHIFT = 8,
  TEX1 = 0x100, TEX2 = 0x200,
};
}  // namespace fvf

// D3DCLEAR_* flags
namespace clear { enum : std::uint32_t { TARGET = 1, ZBUFFER = 2, STENCIL = 4 }; }

// D3DFMT values used for index buffers.
namespace fmt { enum : std::uint32_t { INDEX16 = 101, INDEX32 = 102 }; }

}  // namespace fc::render::d3d9
