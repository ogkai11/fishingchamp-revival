# Avatars: model assembly, attachments, animation (phase R2)

Code: `fl_objects/avatar_model_mng.*` (FLAvatarModelMng), `fl_objects/base_avatar.*` (the avatar
look: FLBasicBaseAvatar plus the in-game rod of FLBaseAvatar), `engine/render/model.*` (model
instances, see `docs/formats/i3d.md` §7). Viewer: `tools/fc_viewer`. Tests:
`tests/render/test_models.cpp` (`ctest -L render`).

## 1. What a character is made of

CHARACTER.FOB row (0x28 bytes) of C01..C04 (only these 4 get models:
flags `1,1,1,1,0,0`):

| Part | File (C01) | How it is shown |
|---|---|---|
| body + face | `Character\C01\C01_0001.i3d` | the avatar's model; owns the skeleton, the 57 clips and the dummies; its `face` mesh stays |
| head (hair) | `C01_h000.i3d` | its own static model at `Dum_Hair` |
| coat | `C01_C000.i3d` | mesh nodes replace the body's `coat` |
| pants | `C01_P000.i3d` | replace `pants` |
| gloves | `C01_G000.i3d` | replace `glove` (`Glove`: names compare with `_stricmp`) |
| shoes | `C01_S000.i3d` | replace `shoe` |

The body file already contains default coat/glove/pants/shoe meshes, but the original still loads
the 4 part files and swaps them in (with "not equipped" uses the CHARACTER names).

FLAvatarModelMng init preloads, per enabled character: the body (path
`"%s%s\\%s"` = Character dir + code + file), the head, the rod skeleton
`Item\FishingRod\C0x_FB000.i3d` (`"%s%s%s_FB000.i3d"`), then `Item\Cork\Cork_Ani_000..002`
`Item\Cooker\Cooker000..005`. Each avatar gets copies
Worn items go through with a per-slot cache (slot table
category 1→0, 2→1, 3→3, 4→2, 5→4, 6→5, 7→8, 8→7 or 6, 10→9, 11→10).

## 2. Equipment (ITEM.FOB category = key byte 0)

| Cat | Item (example) | ITEM field used | Folder | Shown as |
|---|---|---|---|---|
| 1 hair | `C01_H200.i3d` | model | `Character\C0x\` | replaces the head model at `Dum_Hair` |
| 2–5 clothes | `C01_C002.i3d` ... | | `Character\C0x\` | mesh swap into the body |
| 6 glasses | `C01_L001.i3d` | | `Item\SunGlasses\` | model at `Dum_Glasses` |
| 7 bag | `C01_B001.i3d` | | `Item\Bag\` | model at `Dum_Bag`; hidden while fishing |
| 8 rod | `C01_FS001.i3d` + `C01_FL001.i3d` | | `Item\FishingRod\` | FS (static) at `Dum_Rod`; in fishing mode the FL rod (skinned, plays `C0x_FB000`'s clips) at `Dum_Rod` |

Mesh swap: the part's node ids are mapped to the body's
by node name; every skin bone id and the mesh node id are rewritten; then each part mesh node
replaces the body mesh node of the same name (the old one is deleted, the part one appended at
the end of the list). A part mesh with no namesake would make the original loop forever; we log
and skip it (none in the shipped files).

`.ref` files next to the FL rods (52 files) are NOT attach points (report 01 §6 guessed so): FLPlayerRod
reads them as rod-trace data (`u32 2`, 0x218 bytes = 2 × {u32, u32 (0x6B / 0x3B),
name[256] "FishingRod_L"} + 8 pad, `u32 3`, 0x324 bytes = 3 × {u32 0x44, u32 0x4C, clip name[260]
"PC001"...}) used by
the cast/fight rod trail (FL_SFX). Phase X1/G4 owns them; the reader
and the exact layout (two 0x10C point records with char[260] names) are in `docs/formats/ref.md` (A6).

## 3. Attachments and per-frame update

Dummies are found by name in the body's node table (`Dum_Hair`, `Dum_Glasses`
`Dum_Bag`, `Dum_Rod`; all four must exist). Animate (argument =
seconds × 30):

1. if the body's clip has stopped, SetAnimation(0x36 = SM000, loop) (guarded version);
2. body advance + world = avatar world
3. bag matrix = node matrix(Dum_Bag) × world, rod matrix = node matrix(Dum_Rod) × world;
4. head advance, world = node matrix(Dum_Hair) × world; glasses world = node matrix(Dum_Glasses) ×
   world; bag world (if shown); rod world (the FL rod also advances).

"Node matrix" is the model-space matrix the clip wrote for that node id, so a dummy
that the clip does not track keeps a stale (or zero) matrix, like the original.

Render: body, head, bag, glasses, rod.

## 4. Animation names

SetAnimation(i) plays the clip named by entry i of the table FLApp fills at
(`kAnimationNames`, 67 entries: 0 FB000, 1 FM001, ..., 8 PC001, ..., 54 SM000, ...,
66 CA002) on the body, the head and the FL rod. The main bodies
(`C0x_0001.i3d`, 57 clips) have no SM000..SM003: those live in `C0x_0002.i3d`, the body the shop
preview avatar loads. `fc_viewer --shop-body` uses it.

Not ported yet (later phases): face expression textures (`C%02d_FC%03d.BMP`, `C%02d_PL%d01.BMP`,
swapped by SetAnimation for indices 0x1E..0x25 and 0x2F..0x35), corks, bait, the chemi
light, cookers, the fishing line.

## 5. Lighting used by the viewer and tests

The character-select scene (CharChoice begin): ambient (0.7, 0.7, 0.7)
one directional white light (defaults) along normalize(0, −1, 1)
material white (A-R2-02). Projection FOV π/4. `render::frame_bounds`
places the camera on the model's bounding sphere (the original's camera is a later phase).
