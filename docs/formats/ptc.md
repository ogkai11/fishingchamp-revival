# PTC particle systems and the particle update (phase A6)

Code: `engine/assets/ptc.*` (reader), `fl_sfx/core/particle_system.*` (the ported LeParticle /
LeParticleSys update, headless). Tool: `fc_dump ptc <file> [sim N [dt]]`, `fc_dump ptc scan`.
Tests: `tests/unit/test_effects.cpp`, `tests/assets/test_effects_real.cpp`,
`tests/assets/effects_parity.py`. Related formats: [i2e.md](i2e.md) (sprite animations),
[aqu.md](aqu.md) (aquarium rooms, which place PTC emitters), [ref.md](ref.md) (rod trace).

Status: **PROVEN** on all 26 shipped files (19 in Effect.IGD, 7 in Aquarium.IGD). Every byte is
consumed, no file has trailing bytes. The offset-table decoder in `effects_parity.py` (built from
the FLParticleData 0xB0 record layout) agrees on every field. Every file runs 900 update steps
with finite values and the particle count the file declares.


## 1. Who reads PTC files

| Reader | What | Files |
|---|---|---|
| LeParticleSys::Load(CIGDFile*, name) (slot 7) | the live system | MONSTER000 (FLMonsterFish), SNOW, the AQU-referenced aquarium files |
| LeParticleSys::Load(path, dir) (slot 8, fopen) | same order, loose file | not used by the game |
| FLParticleData::LoadFight | `FIGHTPTC%03d.PTC`, i = 0..13, into 0xB0-byte records | Effect.IGD |
| FLParticleData::LoadCooker | `COOKER%03d.PTC`, i = 0..2, records | Effect.IGD |

The FLParticleData record is LeParticleSys (record offset = system offset − 4); it is
copied into a live system (fight, data index) and (cooker).
FLParticleData reads the texture name only for fight systems 0 and 10..13 (the check after the
colour loop); the bytes are still present in fight files 1..9. Every texture name the client opens
exists in the same archive (`assets.effects` checks it).

Not loaded by any code: **FIRE.PTC, TWINKLE.PTC** (no string, no format string) and
**AQ_A01_05B.PTC** (no AQU references it). Their textures (`particle.bmp`, `aq_particle.tga`) are
missing from Aquarium.IGD, which supports "editor leftovers".

## 2. Byte layout (layout "exe", 124 + 3·n + 256 bytes)

One `fread` per field, no tags, no sizes. "P+" = LeParticleSys offset the value lands on.

| File off | Size | P+ | Field (`PtcDef`) | Use |
|---|---|---|---|---|
| 0x00 | u32 | 0x20 | `type` | 3 = static: spawn offset by the velocity once, no movement |
| 0x04 | 6 × f32 | 0x08 | `bounds_min`, `bounds_max` | getters; aquarium culling sphere |
| 0x1C | i32 | 0x04 | `count` | particles (SetCount: 1..0x200) |
| 0x20 | i32 | 0x24 | `spread_deg` | cone half-angle, degrees (fimul) |
| 0x24 | f32 | 0x28 | `gravity` | y acceleration of each particle |
| 0x28 | f32 | 0x2C | `life_min` | s |
| 0x2C | f32 | 0x30 | `life_range` | life = r·range + min |
| 0x30 | f32 | 0x34 | `speed_min` | |
| 0x34 | f32 | 0x38 | `speed_range` | |
| 0x38 | f32 | 0x3C | `point_size` | D3DRS_POINTSIZE (renders) |
| 0x3C | f32 | 0x40 | `duration` | emitter life; ≤ 0 = forever |
| 0x40 | f32 | 0x48 | `unused_48` | copied, never read (A-A6-02) |
| 0x44 | 3 × f32 | 0x4C | `base_velocity` | added to every spawn velocity |
| 0x50 | i32 | 0x58 | `wobble` | ≠ 0: sway along x |
| 0x54 | i32 | 0x5C | `wobble_freq_min` | half-period = 1 / (2·freq) |
| 0x58 | i32 | 0x60 | `wobble_freq_range` | |
| 0x5C | f32 | 0x64 | `wobble_amp_min` | |
| 0x60 | f32 | 0x68 | `wobble_amp_range` | |
| 0x64 | f32 | 0x6C | `fade_min` | s of fade after the life (extended kind only) |
| 0x68 | f32 | 0x70 | `fade_range` | |
| 0x6C | f32 | 0x74 | `spread_x` | spawn box half-size |
| 0x70 | f32 | 0x78 | `spread_z` | |
| 0x74 | i32 | 0x88 | `color_count` n | 0..5 |
| 0x78 | n × 3 B | 0x8C | `colors` | D3DCOLOR = b0 \| b1<<8 \| b2<<16, alpha 0 |
| +3n | i32 | 0xB0 | `loop` | ≠ 0: dead particles respawn |
| +4 | char[256] | – | `texture` | `_strupr`, loaded from the same archive |

The 256-byte name keeps the editor's stack fill (0xCC) after the NUL; `texture_raw` keeps it.
The 5 colour-key times live (not in the file): `SetColorTimes(span)` spreads
the n keys evenly over `span` seconds.

**Layout "legacy"** (FIRE, TWINKLE only; 100 + 3·n + 256 bytes): the same fields without the
6-float bounds (count at 0x04, colour count at 0x5C). Inferred from the sizes and values; no reader
in the exe (ASSUMPTION A-A6-01). `parse_ptc` picks the layout whose size formula matches exactly.

## 3. Runtime objects

| Class | Load | Update (slot 10) | Init (slot 11) | `EmitterKind` |
|---|---|---|---|---|
| LeParticleSys base | | pure | pure | – |
| cooker system (3 at FLCookerPtc) | data | | | kBasic |
| FLFightPtc | data | | | kBasic |
| monster-fish system (at FLMonsterFish) | | | | kExtended |
| aquarium system (derives) | | | | kExtended |
| FLSnow | | | | kSnow |

Draw (not ported here, X1): additive point sprites, FVF 0x42 (XYZ|DIFFUSE, 16 bytes: particle
+0x40 position, colour; fill), render states 0x89 LIGHTING 0, 0x0E ZWRITE 0,
0x1B ALPHABLEND 1, SRC/DEST ONE/ONE, POINTSPRITE + POINTSCALE on
scale A,B,C = 0,0,1. The aquarium wrapper skips the update when the bounding sphere
is outside the frustum.

Set-up sequences (between Load and the first Update):

* fight / cooker: copy the record, Create ((P+4) + vertex buffer), position
  (cooker sets y = 0.1 / 0.1 / 0.73 for systems 0/1/2), InitAll.
* monster fish: Load MONSTER000.PTC, Create, kill height 10.0; on activation
  elapsed = 0, SetCount.
* aquarium room (per AQU particle entry): SetCount(P+4), SetPosition(entry), SetColorTimes
  (water − pos.y), kill height = water. `setup_aquarium_emitter()`.
* snow: Load SNOW.PTC, Create, SetCount(P+4).

Looping systems need no InitAll: a fresh particle (life 0) dies on the first update and respawns.

## 4. The update math (ported in `fl_sfx/core/particle_system.cpp`)

Random numbers: `r = rand() * 3.0518509e-05f`, rand = the CRT LCG (`fc::MsvcRand`).

**Spawn (all kinds)**, draws in this order: life (`r·life_range + life_min`), [extended: fade
`r·fade_range + fade_min`], yaw `r·2π`, pitch `r·spread_deg·π/180`, speed `r·speed_range +
speed_min`, x `(2r−1)·spread_x + emitter.x`, z `(2r−1)·spread_z + emitter.z`; y = emitter.y.
velocity = (cos yaw·sin pitch, cos pitch, sin yaw·sin pitch)·speed + base_velocity.
Extended: type 3 → position += velocity once. Extended + snow with `wobble`: two more draws,
freq `r·freq_range + freq_min` (ints), amp `r·amp_range + amp_min`; period = 1/(2·freq).
Colour: basic/snow white 0xFFFFFFFF; extended key 0 (or white without keys).
Draws per particle: basic 6, snow 6 (+2 wobble), extended 7 (+2 wobble).

**LeParticle::Update(dt, move)**
1. `age + dt < life` → age += dt. Otherwise: fade ≤ 0 → dead (age = 0, fade timer = 0, alive = 0,
   return false); else fade timer += dt, v = ftol((1 − timer/fade)·255), colour = 0xFF000000 |
   v·0x010101 (grey ramp, additive), v < 10 → fade = 0 (dies next step).
2. If `move`: pos += vel·dt; pos.y += gravity·0.5·dt²; wobble: timer += dt, timer > period →
   amp = −amp, timer = 0; pos.x += period·dt·amp; then vel.y += dt·gravity.

**UpdateColor** (extended, n > 1): next key passed (`age > T[i+1]`) → advance; past the
last key → hold it. Else per channel `ftol((c[next] − c[cur])·t + c[cur])`,
`t = (age − cur·T[1]) / T[1]` (uniform key spacing assumed by the original).

**System updates** (dead particle: respawn when `loop ≠ 0 && elapsed ≤ duration`, else remove):

* kBasic: duration > 0 → elapsed += dt; each particle Update(dt, true).
* kExtended: same elapsed rule; before Update: pos.y > kill height (default −1.0)
  → life = 0; Update(dt, type ≠ 3); survivors and respawns get UpdateColor.
* kSnow: no elapsed counting; a particle also dies when pos.y < −0.2.
* Removal = memmove of the tail + count−−, and the loop index still advances, so the particle
  moved into the freed slot is skipped for that frame (kept, tested).

Precision: float math in float; x87 transcendental last-bit differences are accepted
(ASSUMPTION A-A6-05).

## 5. Shipped files

| File | kind | count | loop | duration | colours | note |
|---|---|---|---|---|---|---|
| FIGHTPTC000..013 | basic | 50 (010/011: 60, 013: 40) | 1 | 0 | 0 or 1 | fight hit sparks |
| COOKER000..002 | basic | 30 / 3 / 5 | 1 | 0 | 0..1 | cooking |
| MONSTER000 | extended | 40 | 1 | 5 s | 0 | all removed after 5 s |
| SNOW | snow | 200 | 1 | 0 | 0 | ±15 box, falls to −0.2 |
| AQ_A01_05_A / _B / _C, AQ_A01_05B, AQ_A03_01_A | extended | 50/50/20/50/25 | 1 | 0 | 3..5 | `_C` and `AQ_A03_01_A` are placed by AQU files |
| FIRE, TWINKLE | (legacy layout) | 30 / 150 | 1 | 0 | 1 / 3 | unused |

`fc_dump ptc <file> sim 1200` prints the end state of a simulation (count, bounding box, rand state).
