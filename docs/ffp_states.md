# Direct3D 9 fixed-function states used by the original client (R1 census)

What the original `FishingChamp.exe` asks of its `IDirect3DDevice9`, and how the rewrite's
D3D11 emulation (`engine/render`: `FfpDevice`, `ffp.hlsl`, `Sprite2D`) handles each item.
Rule for R1: implement only what is used; anything else is reported at run time.

## Support matrix

Status: **E** = emulated (FfpDevice / ffp.hlsl), **I** = accepted and ignored because D3D11
behaves the same or it has no visible effect, **D** = only the D3D9 default value occurs and only
the default is supported (other values are reported by `FfpDevice::unsupported()`),
**N** = not needed in the renderer (reason given).

### Render states (SetRenderState)

| State | Values seen (census) | Status | Notes |
|---|---|---|---|
| ZENABLE | TRUE, FALSE | E | depth test only when a depth buffer is bound (as D3D9) |
| ZWRITEENABLE | TRUE, FALSE | E | |
| ZFUNC | never set (default LESSEQUAL) | E | |
| FILLMODE | SOLID; restored from GetRenderState | E | SOLID and WIREFRAME; POINT reported |
| SHADEMODE | GOURAUD (D3DX sprite) | D | FLAT is never used; reported if set |
| CULLMODE | CCW, NONE, computed | E | CCW -> cull back (D3D9 front = clockwise), CW -> cull front; points never culled |
| ALPHABLENDENABLE | TRUE, FALSE | E | |
| SRCBLEND | SRCALPHA, ONE | E | every D3DBLEND value maps (BOTHSRCALPHA expanded) |
| DESTBLEND | INVSRCALPHA, ONE, SRCALPHA | E | |
| BLENDOP | ADD (sprite) | E | ADD/SUBTRACT/REVSUBTRACT/MIN/MAX |
| SEPARATEALPHABLENDENABLE | FALSE (sprite) | E | when FALSE, the alpha channel uses the colour factors (colour factors mapped to their alpha forms) |
| COLORWRITEENABLE | 0xF (sprite) | E | |
| ALPHATESTENABLE | TRUE, FALSE | E | in the pixel shader (`discard`) |
| ALPHAREF | 0, 8, 9, computed | E | compared on the 8-bit alpha, as D3D9 |
| ALPHAFUNC | GREATER, NOTEQUAL, GREATEREQUAL | E | all D3DCMPFUNC values |
| LIGHTING | TRUE, FALSE | E | per-vertex D3D9 lighting in camera space |
| AMBIENT | computed (sun ambient) | E | |
| SPECULARENABLE | TRUE, FALSE | E | specular highlight + specular add after the stages |
| COLORVERTEX, LOCALVIEWER, NORMALIZENORMALS | never set (defaults TRUE, TRUE, FALSE) | E | |
| DIFFUSE/AMBIENT/SPECULAR/EMISSIVEMATERIALSOURCE | DIFFUSE = COLOR1 (sprite) | E | a missing vertex colour falls back to the material, as D3D9 |
| FOGENABLE | TRUE, FALSE | E | |
| FOGCOLOR | 0x00E3DDDD | E | |
| FOGVERTEXMODE | LINEAR | E | LINEAR/EXP/EXP2 on camera-space z (or distance with RANGEFOGENABLE) |
| FOGSTART, FOGEND | computed | E | |
| FOGTABLEMODE, FOGDENSITY | never set | E | table fog per pixel on camera depth; EXP density |
| RANGEFOGENABLE | FALSE (sprite) | E | |
| TEXTUREFACTOR | 0xFFFFFFFF, alpha fades `a<<24 | 0xFFFFFF` | E | D3DTA_TFACTOR |
| POINTSPRITEENABLE, POINTSCALEENABLE | TRUE, FALSE (particles) | E | point lists are expanded to quads in a geometry shader |
| POINTSIZE, POINTSIZE_MIN, POINTSIZE_MAX, POINTSCALE_A/B/C | computed | E | D3D9 formula `H * size * sqrt(1 / (A + B*d + C*d^2))`, clamped |
| STENCILENABLE | FALSE (sprite) | D | no stencil use anywhere |
| WRAP0, VERTEXBLEND, CLIPPLANEENABLE, INDEXEDVERTEXBLENDENABLE, ENABLEADAPTIVETESSELLATION, SRGBWRITEENABLE | 0 (sprite only) | D | the sprite sets them to their defaults |
| CLIPPING | TRUE (sprite) | I | D3D11 always clips |
| DITHERENABLE, LASTPIXEL, MULTISAMPLEANTIALIAS | never set | I | D3D11 never draws the last pixel of a line (D3D9 default draws it): at most 1 pixel per line strip |

### Texture stage states (SetTextureStageState), stages 0 and 1 only

| Type | Values seen | Status | Notes |
|---|---|---|---|
| COLOROP | MODULATE, SELECTARG1, ADD (stage 1), DISABLE | E | also SELECTARG2, MODULATE2X/4X, ADDSIGNED(2X), SUBTRACT, ADDSMOOTH, BLEND*ALPHA, MULTIPLYADD, LERP |
| ALPHAOP | SELECTARG1, MODULATE, DISABLE | E | ALPHAOP DISABLE passes the current alpha through |
| COLORARG1 / COLORARG2 | TEXTURE, TFACTOR / DIFFUSE, CURRENT | E | DIFFUSE, CURRENT, TEXTURE, TFACTOR, SPECULAR + COMPLEMENT, ALPHAREPLICATE |
| ALPHAARG1 / ALPHAARG2 | TEXTURE, DIFFUSE, TFACTOR, CURRENT | E | |
| TEXCOORDINDEX | 0, 1, TCI_CAMERASPACEPOSITION (0x20000) | E | also CAMERASPACENORMAL and REFLECTIONVECTOR |
| TEXTURETRANSFORMFLAGS | DISABLE, COUNT2, COUNT4\|PROJECTED (0x104) | E | projected division per pixel |
| COLORARG0, ALPHAARG0 | never set | E | for MULTIPLYADD / LERP |
| RESULTARG, CONSTANT, BUMPENV* | never set | D | |

Stage 0 and 1 of the census use `TEXCOORDINDEX = CAMERASPACEPOSITION` with a texture matrix:
(LeHMap.cpp range, stage 0, COUNT2) and projected textures
stage 1, COUNT4|PROJECTED or COUNT2. `render.ffp_lit` covers the projected case.

### Sampler states (SetSamplerState), samplers 0 and 1

| Type | Values seen | Status | Notes |
|---|---|---|---|
| MAGFILTER, MINFILTER, MIPFILTER | LINEAR (set once at init); sprite: from device caps | E | POINT/LINEAR/ANISOTROPIC; MIPFILTER NONE samples only the top level |
| ADDRESSU, ADDRESSV, ADDRESSW | WRAP, CLAMP, BORDER | E | same numeric values as D3D11 |
| BORDERCOLOR | 0xFFFFFFFF | E | |
| MIPMAPLODBIAS, MAXMIPLEVEL, MAXANISOTROPY | 0, 0, caps (sprite) | E | |
| SRGBTEXTURE | 0 (sprite) | D | |

### Transforms, material, lights

| Call | Census | Status | Notes |
|---|---|---|---|
| SetTransform WORLD / VIEW / PROJECTION | 33 / 8 / 7 sites | E | row vectors, `v * World * View * Proj` (D3DX convention) |
| SetTransform TEXTURE0 / TEXTURE1 | 1 / 5 sites | E | |
| SetMaterial | | E | |
| SetLight / LightEnable | (index from the light object) | E | 16 light slots, up to 8 enabled (D3D9 hardware limit); POINT, SPOT, DIRECTIONAL |

### Vertex formats

| FVF / declaration | Where (examples) | Status |
|---|---|---|
| 0x002 XYZ | (debug lines) | E |
| 0x012 XYZ\|NORMAL | two-stream mesh, stream 0 | E |
| 0x042 XYZ\|DIFFUSE | fishing line, particles; MRender rects | E |
| 0x052 XYZ\|NORMAL\|DIFFUSE | (LeHMap.cpp range), (LeWaterAni.cpp) | E |
| 0x100 TEX1 | two-stream mesh, stream 1 | E |
| 0x102 XYZ\|TEX1 | | E |
| 0x104 XYZRHW\|TEX1 | tension HUD, loading screen | E |
| 0x112 XYZ\|NORMAL\|TEX1 | (LeHMap.cpp range) | E |
| 0x142 XYZ\|DIFFUSE\|TEX1 | the D3DX sprite | E |
| 0x144 XYZRHW\|DIFFUSE\|TEX1 | | E |
| declaration {s0 FLOAT3 POSITION, s0 FLOAT3 NORMAL, s1 FLOAT2 TEXCOORD} | (create) / (draw: one texture and one texcoord stream per tile group; Le3D code between LeSkyBox.cpp and LeNewMap.cpp, probably map terrain) | E |

Any FVF built from XYZ or XYZRHW, NORMAL, PSIZE, DIFFUSE, SPECULAR and up to two 2D texture
coordinate sets works; one vertex shader permutation is compiled per combination.

### Draw calls and resources

| Call | Census | Status | Notes |
|---|---|---|---|
| DrawPrimitiveUP | TRIANGLESTRIP, TRIANGLEFAN; strides 16/20/24/28 | E | dynamic ring vertex buffer (MAP_WRITE_NO_OVERWRITE / DISCARD) |
| DrawPrimitive | POINTLIST, LINESTRIP, TRIANGLESTRIP, TRIANGLEFAN | E | fans rewritten to indexed lists |
| DrawIndexedPrimitive | TRIANGLELIST | E | |
| DrawIndexedPrimitiveUP | LINELIST, INDEX16 | E | |
| CreateVertexBuffer / CreateIndexBuffer | usages 0, WRITEONLY, WRITEONLY\|DYNAMIC(\|POINTS); INDEX16 | E | `VertexBuffer` / `IndexBuffer` with D3D9-style `lock()` / `unlock()` |
| SetStreamSource (2 streams), SetIndices, SetVertexDeclaration | | E | |
| SetTexture | 73 sites | E | a stage without a texture reads TEXTURE as opaque white (ASSUMPTION A-R1-02) |
| Clear | | E | clears the current viewport rectangle, as D3D9 |
| SetViewport / GetViewport | | E | |
| SetRenderTarget, SetDepthStencilSurface, GetRenderTarget, GetDepthStencilSurface | render to texture | E | `RenderTarget` (colour + D24S8) usable as a texture |
| BeginScene / EndScene / Present | | N | frame structure is the main loop's (`Device::present`) |
| SetCursorProperties, SetCursorPosition, ShowCursor, CreateOffscreenPlainSurface | hardware mouse cursor | N | the cursor belongs to the platform/UI layer (G1/U1), not to the 3D renderer |
| GetBackBuffer | (+ D3DXSaveSurfaceToFile: in-game screenshot) | N | screenshots use `Device::capture_back_buffer` |
| SetVertexShader(NULL), SetPixelShader(NULL) | D3DX sprite only | N | they select the fixed-function pipeline, which is all there is here |

### D3DX sprite (`Sprite2D`)

`ID3DXSprite::Begin` (same code) records: world = view =
identity; projection `m00 = 2/W, m11 = -2/H, m30 = -(2X+1)/W - 1, m31 = (2Y+1)/H + 1`; lighting,
fog, specular, stencil off; cull none; stage 0 = TEXTURE x DIFFUSE for colour and alpha;
stage 1 disabled; sampler 0 CLAMP with caps-derived filters (LINEAR, or ANISOTROPIC with
MaxAnisotropy 1); with `D3DXSPRITE_ALPHABLEND` also alpha test GREATER 0 and blend
SRCALPHA/INVSRCALPHA. `Sprite2D` reproduces this list, the quad layout of `Draw` (corners at
`position - center + (0..w, 0..h)`, texture coordinates = source rectangle / texture size) and
the save/restore of `End`. Its projection is unit-tested against the formula above.

## Pixel-exact 2D: the D3D9 half-pixel rule

D3D9 puts pixel centres on integer coordinates; D3D10+ puts them at +0.5. `ffp.hlsl` moves every
vertex by +0.5 pixel (`d3d9_pixel_offset`), so a D3D9 screen coordinate lands where D3D9 put
it. Consequences, all checked by tests:
- a pre-transformed (XYZRHW) quad given at `x - 0.5` (the usual D3D9 idiom) covers exactly the
  pixels `x .. x+w-1` (`render.half_pixel_rule`) and copies a texture 1:1 with POINT or LINEAR
  filtering (`render.blit_exact`);
- the D3DX sprite projection already contains `-0.5` pixel, so `Sprite2D` at an integer position
  is an exact copy (`render.blit_exact`, TB_BASE_000 from Interface.IGD at (100,100)).
Removing the offset raises the `render.ffp_lit` error against real D3D9 from RMSE 0.42 to 9.16.

## Verification against real Direct3D 9

A small reference program renders the synthetic scene of `tests/render/ffp_scene.h` with real
D3D9 (HAL device, software vertex processing = the D3D9 runtime's own transform/lighting/fog/
texgen; the GPU rasterizes). That image is the committed golden
`tests/render/golden/ffp_lit.png`. `render.ffp_lit` renders the same calls through
`FfpDevice` on WARP: RMSE 0.42 (limit 1.0), largest single difference 17 on a few sphere
silhouette pixels (edge coverage). Sanity checks of the comparison's power (each a deliberate,
temporary bug in `ffp.hlsl`): no half-pixel offset -> RMSE 9.16, range fog instead of z fog
-> 3.43, non-local viewer for specular -> 2.13. Software vs hardware vertex processing of the
same D3D9 driver differ by RMSE 0.18 (noise floor).

The scene also answers one question by observation: with no texture bound and stage 0 =
MODULATE(TEXTURE, CURRENT), D3D9 draws the vertex colour, i.e. the missing texture reads as
opaque white (top-right square of the golden).

## Assumptions

- **A-R1-01** `Sprite2D` uses LINEAR min/mag/mip filtering. The original derives them from device
  caps (ANISOTROPIC when the device reports MAG/MINFANISOTROPIC, else
  LINEAR; MaxAnisotropy 1). At 1:1 scale both give the exact texel.
- **A-R1-02** A texture stage without a texture reads D3DTA_TEXTURE as (1,1,1,1). Evidence: the
  fishing line and the MRender colour fills draw with
  `SetTexture(0, NULL)` and the default MODULATE stage; the D3D9 golden confirms white on the
  test machine's driver.
- **A-R1-03** A 2D texture coordinate enters a texture transform as `(u, v, 1, 0)` (2D translations
  in the third matrix row). The client never combines pass-through coordinates with a texture
  transform (census), so this only matters for new code.
- The default `POINTSIZE_MAX` is 64 (D3D9 documented default); the device cap is not modelled.
- D3D11's FLOAT->UNORM conversion may round a value within 0.1 of a .5 tie either way (0.6 ULP
  tolerance). WARP's blender does so for 76 of 3.1 million channel values in `render.blit_alpha`;
  the test accepts the other neighbour only inside that band.

## Not in R1 (later phases)

- D3DXCreateTextureFromFileInMemoryEx details (passes D3DX_DEFAULT sizes, so
  non-power-of-two images are rounded up, stretched with the D3DX filter, or padded with
  `D3DX_FILTER_NONE` when member 0x338 is set). `Texture` uploads the image as is; the loader
  phases (A1/U1/R2) decide per call site.
- MRenderDX9 also uses an `ID3DXLine` (ANTIALIASEDLINEENABLE, TWOSIDEDSTENCILMODE,
  COLORVERTEX ...) and draws its rectangles as XYZ|DIFFUSE fans and line strips
  with the sprite projection, colour fills with alpha blending
  SetMaterial + CULLMODE NONE/CCW. U1 ports these on top of `FfpDevice`.

---
