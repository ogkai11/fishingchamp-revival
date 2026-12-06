# MPD screen files (`Models\Menu\*.mpd`)

Implemented by `engine/assets/mpd.*` (phase A5 code part, delivered with U1). The byte-level
specification with all evidence is `SH\reports\A5_mpd_format.md`; the reference decoder is
`SH\tools\mpd_full.py`. This file records what the C++ loader does and how it is checked.

## Format in one screen

- The file is one chunk `u32 tag, u32 size (incl. the 8-byte header), payload`; tag 0x00100000
  (MData), size = file size. Little-endian; strings NUL-terminated cp949.
- Payload = chunks, dispatched like MObject::Load: (1) a registered class tag
  makes a child object, (2) else the class' property reader, (3) else `tag & 0xFFFF0000` as a
  class, (4) else skipped. Raw-payload classes: MResource2DInfo, MColumnText/Image, MDib, MFontDx.
- MData children: `MResourceCollection` (MImage = name + MDib; MResource2DList = frames; MFontDx)
  and one root `MFrame` holding the control tree.
- Control properties: name 0x10, position 0x02000020 (parent-relative), flags 0x02000010,
  ControlID 0x02000040, rect 0x02000030, Line/Fill 0x02000031/32, plus per-class properties
  (button states as child statics Normal/Disable/Push/Over/PushOver, edit text/colours/Limit/font,
  list rows/columns, progress value).
- MDib: 9 i32 header fields, colour key (garbage), palette, pixels bottom-up, stride rounded to
  4 bytes; 32 bpp straight-alpha BGRA (1,523 images) or 24 bpp BGR (9). No compression.

## Loader

- `mpd::parse(bytes, name, doc, error)`: field by field (never memcpy), every property optional,
  raw reads guarded by the remaining size; unknown chunks and unread tails are recorded in
  `doc.unknown` (the shipped files have none) and the consumed byte spans are checked to tile the
  file (`doc.fully_known()`).
- Class table: 26 library classes + 185 game classes generated into `mpd_classes.inc` (tag, name,
  library base, class-info VA, derives-from-FLCFrameCommon).
- `decode_bgra` (rows top-down, 24 bpp → alpha 255), `to_json` (the exact shape of
  `mpd_full.py --json`), `composite` (CPU drawing of a screen with Pillow's integer
  alpha-composite maths, as mpd_full.py does).
- Resource lookup: `find_resource_image` searches only the collection's own MImage objects (a
  control's reference resolves there; list frames such as the digits "0".."9" have their own
  names and are reached through their list). `find_image` (all images, frames included) is the
  composite's lookup, kept identical to the reference decoder.

## Checks

| Test | What |
|---|---|
| `assets.mpd_parity` (`tests/assets/mpd_parity.py`) | all 26 files: JSON trees identical to mpd_full.py, coverage 100 %, 1,532 images pixel-identical |
| `assets.mpd_all_26_decode_fully` | every byte known; 1,532 images, all 32 or 24 bpp |
| `assets.mpd_mapselect_tree` | 45 images; tiles = MRadioButton ids 1..11; Ready, Menu (32); Tournament at (376,367) with M_Tournament_N/O/P; ServerBG 1024x768 decodes |
| `assets.mpd_game_controls_present` | FlCCharacterCreateChoice (CharCreate), FlCInventory + FlCMainPannel (GameInUI), box 0x2089000 (Common); 184 of 185 game classes used (all but FlCLoginList) |
| `assets.mpd_composite_mapselect(.imgdiff)` | `fc_dump mpd MapSelect.mpd --composite` vs `RE\screen_zone_list_full.png` with `tests/masks/mapselect_dynamic.json`: RMSE 0, max diff 0 (PLAN gate 6) |

```bash
D=build/win64/bin/Release/fc_dump.exe
$D mpd MapSelect                                    # coverage, counts (JSON)
$D mpd MapSelect --json "$TEMP/ms.json"             # the tree (mpd_full.py shape)
$D mpd CharCreate --png-dir "$TEMP/cc"              # every embedded image as NNN_<name>.png
$D mpd MapSelect --composite "$TEMP/ms.png" --state TheSanctuary=Push --state BambooForest=Over
```
