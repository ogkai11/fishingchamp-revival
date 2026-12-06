# Effects in the 3D world (phase X1)

The FL_SFX effects of the zone (state 7), drawn on top of A6's headless particle core
(`fl_sfx/core`, `docs/formats/ptc.md`) and wired to the events that start them. Addresses are
FishingChamp.exe VAs; every file's header lists the functions it ports. Assumptions: section "X1"
of `docs/assumptions.md` (A-X1-01..09).

| Code (`fl_sfx/`) | Effect | Original |
|---|---|---|
| `particle_draw.*` | point-sprite draw of a LeParticleSys (FVF 0x42, additive ONE/ONE, scale A/B/C = 0/0/1) with the states of each subclass | |
| `particle_data.*` | FLParticleData: FIGHTPTC000..013 and COOKER000..002 + their textures (5 fight textures: records 1..9 use record 0's) | |
| `fish_fight_fx.*` | the draw of the hooked fish's sparks (FLFightPtc; G4c simulates them, §5) + the debug `fx fight` port | FLFish |
| `cooker_fx.*` | cooker smoke at the cooker within 15 units (systems 0 and 1 drawn, all three updated) | |
| `snow.*` | FLSnow (SNOW.PTC, 200 flakes in a +-15 box 5 units over the avatar) | |
| `street_lamp_fx.*` | the moths round the lamps; the lamp light projected on the avatars | the avatar loop |
| `shadow_texture.*` | FLShadowTexture: the avatars rendered grey into a 1024x1024 target from the sun, projected on the terrain (stage 1) | |
| `rod_trace.*` | FLRodTrace: the rod trail of the cast from the .ref points | |
| `sprite_effect.*` | the world-space EFFECT.FOB sprites (billboards over an avatar) | |
| `world_effects.*` | the facade MainGame uses: create, per-frame update, the WorldScene hooks, triggers, `fx` commands, the `/avatar/fx` probe | |

## 1. Where each effect is drawn

| Step of the MainGame render | Effect |
|---|---|
| FLTerrain before LeHMap | shadow texture pass; LeHMap + matrix |
| LeHMap tiles | stage 1 = the shadow (MODULATE, camera-space coordinates through, BORDER white) |
| avatar loop | per avatar on a lamp tile while the lamps are on: stage 1 = LIGHTMAP of the hour, projected from the lamp, LIGHTING 0 |
| after the avatars (lamps on) | moths |
| avatars' late pass | CKWAVE (G4a), then: FGTWAVE rings + fight sparks |
| the cooker within 15 units | WORLD = cooker matrix |
| back-to-front pass | world sprites (list) with the faded objects and lamp glows, farthest first |
| after the tension HUD and the screen effects (G4b) | snow |
| avatars' (line mode 1) | rod trail |

The WorldScene hooks are small and additive (`before_terrain`, `after_avatars`, `draw_cooker`,
`sorted_extra`); the terrain got `set_shadow()`; OtherAvatarsView got `draw_bodies()`,
`effect_anchor()` and a hook around each avatar's draw.

## 2. What starts them

| Event | Path | Effect |
|---|---|---|
| LevelUpNotify | `ClientApp::fishing_event(kLevelUp)` -> `MainGameProc::fishing_event` | rows 8 + 9 (B0021, B0021_01) on that object |
| ItemUseReply, cooking, other avatars' item motions | `ClientApp::avatar_motion(row, object)` -> `MainGameProc::play_effect` | rows 0x13..0x16 (COOK_*), 0x28..0x2A (P_EXP / P_FING / P_EYE) |
| TMTRankNotify | `GameGlobals::tmt.effects` (+ `effects_total`), played by the MainGame update | rows 0 (1st), 1..5 by quarter, 6 + 7 (last) |
| WeatherNotify | `ClientApp::weather_changed(type, value)` -> `MainGameProc::weather_changed` | types 4..6: snow on (value 1) / off |
| the clock (GameTimeNotify) | `WorldScene::lamps_on()`, `lamp_lightmap_index()` | moths, lamp light, the shadow grey (230 at 0:00, 150 at 12:00, 210 at 18:00) |
| FLFish's hooked state (G4c) | `FishingVisuals::fight_particles()` | the FIGHTPTC burst, drawn by X1 (§5) |
| the cast clip (line mode 1) | the FL rod's clip and frame | rod trail inside the .ref clip window |

The screen-space EFFECT.FOB rows (FIGHTING, WIN, LOSE, COMBO ...) go to G4b's
`fl_2dui/fight/sprite_effects` (list); `WorldSpriteEffects::play` refuses them
(`kScreenSpace`), so both lanes can receive every call. 18 rows are world-space: 0..9,
19..22, 35 (the quest NPC's night bulb, not started by anything ported yet), 40..43
(`assets.x1`).

## 3. Running and checking

```bash
ctest --preset win64-release -R x1        # unit + assets + both scenarios + the picture check
bash scripts/x1_perf.sh                   # HARDWARE frame rate with every effect on (needs a GPU)
```

Scenario commands (`front fx ...`, `fl_main/fx_front_probe.h`; "me" = the local object id):
`levelup <obj>` (the LevelUpNotify path), `motion <row> <obj>` (the / avatar_motion path),
`tmt <kind> <obj>` (queue a TMTRankNotify effect), `weather <type> <0|1>`, `effect <row> <obj>`,
`fight <record 0..13> [group] | fight off`, `snow on|off`, `shadow on|off`, `cookerfx on|off`,
`time <h> <m>`, `goto <x> <z>`, `cooker` (stand next to the map's first cooker), `fps [n]`
(wall-clock frame rate of the last n frames), `dump` (the probe into the log). The probe is
`/avatar/fx/...` (`expect world`).

`tests/scenarios/x1_effects.fcs` (Pangaea, 12:00) shoots: `shadow` / `shadow_off`, `levelup`,
`rank_first`, `rank_last`, `cook_buff`, `item_buff`, `cooker` / `cooker_off`, `snow`, `night`
(22:00 next to a lamp), `trace` (the cast), `fight` (the sparks FLFish started by itself during
the fight), `fight_forced` (record 12). `x1_effects_events.fcs` gets the snow from the world's
WeatherNotify at entry (`weather_snow`) and the level-up from the LevelUpNotify after a booked
catch (`levelup_catch`). `x1_effects_check.py` checks every shot against the same view without
the effect and compares with the original client's captures.

## 4. Results

WARP, `ctest -R x1` (numbers from `scenario.x1_effects.check`):

| Check | Result |
|---|---|
| error / missing-texture lines in both logs | 0 |
| level up, rank 1st, rank last, cook buff, item buff: mean difference over the head | 3.0, 5.3, 7.5, 16.9, 29.7 levels (0.03 without an effect) |
| cooker smoke over the grill | 1.9 levels (it glows between the grate bars) |
| snow | 1,448 near-white pixels (203 without); WeatherNotify run 1,846 |
| fight burst (G4c's, drawn by X1) / forced record (outside G4b's fight HUD) | 238 / 1,177 bright pixels (2 in the cast view) |
| shadow round the feet (noon) | 4.75 levels darker |
| `shadow` vs `oracle_pangaea_enter.png` (same spawn, 12:00, camera yaw 0) | whole 20.24, world only 14.52 (without the shadow: 20.25 / 14.53; G3's limit 20) |
| fight sparks vs `oracle_pangaea_fight_reeling.png` (64 x 64 patch round each spark cluster, HUD hidden) | 358 near-white spark pixels vs the original's 342; patch RMSE 60.3 is not telling (a sparkless patch of our water scores 56.9: the water and the burst's phase differ). g4c_swim's burst: §5 |
| G4b's fight views with X1 on (`scenario.g4b_catch.oracle`) | fight_hud 17.91 (no sparks yet at the fight start, as in the original), fight_reeling 22.55 (limit 25) |

The original's noon shadow lies right behind the legs, as ours (`out/x1` / the shots: the shadow
falls along +z at 12:00, short, because the sun is high); the idle frame of the avatar differs
from the capture, so the local numbers do not separate shadow from no shadow (12.11 vs 12.27 over
the ground right of the legs). G3's and G4a's oracle comparisons run with the shadow now.

Hardware (`scripts/x1_perf.sh`, NVIDIA GeForce RTX 5090, 1024x768, no vsync, The Sanctuary =
PiramiZone.flm, 764 objects, 22:00, NPC fishers on):

| Window (300 frames) | average | slowest frame |
|---|---|---|
| seated: shadow, snow, forced fight sparks + rings, lamps, G4b-era HUD | 1,474 fps | 7.87 ms (127 fps) |
| the same without the shadow pass | 1,654 fps | 2.06 ms (485 fps) |
| shadow and lamps only | 1,599 fps | 2.29 ms (437 fps) |
| standing under a lamp: moths, lamp light, snow, level-up + rank sprites (30 frames) | 1,388 fps | 2.22 ms |
| the same, 300 frames | 1,429 fps | 3.62 ms (276 fps) |

On WARP the shadow pass costs about 2.7 ms a frame (98 vs 133 fps on Pangaea), which is why
`scenario.l6_bots` / `l4_tournament` got longer run timeouts under `ctest -j`.

## 5. The fight particles: simulated by G4c, drawn by X1

G4c (on main) ports the fish's swim during the fight and FLFish's FIGHTPTC scheduling / lifetime
and the FGTWAVE rings headless, draws the rings itself, and exposes the live burst as
`FishingVisuals::fight_particles()` (docs/fishing.md "G4c"). X1 draws that burst - there is no
second FIGHTPTC system in the game: `MainGameProc::Impl::init` sets
`WorldEffects::set_fight_source()` to a `FightSource` holding `visuals.fight_particles()`, and the
avatars' late pass draws it after G4c's rings (rings, then) with
the original point-sprite path. The texture follows
the record's texture name picks one of the five fight textures (`fight_texture_named`).
`FishFightFx`'s own FLFish port now only runs for the debug command `front fx fight <record>`.
Probe: `/avatar/fx/fight/{source, external_particles, draws}`.

Checked by real execution: `scenario.g4c_swim` (fish 89 at rank 10: level 8, FIGHTPTC007) now
expects `/avatar/fx/fight/external_particles > 0`, and `scenario.x1_effects.check` compares its
`swim_1` burst with the white sparkles of `oracle_pangaea_fight_reeling.png`: 1,096 near-white
spark pixels in the 64 x 64 patch, 291 at the original's sprite size (FIGHTPTC007's point size 0.33
vs the Perch's FIGHTPTC001 0.17, x3.77) against the original's 342. The x1_effects fight (rank 2):
358 vs 342.

## 6. Not here

FLMonsterFish (the "fish god" MONSTER000.PTC + MONSTER%03d.TGA at MainGame
started from a message our world never sends; boss fish 94 is excluded by W4),
the boss fight's effect lists (A-GC-07), the shadow on map objects whose render-queue group has the
flag (stage 1; the dock under a seated avatar), NPCs in the shadow pass
list, the rod trail and FLFish effects of the other avatars, the FLRodTrace swish sound 0xB
(G4a's sounds), the chemilight (A-G4A-06), the quest NPC's bulb (row 35, L2's NPC).
