# AQU aquarium rooms (phase A6)

Code: `engine/assets/aqu.*`. Tool: `fc_dump aqu <file>`, `fc_dump aqu scan`.
Tests: `tests/unit/test_effects.cpp`, `tests/assets/test_effects_real.cpp`,
`tests/assets/effects_parity.py`. The room's particle emitters are PTC files ([ptc.md](ptc.md)).

Status: **PROVEN** on all 12 files of Aquarium.IGD (AQ_A01_01..05, AQ_A02_01..05, AQ_A03_01,
AQ_ST01): every byte consumed; every model, wall texture, ITF pack, sprite texture and PTC named
in them exists in Aquarium.IGD; the 5 placed emitters (4 rooms) simulate with the room's own
set-up. Field meanings beyond the call targets are partly inferred (A-A6-04).

## 1. Reader

FLAquariumProc::LoadAquarium(CIGDFile* (slot 0 = Aquarium.IGD), name)
(FL_MAIN\Procedure\FLAquariumProc.cpp, errors 0x2FD / 0x3AB). The default room is
"AQ_ST01.AQU" (used); otherwise the name comes from the item
data. One `CIGDFile::Read` per field; the embedded names are opened between
Push/Pop, so they do not move the position. "form" = FLAquaForm.

| # | Read | Field (`AquFile`) | Goes to |
|---|---|---|---|
| 1 | u32 n, n × 0x24 | `views` (3 × vec3 each) | normal mode: 5 records; sub-states 2/3: record 5 only |
| 2 | f32 | `size_x` | |
| 3 | f32 | `size_y` | |
| 4 | f32 | `size_z` | |
| 5 | f32 | `form_80` | |
| 6 | f32 | `water_height` | reads it back for the particles |
| 7 | i32 | `wall_count` | wall build switches on it |
| 8 | i32 | `wall_mode` | argument (when 0, else) |
| 9 | 3 × f32 | `ambient` | (ambient colour) |
| 10 | 3 × f32 | `light_dir` | (when the light exists) |
| 11 | char[256] + u32 | `water_texture`, `water_param` | ITF pack → slot, u32 |
| 12 | char[256] + u32 | `reflect_texture`, `reflect_param` | slot |
| 13 | (wall_count + 1) × char[256] | `wall_textures` | loop `i < ` |
| 14 | u32 n; n × {char[256], 0x44, u32} | `objects`: model, `transform`[16] + `matrix_tag`, `flags` | model = dir + "%s%s" of the name; LeMatrix (17 dwords: 4×4 + tag 1); flags → model, bit 2 |
| 15 | u32 × 3 | `pair_count`, `form_14`, `form_18` | |
| 16 | pair_count × 8 | `pairs` | `new(count × 8)` |
| 17 | u32 n; n × {char[256], vec3} | `particles` | particle object + i × 0x424: Load, SetCount, SetPosition, SetColorTimes(water − y), kill height = water, culling sphere from the PTC bounds |
| 18 | u32 n; n × {vec3, u32, char[256]} | `sprites` | (position), (2.0f bits in AQ_A03_01), texture |

After the reads the loader places the player's fish from server data (no file reads).

## 2. Shipped values

All rooms: 6 views, wall_mode 0, water `Swater_01.itf`, reflection `Wreflect.itf`.
Particles: AQ_A02_03/04/05 one `AQ_A01_05_c.PTC` each, AQ_A03_01 three `AQ_A03_01_a.PTC` plus one
`LuminantBulb.tga` sprite. AQ_A03_01 is the large room (25 × 18 × 7, water 6.8, 7 wall textures).
