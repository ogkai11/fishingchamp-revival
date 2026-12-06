// ffp.hlsl - Direct3D 9 fixed-function pipeline emulation (phase R1).
//
// One uber-shader driven by constant buffers that mirror the D3D9 device state (FfpState).
// Only the states the original client uses are emulated (docs/ffp_states.md). Behaviour follows
// the D3D9 SDK documentation of the fixed-function pipeline:
//   - transform: row vectors, v * World * View * Projection; XYZRHW vertices bypass it;
//   - lighting: per vertex, in camera space (Gouraud), D3D9 light/material equations;
//   - fog: vertex fog (LINEAR/EXP/EXP2 on camera-space z, or range) or table (pixel) fog;
//   - texture coordinates: TEXCOORDINDEX (set + TCI_CAMERASPACE* generation) and texture
//     transforms (COUNTn, PROJECTED);
//   - two texture stages (D3DTOP colour/alpha operations, D3DTA arguments), specular add,
//     fog blend, alpha test;
//   - D3D9 pixel centres: every position is moved by +0.5 pixel so D3D9 screen coordinates
//     land where D3D9 put them (pixel-exact 2D, PLAN §1.3).
//
// Vertex shader permutations (compile-time defines): HAS_RHW, HAS_NORMAL, HAS_PSIZE,
// HAS_DIFFUSE, HAS_SPECULAR, TEX_COUNT (0..2). The pixel shader has no permutations.

#ifndef HAS_RHW
#define HAS_RHW 0
#endif
#ifndef HAS_NORMAL
#define HAS_NORMAL 0
#endif
#ifndef HAS_PSIZE
#define HAS_PSIZE 0
#endif
#ifndef HAS_DIFFUSE
#define HAS_DIFFUSE 0
#endif
#ifndef HAS_SPECULAR
#define HAS_SPECULAR 0
#endif
#ifndef TEX_COUNT
#define TEX_COUNT 0
#endif

// D3D9 enum values (d3d9types.h).
#define TOP_DISABLE 1
#define TOP_SELECTARG1 2
#define TOP_SELECTARG2 3
#define TOP_MODULATE 4
#define TOP_MODULATE2X 5
#define TOP_MODULATE4X 6
#define TOP_ADD 7
#define TOP_ADDSIGNED 8
#define TOP_ADDSIGNED2X 9
#define TOP_SUBTRACT 10
#define TOP_ADDSMOOTH 11
#define TOP_BLENDDIFFUSEALPHA 12
#define TOP_BLENDTEXTUREALPHA 13
#define TOP_BLENDFACTORALPHA 14
#define TOP_BLENDTEXTUREALPHAPM 15
#define TOP_BLENDCURRENTALPHA 16
#define TOP_MODULATEALPHA_ADDCOLOR 18
#define TOP_MODULATECOLOR_ADDALPHA 19
#define TOP_MULTIPLYADD 27
#define TOP_LERP 28

#define TA_DIFFUSE 0
#define TA_CURRENT 1
#define TA_TEXTURE 2
#define TA_TFACTOR 3
#define TA_SPECULAR 4

#define CMP_NEVER 1
#define CMP_LESS 2
#define CMP_EQUAL 3
#define CMP_LESSEQUAL 4
#define CMP_GREATER 5
#define CMP_NOTEQUAL 6
#define CMP_GREATEREQUAL 7
#define CMP_ALWAYS 8

#define FOG_NONE 0
#define FOG_EXP 1
#define FOG_EXP2 2
#define FOG_LINEAR 3

#define MCS_MATERIAL 0
#define MCS_COLOR1 1
#define MCS_COLOR2 2

#define LIGHT_POINT 1
#define LIGHT_SPOT 2
#define LIGHT_DIRECTIONAL 3

#define TCI_PASSTHRU 0
#define TCI_CAMERASPACENORMAL 1
#define TCI_CAMERASPACEPOSITION 2
#define TCI_CAMERASPACEREFLECTIONVECTOR 3

struct FfpLight {
  float4 diffuse;
  float4 specular;
  float4 ambient;
  float4 position;   // camera space xyz, w = D3DLIGHTTYPE
  float4 direction;  // camera space xyz (normalized), w = range
  float4 atten;      // attenuation0, attenuation1, attenuation2, falloff
  float4 spot;       // cos(theta / 2), cos(phi / 2), unused, unused
};

cbuffer FfpVS : register(b0) {
  row_major float4x4 g_world_view;
  row_major float4x4 g_proj;
  row_major float4x4 g_normal_matrix;  // inverse transpose of world*view (3x3 part used)
  row_major float4x4 g_tex_matrix[2];
  float4 g_viewport;       // x, y, width, height (D3D9 viewport)
  float4 g_global_ambient; // RS_AMBIENT
  float4 g_mat_diffuse;
  float4 g_mat_ambient;
  float4 g_mat_specular;
  float4 g_mat_emissive;
  float4 g_misc;           // material power, fog start, fog end, fog density
  float4 g_point;          // POINTSIZE, POINTSIZE_MIN, POINTSIZE_MAX, unused
  float4 g_point_scale;    // POINTSCALE_A, _B, _C, unused
  int4 g_flags;            // LIGHTING, COLORVERTEX, NORMALIZENORMALS, LOCALVIEWER
  int4 g_mat_src;          // DIFFUSE/AMBIENT/SPECULAR/EMISSIVE MATERIALSOURCE
  int4 g_fog;              // vertex fog mode (effective), RANGEFOGENABLE, fog from specular alpha, unused
  int4 g_tex_gen[2];       // TCI mode (TEXCOORDINDEX >> 16), coordinate set, TTFF count, PROJECTED
  int4 g_point_flags;      // POINTSPRITEENABLE, POINTSCALEENABLE, SPECULARENABLE, light count
  FfpLight g_lights[8];
};

cbuffer FfpPS : register(b1) {
  int4 g_ops;              // stage 0 colour op, stage 0 alpha op, stage 1 colour op, stage 1 alpha op
  int4 g_carg[2];          // per stage: COLORARG1, COLORARG2, COLORARG0, unused
  int4 g_aarg[2];          // per stage: ALPHAARG1, ALPHAARG2, ALPHAARG0, unused
  float4 g_tfactor;        // RS_TEXTUREFACTOR
  float4 g_fog_color;      // RS_FOGCOLOR
  float4 g_fog_params;     // fog start, fog end, fog density, unused
  int4 g_ps_flags;         // ALPHATESTENABLE, ALPHAFUNC, ALPHAREF, SPECULARENABLE
  int4 g_ps_fog;           // FOGENABLE, table fog mode (effective), unused, unused
};

Texture2D g_tex0 : register(t0);
Texture2D g_tex1 : register(t1);
SamplerState g_samp0 : register(s0);
SamplerState g_samp1 : register(s1);

struct VSIn {
#if HAS_RHW
  float4 pos : POSITIONT;
#else
  float3 pos : POSITION;
#endif
#if HAS_NORMAL
  float3 normal : NORMAL;
#endif
#if HAS_PSIZE
  float psize : PSIZE;
#endif
#if HAS_DIFFUSE
  float4 diffuse : COLOR0;
#endif
#if HAS_SPECULAR
  float4 specular : COLOR1;
#endif
#if TEX_COUNT > 0
  float2 tex0 : TEXCOORD0;
#endif
#if TEX_COUNT > 1
  float2 tex1 : TEXCOORD1;
#endif
};

struct VSOut {
  float4 pos : SV_Position;
  float4 diffuse : COLOR0;
  float4 specular : COLOR1;
  float4 tc0 : TEXCOORD0;   // xy / w = texture coordinate (w = projection divisor)
  float4 tc1 : TEXCOORD1;
  float fog : FOGFACTOR;    // vertex fog factor (1 = no fog)
  float eye_depth : EYEDEPTH;  // camera-space z (table fog)
  float psize : POINTPIXELS;   // point size in pixels (point lists only)
};

// D3D9 pixel centres are at integer coordinates, D3D11 ones at +0.5: shift by half a pixel.
float4 d3d9_pixel_offset(float4 clip) {
  clip.x += clip.w / g_viewport.z;
  clip.y -= clip.w / g_viewport.w;
  return clip;
}

float4 material_source(int src, float4 material, float4 color1, bool has1, float4 color2, bool has2) {
  // D3D9: a vertex colour source falls back to the material when the vertex lacks that colour.
  if (src == MCS_COLOR1 && has1) return color1;
  if (src == MCS_COLOR2 && has2) return color2;
  return material;
}

float vertex_fog_factor(int mode, float d) {
  float f = 1.0;
  if (mode == FOG_LINEAR) {
    float span = g_misc.z - g_misc.y;
    f = span != 0.0 ? (g_misc.z - d) / span : (d <= g_misc.z ? 1.0 : 0.0);
  } else if (mode == FOG_EXP) {
    f = exp(-d * g_misc.w);
  } else if (mode == FOG_EXP2) {
    float x = d * g_misc.w;
    f = exp(-x * x);
  }
  return saturate(f);
}

float4 texgen(int stage, float3 cam_pos, float3 cam_normal, float2 t0, float2 t1) {
  int4 g = g_tex_gen[stage];
  float4 src;
  if (g.x == TCI_CAMERASPACEPOSITION) {
    src = float4(cam_pos, 1.0);
  } else if (g.x == TCI_CAMERASPACENORMAL) {
    src = float4(cam_normal, 1.0);
  } else if (g.x == TCI_CAMERASPACEREFLECTIONVECTOR) {
    float3 e = normalize(cam_pos);
    src = float4(e - 2.0 * dot(cam_normal, e) * cam_normal, 1.0);
  } else {
    // A 2D coordinate enters the texture transform as (u, v, 1, 0): 2D translations live in
    // the third matrix row, as in D3D9.
    src = float4(g.y == 1 ? t1 : t0, 1.0, 0.0);
  }
  float4 o = src;
  if (g.z != 0) o = mul(src, g_tex_matrix[stage]);
  float divisor = 1.0;
  if (g.w != 0) {
    // PROJECTED: divide by the last coordinate that the COUNT keeps.
    divisor = g.z == 4 ? o.w : (g.z == 3 ? o.z : (g.z == 2 ? o.y : 1.0));
  }
  return float4(o.xy, 0.0, divisor);
}

VSOut vs_main(VSIn vin) {
  VSOut o;
  float2 t0 = float2(0.0, 0.0);
  float2 t1 = float2(0.0, 0.0);
#if TEX_COUNT > 0
  t0 = vin.tex0;
#endif
#if TEX_COUNT > 1
  t1 = vin.tex1;
#endif
  float4 vdiff = float4(1.0, 1.0, 1.0, 1.0);  // D3D9 default diffuse 0xFFFFFFFF
  float4 vspec = float4(0.0, 0.0, 0.0, 0.0);  // D3D9 default specular 0
#if HAS_DIFFUSE
  vdiff = vin.diffuse;
#endif
#if HAS_SPECULAR
  vspec = vin.specular;
#endif
  float point_size = g_point.x;
#if HAS_PSIZE
  point_size = vin.psize;
#endif

#if HAS_RHW
  // Pre-transformed vertex: x, y in pixels of the render target, z = depth, w = 1 / w.
  float w = vin.pos.w != 0.0 ? 1.0 / vin.pos.w : 1.0;
  float2 ndc = float2((vin.pos.x - g_viewport.x) / g_viewport.z * 2.0 - 1.0,
                      1.0 - (vin.pos.y - g_viewport.y) / g_viewport.w * 2.0);
  o.pos = float4(ndc * w, vin.pos.z * w, w);
  o.diffuse = vdiff;
  o.specular = vspec;
  o.tc0 = float4(g_tex_gen[0].y == 1 ? t1 : t0, 0.0, 1.0);
  o.tc1 = float4(g_tex_gen[1].y == 1 ? t1 : t0, 0.0, 1.0);
  // Transformed vertices carry their own fog factor in the specular alpha.
  o.fog = vspec.a;
  o.eye_depth = w;
  o.psize = clamp(point_size, g_point.y, g_point.z);
#else
  float3 cam = mul(float4(vin.pos, 1.0), g_world_view).xyz;
  o.pos = mul(float4(cam, 1.0), g_proj);
  float3 n = float3(0.0, 0.0, 0.0);
#if HAS_NORMAL
  n = mul(vin.normal, (float3x3)g_normal_matrix);
  if (g_flags.z != 0 && dot(n, n) > 0.0) n = normalize(n);
#endif

  if (g_flags.x != 0) {
    bool cv = g_flags.y != 0;
    float4 md = material_source(g_mat_src.x, g_mat_diffuse, vdiff, cv && HAS_DIFFUSE, vspec, cv && HAS_SPECULAR);
    float4 ma = material_source(g_mat_src.y, g_mat_ambient, vdiff, cv && HAS_DIFFUSE, vspec, cv && HAS_SPECULAR);
    float4 ms = material_source(g_mat_src.z, g_mat_specular, vdiff, cv && HAS_DIFFUSE, vspec, cv && HAS_SPECULAR);
    float4 me = material_source(g_mat_src.w, g_mat_emissive, vdiff, cv && HAS_DIFFUSE, vspec, cv && HAS_SPECULAR);
    float3 amb = g_global_ambient.rgb;
    float3 dif = float3(0.0, 0.0, 0.0);
    float3 spe = float3(0.0, 0.0, 0.0);
    float3 to_eye = g_flags.w != 0 ? -normalize(cam) : float3(0.0, 0.0, -1.0);
    for (int i = 0; i < g_point_flags.w; ++i) {
      FfpLight l = g_lights[i];
      int type = (int)l.position.w;
      float3 ldir;
      float att = 1.0;
      if (type == LIGHT_DIRECTIONAL) {
        ldir = -l.direction.xyz;
      } else {
        float3 v = l.position.xyz - cam;
        float d = length(v);
        if (d > l.direction.w) continue;  // out of range: the light contributes nothing
        ldir = d > 0.0 ? v / d : float3(0.0, 0.0, 0.0);
        float den = l.atten.x + l.atten.y * d + l.atten.z * d * d;
        att = den > 0.0 ? 1.0 / den : 1.0;
        if (type == LIGHT_SPOT) {
          float rho = dot(-ldir, l.direction.xyz);
          float sp;
          if (rho > l.spot.x) sp = 1.0;
          else if (rho <= l.spot.y) sp = 0.0;
          else sp = pow(saturate((rho - l.spot.y) / (l.spot.x - l.spot.y)), l.atten.w);
          att *= sp;
        }
      }
      amb += l.ambient.rgb * att;
      float ndl = dot(n, ldir);
      if (ndl > 0.0) {
        dif += l.diffuse.rgb * ndl * att;
        if (g_point_flags.z != 0) {
          float3 h = normalize(to_eye + ldir);
          float ndh = dot(n, h);
          if (ndh > 0.0) spe += l.specular.rgb * pow(ndh, g_misc.x) * att;
        }
      }
    }
    o.diffuse = float4(saturate(me.rgb + ma.rgb * amb + md.rgb * dif), saturate(md.a));
    o.specular = float4(saturate(ms.rgb * spe), saturate(ms.a));
  } else {
    o.diffuse = vdiff;
    o.specular = vspec;
  }

  o.tc0 = texgen(0, cam, n, t0, t1);
  o.tc1 = texgen(1, cam, n, t0, t1);

  float dist = g_fog.y != 0 ? length(cam) : cam.z;
  if (g_fog.x != FOG_NONE) o.fog = vertex_fog_factor(g_fog.x, dist);
  else if (g_fog.z != 0) o.fog = o.specular.a;  // no fog mode: factor from specular alpha
  else o.fog = 1.0;
  o.eye_depth = cam.z;

  float ps = point_size;
  if (g_point_flags.y != 0) {
    float de = length(cam);
    float den = g_point_scale.x + g_point_scale.y * de + g_point_scale.z * de * de;
    ps = g_viewport.w * point_size * sqrt(den > 0.0 ? 1.0 / den : 0.0);
  }
  o.psize = clamp(ps, g_point.y, g_point.z);
#endif
  o.pos = d3d9_pixel_offset(o.pos);
  return o;
}

// Point lists: one screen-aligned quad per point (D3D9 point size / point sprites).
[maxvertexcount(4)]
void gs_point(point VSOut p[1], inout TriangleStream<VSOut> stream) {
  VSOut v = p[0];
  float half_size = v.psize * 0.5;
  float dx = half_size * 2.0 / g_viewport.z * v.pos.w;
  float dy = half_size * 2.0 / g_viewport.w * v.pos.w;
  bool sprite = g_point_flags.x != 0;
  const float2 corner[4] = {float2(-1, 1), float2(1, 1), float2(-1, -1), float2(1, -1)};
  const float2 uv[4] = {float2(0, 0), float2(1, 0), float2(0, 1), float2(1, 1)};
  [unroll] for (int i = 0; i < 4; ++i) {
    VSOut o = v;
    o.pos.xy += corner[i] * float2(dx, dy);
    if (sprite) {
      o.tc0 = float4(uv[i], 0.0, 1.0);
      o.tc1 = float4(uv[i], 0.0, 1.0);
    }
    stream.Append(o);
  }
}

float4 stage_arg(int a, float4 current, float4 diffuse, float4 specular, float4 tex) {
  int sel = a & 0x0F;
  float4 r;
  if (sel == TA_DIFFUSE) r = diffuse;
  else if (sel == TA_CURRENT) r = current;
  else if (sel == TA_TEXTURE) r = tex;
  else if (sel == TA_TFACTOR) r = g_tfactor;
  else if (sel == TA_SPECULAR) r = specular;
  else r = float4(0.0, 0.0, 0.0, 0.0);  // TEMP / CONSTANT: not used by the client
  if ((a & 0x10) != 0) r = 1.0 - r;     // D3DTA_COMPLEMENT
  if ((a & 0x20) != 0) r = r.aaaa;      // D3DTA_ALPHAREPLICATE
  return r;
}

float4 stage_op(int op, float4 a1, float4 a2, float4 a0, float4 current, float4 diffuse, float4 tex) {
  float4 r;
  if (op == TOP_SELECTARG1) r = a1;
  else if (op == TOP_SELECTARG2) r = a2;
  else if (op == TOP_MODULATE) r = a1 * a2;
  else if (op == TOP_MODULATE2X) r = a1 * a2 * 2.0;
  else if (op == TOP_MODULATE4X) r = a1 * a2 * 4.0;
  else if (op == TOP_ADD) r = a1 + a2;
  else if (op == TOP_ADDSIGNED) r = a1 + a2 - 0.5;
  else if (op == TOP_ADDSIGNED2X) r = (a1 + a2 - 0.5) * 2.0;
  else if (op == TOP_SUBTRACT) r = a1 - a2;
  else if (op == TOP_ADDSMOOTH) r = a1 + a2 * (1.0 - a1);
  else if (op == TOP_BLENDDIFFUSEALPHA) r = lerp(a2, a1, diffuse.a);
  else if (op == TOP_BLENDTEXTUREALPHA) r = lerp(a2, a1, tex.a);
  else if (op == TOP_BLENDFACTORALPHA) r = lerp(a2, a1, g_tfactor.a);
  else if (op == TOP_BLENDTEXTUREALPHAPM) r = a1 + a2 * (1.0 - tex.a);
  else if (op == TOP_BLENDCURRENTALPHA) r = lerp(a2, a1, current.a);
  else if (op == TOP_MODULATEALPHA_ADDCOLOR) r = float4(a1.rgb + a1.a * a2.rgb, a1.a);
  else if (op == TOP_MODULATECOLOR_ADDALPHA) r = float4(a1.rgb * a2.rgb + a1.a, a1.a);
  else if (op == TOP_MULTIPLYADD) r = a0 + a1 * a2;
  else if (op == TOP_LERP) r = a0 * a1 + (1.0 - a0) * a2;
  else r = current;
  return saturate(r);
}

bool alpha_test_pass(int func, int a, int ref) {
  if (func == CMP_NEVER) return false;
  if (func == CMP_LESS) return a < ref;
  if (func == CMP_EQUAL) return a == ref;
  if (func == CMP_LESSEQUAL) return a <= ref;
  if (func == CMP_GREATER) return a > ref;
  if (func == CMP_NOTEQUAL) return a != ref;
  if (func == CMP_GREATEREQUAL) return a >= ref;
  return true;
}

float4 ps_main(VSOut i) : SV_Target {
  float4 tex[2];
  tex[0] = g_tex0.Sample(g_samp0, i.tc0.xy / i.tc0.w);
  tex[1] = g_tex1.Sample(g_samp1, i.tc1.xy / i.tc1.w);

  float4 current = i.diffuse;
  [unroll] for (int s = 0; s < 2; ++s) {
    int cop = s == 0 ? g_ops.x : g_ops.z;
    int aop = s == 0 ? g_ops.y : g_ops.w;
    if (cop == TOP_DISABLE) break;
    float4 c1 = stage_arg(g_carg[s].x, current, i.diffuse, i.specular, tex[s]);
    float4 c2 = stage_arg(g_carg[s].y, current, i.diffuse, i.specular, tex[s]);
    float4 c0 = stage_arg(g_carg[s].z, current, i.diffuse, i.specular, tex[s]);
    float3 rgb = stage_op(cop, c1, c2, c0, current, i.diffuse, tex[s]).rgb;
    float a = current.a;
    if (aop != TOP_DISABLE) {
      float4 a1 = stage_arg(g_aarg[s].x, current, i.diffuse, i.specular, tex[s]);
      float4 a2 = stage_arg(g_aarg[s].y, current, i.diffuse, i.specular, tex[s]);
      float4 a0 = stage_arg(g_aarg[s].z, current, i.diffuse, i.specular, tex[s]);
      a = stage_op(aop, a1.aaaa, a2.aaaa, a0.aaaa, current, i.diffuse, tex[s]).a;
    }
    current = float4(rgb, a);
  }

  if (g_ps_flags.w != 0) current.rgb = saturate(current.rgb + i.specular.rgb);

  if (g_ps_flags.x != 0) {
    int a8 = (int)(saturate(current.a) * 255.0 + 0.5);
    if (!alpha_test_pass(g_ps_flags.y, a8, g_ps_flags.z & 0xFF)) discard;
  }

  if (g_ps_fog.x != 0) {
    float f = i.fog;
    if (g_ps_fog.y != FOG_NONE) {
      float d = i.eye_depth;
      if (g_ps_fog.y == FOG_LINEAR) {
        float span = g_fog_params.y - g_fog_params.x;
        f = span != 0.0 ? (g_fog_params.y - d) / span : (d <= g_fog_params.y ? 1.0 : 0.0);
      } else if (g_ps_fog.y == FOG_EXP) {
        f = exp(-d * g_fog_params.z);
      } else {
        float x = d * g_fog_params.z;
        f = exp(-x * x);
      }
    }
    current.rgb = lerp(g_fog_color.rgb, current.rgb, saturate(f));
  }
  return current;
}

// Clear of a viewport rectangle (D3D9 Clear clears the viewport, not the whole target).
cbuffer FfpClear : register(b2) {
  float4 g_clear_color;
  float4 g_clear_depth;  // x = depth
};

float4 vs_clear(uint id : SV_VertexID) : SV_Position {
  float2 p = float2((id & 1) ? 1.0 : -1.0, (id & 2) ? -1.0 : 1.0);
  return float4(p, g_clear_depth.x, 1.0);
}

float4 ps_clear() : SV_Target { return g_clear_color; }
