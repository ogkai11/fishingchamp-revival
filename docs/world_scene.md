# World scene (phase R3)

The main-game world as the original draws it: terrain with blended tile layers, animated water,
sky box and stars, the placed map objects and NPC models, the sun and the day/night clock,
street-lamp light, the cooker light, weather fog, and the third-person camera FLCamera.

Code: `fl_objects/` `camera.*` (FLCamera), `terrain.*` (LeHMap draw + LeWaterAni),
`sky.*` (LeSkyBox), `sun_light.*` (SUN.INF, clock), `map_objects.*` (object instances, render
queue, tall-object fade), `world_scene.*` (one frame in the original order), `le3d_math.h`
(the Le3D vector/matrix helpers), `scene_texture.*`. Viewer: `tools/fc_viewer/map_view.cpp`.
Tests: `tests/unit/test_world_math.cpp` (label unit), `tests/render/test_world.cpp` (render).

## 1. Using it

```bash
V=build/win64/bin/Release/fc_viewer.exe
$V --warp --map Forest.flm --time 12:00 --shot out/r3/forest_noon.png    # map centre, mode 0
$V --warp --map 6 --time 22:00 --shot out/r3/forest_night.png
$V --warp --map 0 --overview --shot out/r3/map00_overview.png           # top-down, x right, z up
$V --warp --map 0 --cam 40,0,40,45,15 --shot out/r3/trees.png            # target x,y,z, yaw, pitch (deg)
$V --map 0 --time 22:00 --bench 300                                      # hardware frame time
$V --map 0                                                               # window: WASD, drag, wheel, T, F, 1/2/3
```

`--map` takes 0..10 (the LoadMap table) or a name (`Forest`, `Forest.flm`).
The printed line gives the visible tiles, water quads, lamp-lit tiles, objects drawn/created,
queued groups, faded objects, lamp glows, draw calls, sky (1..4), star mode and warnings.
`--shot` exits 1 when anything is missing (texture, model, file).

## 2. One frame

| Step | Original | What happens |
|---|---|---|
| clear | | Clear(TARGET\|ZBUFFER, black, 1.0) |
| scene state | | VIEW/PROJECTION, white material, light 0 = sun, light 1 = cooker light, AMBIENT, LIGHTING on, stage 0 colour TEXTURE x CURRENT, alpha TEXTURE |
| fog | | only with weather 7: linear vertex fog, start 0, end 470 -> 70 (15/s), colour 0xE3DDDD |
| terrain | FLTerrain -> LeHMap | cull; if any tile is visible: sky + stars, tiles, objects, lamp ground light |
| avatars, lamp moths | | later phases (G3, X1) |
| water | | fogged |
| cooker light | | light 1 at a visible cooker within 15 of the avatar, while the lamps are on |
| sorted pass | | faded tall objects and lamp glows, farthest first (comparator: descending squared distance), fog off |

## 3. Terrain (LeHMap, default path MapOption = 0)

- **MapOption.** LeNewMap gets registry value
  `HKLM\Software\BETO\FishingOn\MapOption` (reads it, writes 0 the first time; the
  options page toggles it). 0 = the per-tile path ported here; 1 = the LeNewMap
  two-stream tile-group mesh, not ported (A-R3-01).
- **Buffers.**: the dd61 vertices (FVF 0x112, 4 per tile) in one vertex buffer.
- **Culling.** walks the dda0 quadtree (box test, camera-inside test)
  and lists the visible leaves = tiles. We test every tile box (x..x+1, its height range, z..z+1)
  against the frustum (A-R3-02).
- **Tiles**: ALPHABLEND SRCALPHA/INVSRCALPHA, ALPHATEST ref 8
  GREATEREQUAL, sampler 0 CLAMP, stage 0 alpha = TEXTURE. Visible tiles go into buckets:
  base (ITF dw12, variant dw13 -> `ITF.ff30[variant]`), overlays (ITF dw4+l, mask dw8+l ->
  `ITF.ff20[mask]`, until mask -1 or 14). Base buckets draw first (ITF 0..4, variant 0..3), then
  the overlays (ITF 0..4, mask 0..13). The original issues one TRIANGLESTRIP(tile*4, 2) per tile;
  we draw each bucket as one indexed list of the same triangles in the same order.
  Tile textures have one mip level (LeTexture).
- **Lamps.** While the lamps are, every visible tile with dw14 = 1 is listed
  and marks its lamp (dw15) as seen this frame: that is the FLM aa00 `enabled` field
  (record +0, cleared every frame). then draws the listed tiles again
  with `LIGHTMAP00n.TGA` (Effect.IGD), UVs from the lamp's 5x5 cell table, LIGHTING off,
  SRCALPHA/ONE.
- **Water** (LeWaterAni): the first water body's quads (FVF 0x52) under the
  visible tiles whose dd72 flag is set (quad = dw17), texture = current frame, colour TEXTURE x
  DIFFUSE, alpha DIFFUSE, texture coordinates from the camera-space position with
  TEXTURE0 = inverse(view) * M, u = x / 4, v = y - z / 4 + grid / 4,
  WRAP. Frames advance when more than `230 - 20 * dd80` ms have passed (sets
  the delay because the animator always exists): dd80 = 10 in every map -> 30 ms.
  The dd79 floats are stored and not read by the draw.

## 4. Sky and stars (LeSkyBox)

- Quads (traced from the stack stores): four walls 10 units around the eye, 2 below
  to 3 above it, FVF 0x102, u 0..1 left to right, v 0 top. World = translation to the eye
  (writes the eye into the matrix row 3), Z off, LIGHTING off.
- Textures: `SKY_0n.BMP` (Misc.IGD, 256x256): 1 at 05-06 h, 2 at 07-19 h, 3 at 20-21 h, 4
  otherwise (chosen at the first clock call after MainGame init).
- Transitions: at minute 0 (alpha 0) or 15 (alpha 150) of hours 4, 6, 19,
  21 the next sky fades in over the current one (FVF 0x142 copy, alpha = progress), +2 per second
  until 255 (128 s), then the index advances.
- Stars: CONSTELLATION01..04.TXT (Misc.IGD), one per wall, 30 lines of 120
  digits; digit d in 1..3 = a star of level d-1 at `(col*0.83 - 50, 12 - 0.3 row, 50)` (wall 0;
  the others rotate). Point sprites of SKY_STAR_01_001.TGA, sizes 6.1, 7.0 and a twinkling 7..15
  Star mode from the hour: 1 (00-03, 23 h) all levels, 2 (04, 22 h) levels 1-2,
  3 (05, 21 h) level 2, 0 none.

## 5. Sun and clock

sun axis = (0, 1, 0) turned -67 degrees about X quaternion -> matrix
  (0, 0.391, 0.921). SUN.INF (Effect.IGD, 0x480 bytes) = 48 diffuse +
  48 ambient RGB triples, one per half hour; ambient entries 0..12 and 42..47 become
  min(c + 0.15, 0.6).
- Clock: t = hour + minute/60.
  Direction = -((1, 0, 0) * R(axis, angle16)), angle16 = ftol(-(t + 18) * 65536/24)
  06:00 light travels to -X (sun in the east), 12:00 (0, -0.921, 0.391), 18:00 to +X.
  Colours = linear interpolation of the two table entries around 2t; the diffuse goes
  to light 0, the ambient to D3DRS_AMBIENT (ftol(c * 255)).
- Lamps on when t < 6.15 or t >= 20.5; light map index 0..4 from 20:30 to 21:30, 4 at
  night, 5..8 from 05:15 to 06:09.

## 6. Objects (ReadObjectList + LeHMap)

- Load: file order; a model whose file name was loaded before is shared; before a new
  model loads, the texture manager's colour-key flag is set to the object's byte
  Trees use it: magenta backgrounds are keyed out and drawn with alpha test 0xB0.
- Per frame, for objects of the visible area within sqrt(7000) of the eye: role lists, animated
  NPCs (flag 0x4000) advance by dt*30 frames and pick IA001/IA002/IA003 at random when idle
  (FIX7: `NPC\N008_Fish.i3d` has only IA001, two skinned fish swaying in place, so the pool
  fish loop IA001 and never leave their spot; the FLM fish path of Paradise is read only by
  for the fish-god FLMonsterFish, not by these fish); flag 0x40 objects that hide the avatar (line eye->avatar within the
  bounding sphere and through the box before the avatar) are drawn later with texture-factor
  alpha 0x7F (or 0x33 when the line passes within 0.2 x radius) and alpha ref 0x32
  every other group goes into the render queue, sorted by texture
  drawn group by group.
- Street-lamp glow (FLStreetLamp): a 2.4 x 2.4 LUMINANTBULB.TGA quad at the
  lamp position turned towards the eye, SRCALPHA/ONE, drawn for lamps seen this frame within 80
  units while the lamps are on.

## 7. Camera (FLCamera)

| mode | FOV | distance | pitch | aim height | yaw |
|---|---|---|---|---|---|
| 0 | 0.785 | 10.2 | 0.75 | 1.75 | mouse |
| 1 | 0.785 | 15.8 | 0.825 | 0 | from the aux direction + 0x1D4; target += aux * 5.3 |
| 2 | 0.43 | 20.0 | 0.619 | 0.85 | from the aux point (pi +- acos) |

Every update sets FOV, near 0.1 and **far 100** (pushes 0x42C80000; the
150 of MainGame init only lasts until the first update). View
`dir = row 2 of RotationX(pitch) * RotationY(yaw)`, `eye = target + (0, h, 0) -
dir * distance`, look-along matrix with up (0, 1, 0). Zoom steps a counter
0..40 by 2: mode 0 FOV 0.785 - 0.0096 n and pitch 0.75 - 0.0185 n; mode 1 0.785 - 0.008875 n /
0.825 - 0.017625 n; mode 2 also the distance 20 - 0.28075 n.

## 8. Checks (WARP, real assets)

- `render.world_maps`: all 11 maps, centre, mode 0, 12:00 and 22:00: luminance variance > 25,
  no warning, one instance per FLM object (5,564 in total), every instance drawn with culling
  off. Images `build/win64/test_out/render/r3_map<nn>_<hhmm>.png`.
- `render.world_day_night`, `render.world_water_anim`, `world.*` unit tests.
- `scripts/verify.sh` writes `out/r3/map<nn>_<hhmm>.png` (22 images) and fails on a warning.
- Hardware (RTX 5090, `--bench 300`): PiramiZone (764 objects) 1.6 ms per frame from the centre
  at 22:00; 3.4 ms with every tile and object drawn (overview, no culling).

## 9. Not here (later phases)

X1 added the avatar shadow texture on the terrain (`Terrain::set_shadow`), the lamp moths, the
cooker particles, snow and the lamp light on the avatars through small WorldScene hooks
(`before_terrain`, `after_avatars`, `draw_cooker`, `sorted_extra`): `docs/effects.md`.

Interactive NPC behaviour, the MapOption = 1 terrain, other avatars' lamp light (stage 1
projection). Open questions: section "R3" of `docs/assumptions.md`.
