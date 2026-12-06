# FLM maps, ITF texture packs, ITC tile sets (phases A4a + A4b)

Code: `engine/assets/flm.*` (loader steps, data model, height queries), `itf.*`, `itc.*`,
`chunk_file.h` (in-memory FILE + chunk headers), `fl_main/load_map.*` (the LoadMap sequence).
Tool: `fc_dump flm <map> [--tiles]`, `fc_dump itf <file> [--water]`, `fc_dump itc <file>`.
Tests: `tests/unit/test_flm.cpp`, `tests/assets/test_flm_real.cpp`, `tests/assets/flm_parity.py`.

Status: **PROVEN** on all 11 shipped maps. Every byte is consumed, no file has trailing bytes,
and no chunk is unknown or skipped. The parity test matches `SH\tools\flm_full.py` on 207,991
values (every object name, sub-folder, flags and matrix; every chair seat, position and facing
within 1e-5; height meshes, lamps, fish paths, water, terrain fields). All 15 TBase packs, 3 TWater
packs and 5 tile sets parse, and every embedded image decodes.

Research source: `SH\reports\A4b_flm_tail.md` (byte-level tail spec). Addresses are


## 1. How the original reads an .flm

The file is read with plain `fread` calls in a **fixed order**. Each chunk header is
`u16 tag, u32 size` (the size includes the 6 header bytes; reader). **Sizes are ignored**
except inside the water container `dd75`, which is walked by size (peek, skip).
The port keeps that order, one `FlmReader` step per original function:

| # | Step | Tags in order | Kept by the client |
|---|---|---|---|
| 1 | header | `aaaa` u32 0xABABABAB, `aaab` u32 0x20040510 | check |
| 2 | terrain → LeNewMap | `dd00` 0xACCAACCA, `dd10` 0x20040127, `dd20` f32 scale, `dd31` (u32 editor id, u32 grid_x) or `dd30` (grid_x), `dd40` grid_z, `dd50` char[256] tile set, `dd61` vertices, `dd83` tile records (or `dd70` = none), `dd72` water flags | yes |
| | water | `dd75` container → `dd76` body: `dd79` 4×f32, `dd80` u32, `dd81` char[256] texture, `dd99` u32 count (read whatever the tag), `dd89` count × 0x1C vertices | yes |
| | | `dda0` quadtree: (4^(L+1)−1)/3 nodes × 0x1C, L = trunc(log2(max(grid_x, grid_z))) | yes |
| | | `a000` i32 groups; per group `a200` u32 n, `a212` n × {4 u32, 8 vec3} | written to, never read |
| 3 | fish groups | `b000` count, per group `b400` count + `b410` n × 32 B | read and dropped |
| 4 | objects | `c000` i32 count, `c101` count × 0x150 | yes |
| 5 | start range | `e000` vec3, `e100` vec3 | read and dropped |
| 6 | NPC list | `f000` count, `f100` count × {u32 len, char[len], 0x44 matrix} | read and dropped |
| 7 | height meshes | `c300` count (must equal the objects with flag 0x10), `c401` count × 0x2B8 | yes |
| 8 | lamps | `aa00` u32 n, n × 0x60, n × 900 | yes |
| 9 | fish paths | `ba00` i32 n, per path i32 m + m × (i32 x, i32 z) | yes |

Tag checks: LoadMap's own readers (steps 3–9) fail on a wrong tag with the original texts
("FLM_OBJECT_LIST and Chunk Tag MisMatch!", ...). The header and LeNewMap do NOT check most tags;
the port reads on as the original does and records a warning instead. The real-file test requires
zero warnings. Error texts are the original strings, e.g. "Read Object List
FAILED!", "Not Match between Height Object Number and Height Mesh Number!".

**Unknown chunks:** none. No chunk in the 11 files is skipped or unread.

Guards that are not in the original (a hostile file would crash or overrun it): grid side above
4096, counts that need more bytes than the file holds, an NPC name longer than 256 bytes, a fish
path with more than 30 points, a container child with a size below 6. Each one fails the load.

## 2. Terrain

- `dd61`: 32-byte vertex `pos[3], normal[3], uv[2]` (FVF XYZ|NORMAL|TEX1), 4 per tile in the
  order (x,z), (x,z+1), (x+1,z), (x+1,z+1); tile index = z × grid_x + x. Defaults when absent
  flat, normal (0,1,0), uv (0,1), (0,0), (1,1), (1,0).
- Forest: grid 64 (16,384 vertices), heights −2.0 … 3.863. All other maps: grid 128 (65,536).
  Scale 1.0 everywhere. The quadtree root object count equals the object count.

### 2.1 Height query (also in place)

`terrain_height(x, z)`: tile (floor x, floor z), outside the grid → FLT_MAX. With
fx = x − floor x and r = fx / (ceil z − z) (r = FLT_MAX when z is an integer):
r < 1 → triangle (v0, v1, v2), else (v1, v3, v2). The plane comes
(n = normalize((p1−p0) × (p2−p0)), d = −n·p0) and y = −(a·x + c·z + d) / b.
r < 1 is the lower-left triangle fx + fz < 1. **Quirk:** on an integer z the original uses the
upper triangle's plane (extrapolated); the port keeps it. Test: 100 random points per map equal
an independent barycentric evaluation of that rule within 1e-4.

### 2.2 Walk height on height meshes

For a point inside a mesh's outline (point-in-polygon: inside when no edge has the point
more than 0.0001 to its right, test (p.x−a.x)·e.z − (p.z−a.z)·e.x ≥ −0.0001): one quad → plane 0;
otherwise the first quad that contains the point. y = −(a·x + c·z + d) / b.
The avatar move code uses the height mesh first, then the terrain and the
tile attribute: `fl_main::walk_sample`. See ASSUMPTION A-flm-1 for the candidate order.

## 3. Tile record (`dd83`, 0x74 bytes; runtime copy, stride 0x78)

Meanings from the code that reads the runtime copy:

| dword (offset) | Meaning | Evidence |
|---|---|---|
| 0–3 | ground type at each corner, 0..3 (editor data) | no reader found; consistent with layers |
| 4–7 | ITF (index into the ITC list) of overlay layer 0..3 | bucket `mask + 0x24A + itf*14` |
| 8–11 | blend image (0..13 in that ITF's ff20 list) of layer 0..3; −1 or 14 ends the list | |
| 12 | ITF of the base texture | texture = `ITF[dw12].ff30[dw13]` |
| 13 | base variant (0..3) in that ITF's ff30 list | bucket `dw13 + 0x236 + dw12*4` |
| 14 | 1 = lit by a street lamp | collect lit tiles |
| 15 | lamp index (aa00 list) | (ground decal), (lamp position) |
| 16 | walk attribute: 1 blocked, 400 blocked edge of a cook zone, 401–406 cooking area, 0/3/500 no rule found | |
| 17 | index of this tile's water quad in the water vertex list (vertex dw17*4), −1 = dry | draws it when the dd72 flag is set |
| byte | 1 = draw the tile | |
| 19–28 | 0 | — |

Proven on all maps: dd72 flag set ⇔ dw17 ≥ 0; the dw17 values are exactly 0 … (water vertices/4 − 1),
each once. Lamp-lit tiles = 25 × lamps, and each lamp's 25 cells point at tiles whose lamp index is
that lamp. Base variants exist in their pack. Paradise has a few garbage dwords after a layer
terminator (−3, 0xCDCDCDCD); they are never read.

Drawing (for R3): base pass `ITF[dw12].base[dw13]` (opaque 32×32), then up to 4 alpha-blended
overlays `ITF[dw4+l].blend[dw8+l]`.

## 4. ITF and ITC

**ITC** (LeTileSet): `ee00` 0xBAABBAAB, `ee10` 0x20030506, `ee20` container of `ee30`
char[256] names. Name k = ITF k: `Models\Map\TBase\<name>.itf` (LeHMap). Every shipped set has 4.

**ITF**: `ff00` 0xABBAABBA, `ff10` 0x20030430, then
- TBase (LeTile): `ff20` list of 14 (`ff21` char[256] name + `ff22` embedded TGA) = the
  **blend overlays** (32×32, 32 bpp, alpha masks); `ff30` (`ff31` count, then pairs) = the
  **base variants** (opaque). Gras02, soil05 and Ston01 hold 3 variants, the others 4.
- TWater (LeWaterBase): only `ff30`: 12 animation frames (64×64 BMP, 24 bpp).

## 5. Map tail (A4b)

Object record (0x150): char[128] model, char[128] sub-folder (`Models\Map\MapObj\<subdir><model>`),
u32, 0x44 matrix (D3D rows, translation m[12..14]) + flag, u32 attribute flags, 4 bytes.
Flags: 0x1 chair, 0x10 height mesh, 0x40 tall prop, 0x400 bait spot, 0x1000 cook tile,
0x4000 animated NPC, 0x10000 cooker, 0x80000 interactive NPC (kind from the model name:
N002_Quest 1, N003_Durab 2, N004_Colle 3). After the chair test, takes the first of
0x1000 > 0x400 > 0x4000 > 0x10000. The model cache shares models by file name only.

Chairs: seat number = order among chair objects; the avatar sits on the chair matrix turned 180°
(SetChairPosition). `FlmChair.look` = chair +Z, `avatar_yaw_deg` = after the turn.
Height mesh record (0x2B8), lamp record (0x60 + 900), fish paths: see the A4b report §2.3–2.5.
Totals: 5,564 objects, 690 chairs, 498 height meshes, 67 lamps, 1 fish path (Paradise),
0 fish groups, 0 NPC-list entries, start range (0,0,0) on every map.

## 6. Map Select slot → map file (11 rows)

Slot k shows `TXTDATA.TXT ;MapName[k]`; the client loads ChannelList row 0's `map_index`
(table). Our world service sets `map_index = slot`
(ASSUMPTION A-map-1, strongly supported: A4b report §6).

| Slot | ServerList id | Map index | .flm | Minimap | Tile name | Level text |
|---|---|---|---|---|---|---|
| 0 | 15 | 0 | PiramiZone.flm | MMAP01.BMP | The Sanctuary | Beginner Map |
| 1 | 12 | 1 | Paradise.flm | MMAP02.BMP | Paradise Island | All Levels |
| 2 | 11 | 2 | PsALand.flm | MMAP03.BMP | Piscis (Austrinus) | All Levels |
| 3 | 13 | 3 | BDriver.flm | MMAP04.BMP | Blue Dragon | All Levels |
| 4 | 10 | 4 | pangaia.flm | MMAP05.BMP | Pangaea | All Levels |
| 5 | 14 | 5 | Aquafarm.flm | MMAP06.BMP | Aquafarm | Level 50 + |
| 6 | 16 | 6 | Forest.flm | MMAP07.BMP | Bamboo Forest | Level 100 + |
| 7 | 17 | 7 | Paradise2.flm | MMAP08.BMP | The Whirling | Level 30 + |
| 8 | 18 | 8 | BDriver2.flm | MMAP09.BMP | Dragon Island | Level 30 + |
| 9 | 19 | 9 | Pangaia2.flm | MMAP10.BMP | The Zuma Isles | Level 30 + |
| 10 | 20 | 10 | Tournament.flm | MMAP11.BMP | TournamentMap | All Levels |

## 7. Open questions

1. Flag 0x40 (tall props): the purpose of the camera test is a guess (fade when blocking).
2. ~~Lamp `enabled` is 0 in every file; who switches it on at runtime?~~ R3: it is the "seen this
   frame" flag: clears it every frame and sets it for each lamp-lit visible tile
   while the lamps are on; FLStreetLamp draws the glow only when it is set
   (docs/world_scene.md §3).
3. Tile attributes 0, 3 and 500: no client rule found.
4. Object bytes 0x14C/0x14D (→ load option).
5. Water: R3 found that `dd80` sets the animation frame delay, 230 - 20 * dd80 ms
   30 ms in every map, and that `dd79` is not read by the draw
   (docs/world_scene.md §3).
