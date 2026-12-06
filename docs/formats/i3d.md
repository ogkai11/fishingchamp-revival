# I3D models: meshes, skeleton, skinning, animation, embedded textures (phase A3)

Code: `engine/assets/i3d.*` (loader), `engine/assets/i3d_anim.*` (matrix, key sampling and skin
math ported from the original). Tool: `fc_dump i3d <file|vpath> [--keys] [--verts]`,
`fc_dump i3d scan <folder>`. Tests: `tests/unit/test_i3d.cpp`, `tests/assets/test_i3d_real.cpp`,
`tests/assets/i3d_parity.py` (vs `SH\tools\i3d.py` + `i3d_bulk.py`).

Status: **PROVEN** on all 1,276 loose models under `Models\` and the 95 `.I3D` entries of
`Aquarium.IGD`: every file parses with no skipped or unexpected chunk, every index is in range,
every skin weight set sums to 1 (±1e-4), all 1,439 embedded textures decode, and the per-file
counts match the reference parser exactly (68 files also compared value by value).

| Folder | Files | Vertices | Triangles | Clips |
|---|---|---|---|---|
| Fishes | 181 | 88,112 | 142,146 | 362 |
| Character | 591 | 195,615 | 268,727 | 235 |
| Item | 228 | 42,888 | 54,254 | 142 |
| Map\MapObj | 276 | 58,451 | 56,152 | 18 |
| **Total** | **1,276** | **385,066** | **521,279** | **757** |

## 1. Loader and chunk layout

Statically linked Le3D (`LeI3DLoad.cpp`, `LeLoad.cpp`), in the exe, not in MRenderDX9.
Chunk = `[u16 id][u32 size including the 6-byte header][body]`, little endian.

(archive variant; is the FILE* twin) calls six readers in a **fixed
order**; each one reads the next chunk where it is:

| Order | Chunk | Content |
|---|---|---|
| 1 | `ABCD` | u32 `0xAABBCCDD` (value checked, id not) |
| 2 | `AA00` | u32 `0x20030327` (value checked, id not) |
| 3 | `AA01` | textures: `AA02 { AA03 512-byte path, AA04 complete BMP/TGA file }` |
| 4 | `BB00` | scene: `BB01` 256-byte name, `BB02` body (mandatory) |
| 5 | `CC00` | clips: `CC01 { CC02 512-byte path, CC03 body }` |
| 6 | `DD00` | end; empty in every shipped file (its optional `DD01..DD06` texture block never occurs) |

Scene body `BB02` (read in this order): `1000` u32 `0x19760601`,
`2000` u32 `0x100`, `3000` node table, one `4000` chunk.

Node table `3000`: `u32 count`, then `count` × 100-byte records:
`u32 id`, `i32 parent` (-1 = root), `char name[64]`, `f32 pos[3]`
`f32 quat[4]` x,y,z,w.

`4000` holds mesh nodes `4100` (static) / `4200` (skinned): `u16 node id`, NUL-terminated name,
then `5000` groups. Group `5000`: `u16 group id`, then `5100` material and `5400` geometry (other
children are skipped; a group without `5400` is deleted by the check):

- `5100` (0x100 bytes): `name[0x74]`, `u32 flags`, `f32 uvScaleU`
  `f32 uvScaleV`, `texture0[64]`, `texture1[64]`.
- `5400`: `u32 N`; N × 12 positions; N × 12 normals; N × 8 UVs (multiplied by the uv scale read
  so far: always 1.0 in shipped files); for `4200` nodes N × 24 skin records
  (`u16 bone[4]` then `f32 weight[4]`, bone = node id); `u32 M`; M × 12 triangles (3 × u32).
- Alternative chunks `5101..5106`, `5200`, `5300..5303`, `5401..5404`, `5500/5501` exist in the
  loader but never occur in shipped files.

Clip body `CC03` (in animation mode): `1000` u32
`0x19730326`, `2000` u32 `0x100`, `6000` data

```
f32 start_frame, f32 end_frame, u32 bones
bones x { u32 node_id, u8 has_pos, u8 has_rot, u8 has_scale, u8 pad }
u32 nP, nP x { f32 frame, x, y, z }
u32 nR, nR x { f32 frame, x, y, z, w }
[u32 nS, nS x { f32 frame, x, y, z }]              only if bones[0].has_scale
u32 n, n x u32 per-bone position key counts
u32 n, n x u32 per-bone rotation key counts
[u32 n, n x u32 per-bone scale key counts]         only if bones[0].has_scale
```

Keys are handed out in bone order: a bone with a flag takes the next count from its list and
that many keys from the shared key array. No shipped clip has scale keys; every track has
position and rotation keys. Key counts are often `end - start + 1`, but not always (284 clips
differ). Clip name = file name of the `CC02` path without extension (`_splitpath`),
e.g. `001` (fish), `FA001` (character); SetAnimation looks it up with `_stricmp`.

## 2. Embedded textures

`AA04` holds a complete file: 1,205 BMP and 234 TGA (32 bpp) in the shipped models; all decode
with the A1 decoder. Each is registered under `"<fname><ext>"` of its `AA03` path
(`_splitpath` + `"%s%s"`) in the global texture manager; materials find
it with a **case-sensitive** byte compare of the same key. Every material texture in
the shipped files resolves to an embedded texture of the same model. If a name is not found the
original loads it from disk, which never happens for shipped models.

Texture creation (D3DXCreateTextureFromFileInMemoryEx): default size,
mip levels from the manager, managed pool. When the texture manager's flag is set (set by
when a missing name contains `"KC_"`, string; only cleared by the manager
constructor), textures are created with 1 mip level, no filter and colour key
`0x00FF00FF`, and the texture's flag turns on alpha blending + alpha test at draw time.
**Correction (R2, A-R2-05):** the flag IS set by model loads. Registering an embedded texture
first looks its own key up with; the first registration of a
`KC_` key therefore misses and sets. From then on every texture the manager creates is
colour keyed (the `KC_` one included). In the game the first `KC_` texture is
`KC_c02_c000.bmp` in `C02_0001.i3d`, loaded by FLAvatarModelMng at the start of character select,
so C01's body textures are plain and nearly everything loaded later is keyed. See §7.

## 3. Material fields (settled: the readers)

Group draw state is set by ** ** (the group's render function):

- **flags ** `SetRenderState(D3DRS_CULLMODE,
  flag ? D3DCULL_NONE: D3DCULL_CCW` (render state 0x16, value `(-(flag != 0) & ~1) + 3`).
  165 shipped groups have it set (value 1); 1,595 have 0.
- **texture1 = "alpha blend this group".** The loader loads the
  texture1 file and sets whenever the name is not empty. The draw function never
  binds the texture1 texture (is only copied); it only reads
  `ALPHABLENDENABLE = 1, SRCBLEND = SRCALPHA, DESTBLEND = INVSRCALPHA`, reset after the draw.
  In the 392 shipped groups that set it, texture1 names the same file as texture0 (the 3ds Max
  opacity map = the diffuse TGA with alpha).
- texture0 is bound to stage 0. If that texture has the colour-key flag
  alpha blend + `ALPHATESTENABLE`, `ALPHAREF` (0xB0, set),
  `ALPHAFUNC = GREATER`.
- uv scale is applied to the UVs at load time (always 1.0 in shipped files).
(not from the file) enables specular; (runtime) adds a projected
  texture on stage 1 (camera-space position texgen). Both are set by game code, not by I3D data.

## 4. Transforms: composition order (settled)

**Everything is model space. There is no parent-chain multiplication at runtime.**

- Node table pos/quat are the MODEL-space bind pose. builds `bind = R(q)` with the
  translation row = pos (then writes 3) and stores
  `inverse(bind)` next to it (runtime node). Proof in data: bone
  positions in F000100_H run monotonically along the body (-0.542 … 0.469), and every key at a
  fish clip's start frame equals its node's bind pos/quat exactly.
- A track's matrix at time t: no scale keys: `M = R(q(t))`; with scale keys:
  `M = Scale(s(t)) * R(q(t))`; then translation row = `p(t)` (row vectors: v' = v·S·R + T).
- Per frame: every track writes its M into an array indexed by **node id**
  then `palette[i] = inverse(bind_i) * M_i` for each node-table index i
  (is `this * param`). Skinned vertices blend palette entries; a static mesh node uses
  `palette[node id]` as its matrix (copies it to).
- Parent ids only build the track tree (a track is rejected when its node is missing
  or its parent is -999); the tree is not used to compose matrices.
- **R(q) convention:** produces `m01 = 2xy − 2zw`, `m10 = 2xy + 2zw`, … — the
  transpose of `D3DXMatrixRotationQuaternion(q)` (= D3DX applied to the conjugate). With row
  vectors this is what the exporter's quaternions expect; R2 must use it (or conjugate q before
  D3DX/DirectXMath).
- Untracked nodes: the matrix array is allocated as zero matrices (with) and
  is not reset when the clip changes, so untracked nodes keep what an earlier clip wrote (zero
  on first use). 306 of 757 clips leave nodes untracked: skinned mesh nodes (`glove`, `pants`,
  `FishingRod_L`, …), whose palette entry no vertex uses (checked), and `Dum_rod_01` in 7 clips
  of `Item\FishingRod\C04_FB000.i3d` (CA001, CA002, PC003, PA005, PA007, PF006, PF007).
  `i3d::sample_clip` reproduces this (caller-owned, persistent array).
- Node ids equal the table index in all but 3 files: `Fishes\F003600_H.i3d` (index 15 has id 0),
  `Map\MapObj\Artifact\Battle_01_02_Bamshoot_02.i3d`, `Map\MapObj\Artifact\E_airb.i3d`
  (garbage ids). The original indexes tracks by id and the palette by index; we keep both raw.

Skinning is done on the CPU: `p' = Σ (p · palette[bone_k]) · w_k`, stopping at the
first zero weight; **normals are not skinned** (they stay in the bind pose). Shipped skin
records have 1–4 influences with no zero weight before a non-zero one (tested), so a GPU
4-weight blend gives identical positions. 214,204 records use 1 bone, 46,507 use 2, 253 use 3,
66 use 4.

## 5. Animation time and frame rate (settled: 30 frames per second)

Clip times are in **frames**. Every caller converts elapsed seconds with the float constant
**30.0 **:

- the avatar's Animate
  is called with `FLApp elapsed seconds * 30.0` by the frame update and passes the value to
  the animation update, which advances and samples the clip;
- FLFish: the same advance with `elapsed * 30.0`;
- three more callers and the main-game update.

The elapsed time is real seconds: `(QPC now − QPC frame start) / QPC frequency`.

Clip playback: `frame += delta`; past `end_frame`: looping clips jump to
`start_frame` (not modulo), others clamp to `end_frame` and stop; before `start_frame`: clamp and
stop. SetAnimation sets the loop flag and restarts at
`start_frame`. A clip of frames 10..50 lasts 40 / 30 = 1.33 s.

Key sampling: positions/scales linear, rotations slerp
shortest path, linear weights when `1 − cos < 1e-6`; before the first key → first
key, after the last → last key.

## 6. CPU structures for the renderer (R2)

`i3d::Model` = textures (decoded BGRA8 + raw bytes), nodes (bind, inverse bind), mesh nodes →
groups. A group is one draw: flat `positions` (xyz), `normals` (xyz), `uvs` (uv, scaled),
`skin` (u16×4 bones + f32×4 weights per vertex, skinned nodes only), `indices` (u32×3 per
triangle), and its material (two_sided, alpha_blend, texture indices). Clips hold per-node
key lists. `i3d_anim.h` gives the reference math: `sample_clip`, `skin_palette`,
`skin_positions`, `advance_clip`, `kFramesPerSecond`.

## 7. Rendering (R2): CPU skinning, draw state, texture manager

Code: `engine/render/model.*` (`TextureCache`, `ModelResource`, `ModelInstance`), avatar assembly
in `fl_objects/` (see `docs/avatars.md`). Tests: `tests/render/test_models.cpp`.

- **Skinning stays on the CPU, like the original.** Each `advance` samples the clip,
  builds the palette and blends the positions of every skinned group into the instance's own
  vertex buffer; normals stay in the bind pose. This reproduces every quirk exactly (first zero
  weight ends the blend, stale matrices of untracked nodes, bones outside the palette ignored)
  and keeps the R1 uber-shader unchanged. Cost: ~1,000 vertices per character.
- **Model draw:** a model with an animation set sets WORLD per mesh node:
  static nodes `palette[node id] × model world`, skinned nodes `model world`;
  without an animation set WORLD = model world once. Not visible: nothing drawn.
- **Group draw:** CULLMODE = two-sided ? NONE : CCW; no material → texture NULL;
  texture1 named → SRCALPHA/INVSRCALPHA blend; texture colour keyed → blend + alpha
  test (ALPHAREF set, GREATER); stage 0 texture = texture0 looked
  up by key in the global manager; FVF 0x112, stride 0x20, TRIANGLELIST. The caller sets the
  scene state (material, lights, ambient, LIGHTING on, stage 0 MODULATE TEXTURE ×
  CURRENT, alpha SELECTARG1 TEXTURE).
- **Global texture manager:** textures are shared across models by key (a later model with the
  same key uses the first one's texture); mip (never
  changed); D3DX_DEFAULT size rounds up to a power of two (3 shipped textures need it:
  `C03_C203.bmp` 128×130, `PLobpost_02.bmp` 128×124, `Ton_placard_01.bmp` 256×109).
- **Clip time:** per instance. A model can play another model's clips (the worn rod
  `C0x_FL###` plays `C0x_FB000`'s clips with its own time). SetAnimation on a missing
  name leaves the instance with no clip (it then keeps its last pose).
- **Attachment points:** the model-space node matrix (the sampled track matrix by node
  id, not the palette) times the owner's world matrix.
