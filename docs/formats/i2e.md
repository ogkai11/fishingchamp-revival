# I2E sprite animations (phase A6)

Code: `engine/assets/i2e.*`. Tool: `fc_dump i2e <file>`, `fc_dump i2e scan`.
Tests: `tests/unit/test_effects.cpp`, `tests/assets/test_effects_real.cpp`,
`tests/assets/effects_parity.py`. See also [ptc.md](ptc.md).

Status: **PROVEN** on all 61 files of Effect.IGD: every byte consumed (size = 296 + 100 × frames),
every texture name exists in Effect.IGD, every EFFECT.FOB `file` (51 rows) is one of them.

## 1. Reader

FLSpriteEffect::Load(CIGDFile*, name) (FL_SFX\FLSpriteEffect.cpp
ctor). Called through with archive slot 1 (Effect.IGD).

| Off | Size | FLSpriteEffect | Field (`I2eFile`) | Use |
|---|---|---|---|---|
| 0x000 | u32 | – | magic 0x22230001 | else close + log (line 0x65) + fail |
| 0x004 | char[256] | +0x84 | `texture` | `_strupr`, loaded from Effect.IGD |
| 0x104 | i32 | +0xA4 | `frame_width` | copied, unused (values = cell px, names inferred, A-A6-03) |
| 0x108 | i32 | +0xA8 | `frame_height` | " |
| 0x10C | i32 | +0xAC | `texture_width` | " |
| 0x110 | i32 | +0xB0 | `texture_height` | " |
| 0x114 | i32 | +0xB4 | `frame_count` | `new(count × 100)` |
| 0x118 | i32 | +0xBC | `columns` | atlas grid for UV mode |
| 0x11C | i32 | +0xC0 | `rows` | |
| 0x120 | count × 100 | +0x7C[] | `frames` | one fread of 100 bytes each, copied field by field |
| end−8 | i32 | +0x1BC | `screen_space` | ≠ 0: pre-transformed quad (FVF 0x104, second branch) |
| end−4 | i32 | +0x1C0 | `loop` | 0: Update returns 0 after the last frame |

Frame record (100 bytes):

| Off | Size | Field (`I2eFrame`) | Use |
|---|---|---|---|
| 0x00 | 4 × vec3 | `corners` | quad TL, TR, BL, BR, drawn as a 2-triangle strip |
| 0x30 | i32 | `duration_ms` | frame time, × 0.001 s |
| 0x34 | f32 | `unused_34` | never read (cell size in px in most files) |
| 0x38 | f32 | `unused_38` | never read |
| 0x3C | 4 × f32 | `u` | per-corner u when the effect's grid mode is 0 |
| 0x4C | 4 × f32 | `v` | per-corner v |
| 0x5C | i32 | `unused_5c` | never read (1 in the files) |
| 0x60 | i32 | `alpha` | TFACTOR = `alpha << 24 \| 0xFFFFFF`: only the low byte counts |

Data quirks kept as stored: B0021_01 frame 6 alpha = 0x3ECCCCCD (0.4f bits → effective 0xCD),
frame 7 lasts 0 ms. 33 of 61 files are screen-space, 4 loop; 29 have more frames than
`columns × rows` (they use the per-frame UVs).

## 2. Playback (for X1)

Update: when the current frame's time is up (QPC / GetTickCount), go to the next frame;
past the last: effect id 0x1A holds the last frame, 0x21 / 0x22 trigger game callbacks;
then the timers reset, and with `loop` = 0 Update returns 0 (the owner drops the effect). Vertices: world quad from `corners` (+ the effect position), or a
screen quad (z = 1, rhw = 1; when it is centred). Draw: lighting
off, alpha blend SRC/DEST = SRCALPHA/INVSRCALPHA, alpha test (func 6 = NOTEQUAL, ref 0),
stage 0 ALPHAOP MODULATE(TFACTOR, TEXTURE).
