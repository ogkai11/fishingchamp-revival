# REF rod-trace files (phase A6)

Code: `engine/assets/ref.*`. Tool: `fc_dump ref <file>`, `fc_dump ref scan`.
Tests: `tests/unit/test_effects.cpp`, `tests/assets/test_effects_real.cpp` (also checks every
point against the matching rod model), `tests/assets/effects_parity.py`.

Status: **PROVEN** on all 52 files (`Models\Item\FishingRod\C0x_FLnnn.ref`, 1348 bytes each):
every byte consumed; every point names a mesh node, sub-mesh id and vertex index that exist in
the `.i3d` with the same name. Not attach points (report 01 §6 guessed so; see docs/avatars.md).

## 1. Reader

FLPlayerRod::LoadTrace(path): `fopen(path, "rb")`; the path is `"%s%s.ref"`
next to the FL rod model. Failures clear rod
(trace off) and log lines 0x1D2 (open), 0x1DD (first count), 0x1E9 (second count).

| Off | Size | Rod | Field (`RefFile`) |
|---|---|---|---|
| 0x000 | u32 = 2 | – | point count (checked) |
| 0x004 | 2 × 0x10C | +0x744 | `points`: u32 `submesh`, u32 `vertex`, char[260] `node` |
| 0x21C | u32 = 3 | – | clip count (checked) |
| 0x220 | 3 × 0x10C | +0x95C | `clips`: u32 `frame_start`, u32 `frame_end`, char[260] `clip` |

Names keep the 0xCC stack fill after the NUL. Shipped values: points (0, 107) and (0, 59) on
`FishingRod_L`; clips PC001 68..76, PC002 62..71, PC003 40..50 (C01_FL001).

## 2. Use (for X1 / G4)

Every frame: if the trace is on, compares the rod model's current clip name
with the three `clip` names (`_stricmp`; none → no trace); the matching entry's frame window and
the two points go to FLRodTrace::Update. A point's position is vertex `vertex` of the
material group whose id (u16, group) equals `submesh` in the mesh node named `node`
(model space; the caller multiplies by the node matrix).
FLRodTrace keeps up to 50 segments (0x24 bytes each, alpha fading by frame time) and draws them
as a triangle strip with colour `alpha << 24 | `.
