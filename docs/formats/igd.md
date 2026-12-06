# IGD archives, the virtual file system, and TGA/BMP images (phase A1)

Code: `engine/assets/igd.*` (archive reader), `igd_stream.*` (per-entry cursor), `vfs.*`
(archives + loose files), `image.*` (TGA/BMP → BGRA8). Tool: `fc_dump igd list|extract|images`,
`fc_dump image`. Tests: `tests/unit/test_igd.cpp`, `tests/unit/test_image.cpp`,
`tests/assets/test_igd_real.cpp`, `tests/assets/igd_parity.py`, `tests/assets/image_parity.py`.

Status: **PROVEN** on all 6 shipped archives (parsed, cross-checked against `SH\tools\igd.py`,
every image decoded and compared with Pillow pixel for pixel).

## 1. File layout

Little endian. No compression, no encryption: entry data is stored raw.

| Offset | Size | Field |
|---|---|---|
| 0x00 | 4 | magic, bytes `AA FF AA FF` |
| 0x04 | 4 | build timestamp (unix seconds) |
| 0x08 | 4 | version, always 1 |
| 0x0C | 4 | entry count N |
| 0x10 | 0x78 | archive name, NUL padded (`NGR.IGD`) |
| 0x88 | 4 | total archive size; equals the file size in all 6 archives |
| 0x8C | N × 0x94 | directory |
| after the directory | | entry data, in directory order |

Directory entry (0x94 bytes): `char name[0x78]` (NUL padded), `u32 timestamp`
`u32 size`, `u32 offset` (absolute), `u32 reserved[4]` (always 0).

Facts from the real files:
- Data starts right after the directory (NGR entry 0 `AQUASHOP.FOB`: offset 4728 = 0x8C + 31 × 0x94, size 1876).
- Entries start on 4-byte boundaries. Effect, Interface, ItemIcon and Misc need little or no
  padding; NGR and Aquarium have 0–3 pad bytes between entries. NGR ends with 1 pad byte and
  Aquarium with 2, so the last entry ends just before the header's total size.
- The directory is not sorted. All 2,322 names are ASCII, upper case, with no folder part.

| Archive (slot) | Entries | File size | Images (.tga/.bmp) | Duplicate names |
|---|---|---|---|---|
| Aquarium (0) | 123 | 11,943,848 | 6 | `AQ_A01E_BASE_01.I3D` (44/45, **different bytes**), `WREFLECT.ITF` (120/121, identical) |
| Effect (1) | 201 | 14,058,008 | 120 | none |
| Interface (2) | 80 | 9,659,804 | 79 | `MMAP01.BMP`…`MMAP10.BMP` (29–48, pairs identical) |
| ItemIcon (3) | 1713 | 19,100,604 | 1713 | `C02_H204`, `C02_L014`, `C04_H203`, `LC02_H204`, `LC04_H203` `.TGA` (pairs identical) |
| NGR (4) | 31 | 1,670,132 | 0 | none |
| Misc (5) | 174 | 3,696,236 | 170 | none |

Every duplicate pair has exactly the same name, including letter case. No archive has two names
that differ only in letter case.

## 2. How the original opens archives

- FLApp walks the name table (6 pointers: Aquarium, Effect, Interface,
  ItemIcon, NGR, Misc), formats `Models\%s.IGD` and calls `CIGDFile::IGDOpen`
  on 6 CIGDFile objects, stride 0x2E4. The first failure is
  logged and aborts startup. Loaders pick an archive by slot through
  (`this + 0x1D50 + slot * 0x2E4`); for example uses slot 3, ItemIcon.
  The rewrite keeps the slots: `fc::assets::ArchiveId`, `Vfs::mount`.
- `IGDOpen` reads the 0x8C header (ReadSummaryHeader), then the directory
  (ReadFileListHeader), and keeps the `FILE*` open. Data is read on demand.
  The original checks neither the magic nor the total size. It fails only when the file is
  missing, the header is short, or the count is < 1. The rewrite also rejects a bad magic, a
  directory past the end of the file, and entries outside the file. No shipped file is affected.
- In memory each entry is a 0x198-byte `tagIGD_METAFILE`. Its first 0x94 bytes are the disk entry,
  so size is and offset. `CIGDFile::Open` seeks to `offset`.
  `Read`, `GetC`, `Seek` and `GetString` clamp
  the cursor to `size`. `fc::assets::IgdStream` ports those four plus `Push` and `Pop`
  over an in-memory copy of the entry. Notable details:
  - `GetC` returns the byte **sign-extended**, so byte 0xFF reads as -1, the same as end of entry.
  - `GetString(buf, n)` is `fgets` limited to the entry: `n` becomes `size - pos + 1` near the end.
    It reads up to and including `\n`, and a trailing `\r\n` becomes `\n`.

## 3. Name lookup: case and duplicates (settled)

**The rule in the code:**
1. `ReadFileListHeader` builds a `std::map<std::string,int>`. For
   each entry, in directory order, it finds or inserts the name lower_bound, insert
   then **stores `index + 1` in the map, overwriting any earlier value**
   (`*(node + 0x1C) ` runs unconditionally). For a repeated name, the **last** directory entry wins.
2. The map compares bytes (the loop inside: unsigned byte
   compare, then length). The key is the name copied as-is (is a plain `memmove`).
   **`CIGDFile::Open` / `FindFile` are case-sensitive.**
   `Open` uses `map[name] - 1` (operator[] semantics). A missing name gives -1 and returns 0.
3. The game makes lookups case-insensitive at the call site. It copies the name and calls
   `_strupr` before `Open` (`ItemBG.tga` table).
   Callers that skip `_strupr` pass upper-case literals, for example with
   `FIGHTINGDATA.TXT`. Every stored name is upper case.

**What the rewrite does** (`IgdArchive::find`, which `Vfs` uses):
- Upper-case the name like MSVCRT `_strupr` in the C locale: only bytes `a`–`z` change, byte by
  byte (`igd_upper`). Then match it byte for byte, with the last duplicate winning. For every name
  the game can look up, this gives the same entry as the original.
- If that misses, compare against the upper-cased stored names (last wins). This only matters
  for archives with lower-case stored names, and none ship.
- `IgdArchive::find_exact` is the raw original rule (case-sensitive), kept for tests and tools.

Checked on the real files (`tests/assets/test_igd_real.cpp`):
- `FIGHTINGDATA.TXT` opens from Interface as `FIGHTINGDATA.TXT`, `fightingdata.txt`,
  `FightingData.txt` and `fIgHtInGdAtA.tXt`. `find_exact("FightingData.txt")` misses, as in the original.
- Aquarium `AQ_A01E_BASE_01.I3D` resolves to entry 45, the second copy, whose bytes differ from
  entry 44. This is the only duplicate where the rule changes the result.

Report R01 §1 called the lookup "assumed case-insensitive (INFERRED)". The code shows that
CIGDFile compares case-sensitively and the callers upper-case the name. The effective behaviour
is the same.

## 4. Virtual file system

`fc::assets::Vfs` (all names UTF-8, converted to cp949 for archive lookups):
- `mount(game_dir)` opens `Models\<name>.IGD` for the 6 slots in the original order and stops at the first failure.
- `read(ArchiveId, name)` / `find(...)` / `open(..., IgdStream&)`: one entry of one archive.
  The original never searches across archives, so neither does the VFS.
- `read_loose("Models/Map/TBase/B0101.tga")`: a file under the game folder. Either slash works,
  and letter case is ignored (NTFS). Absolute paths, drive letters and `..` are rejected.
- `read("<Archive>.IGD/<name>")` or `read("Models/<Archive>.IGD/<name>")` reads from an archive.
  Any other virtual path is a loose file.
- Read-only. Archive handles are opened with `GENERIC_READ` and `FILE_SHARE_READ`.
  Reads are positional (`ReadFile` with an `OVERLAPPED` offset), so one archive can be read from several threads.

## 5. Image decoding

The original decodes with D3DX, statically linked into the exe. For example, calls
`D3DXLoadSurfaceFromFileInMemory(..., Filter = 1 (D3DX_FILTER_NONE), ColorKey = 0xFFFF00FF, ...)`
(push 0FFFF00FFh). The error string is. What ships:

| Where | Kind | Count |
|---|---|---|
| Effect, Interface, ItemIcon, Misc, Aquarium | TGA type 2, 32 bpp, descriptor 0x08 (8 alpha bits, bottom-left origin) | 1899 |
| Effect (9), Aquarium (1) | TGA type 10 (RLE), 32 bpp, descriptor 0x08 | 10 |
| Effect, Interface, ItemIcon, Misc, Aquarium | BMP, 40-byte header, 24 bpp, BI_RGB, bottom-up | 179 |
| loose `Models\Map\TBase\*.tga` | TGA type 2, 32 bpp, descriptor 0x08, 256×128 | 14 |

`decode_image` outputs BGRA8, top row first. It handles everything above. It also handles the
variants the plan requires, which are tested on hand-built files: TGA types 1/2/3/9/10/11 at
8/15/16/24/32 bpp, colour maps of 15/16/24/32 bits, any origin; BMP at 1/4/8 bpp (uncompressed,
RLE8, RLE4), 16 bpp (555 or bit fields), 24 and 32 bpp, top-down and bottom-up, with core, V3,
V4 and V5 headers.

Alpha rules. These are **GUESSES** modelled on D3DX's format choice; no shipped file depends on them:
- TGA: alpha comes from the data only when the descriptor declares attribute bits (`desc & 0x0F`),
  for 16- or 32-bit pixels or colour-map entries. Otherwise alpha is 255.
- BMP: alpha comes only from an explicit alpha mask (BI_BITFIELDS with a V4/V5 header, or
  BI_ALPHABITFIELDS). A 32-bpp BI_RGB pixel gets alpha 255 (X8R8G8B8).
- Channels narrower than 8 bits expand with rounding: `v * 255 / (2^n - 1)`.
- BMP RLE pixels skipped by end-of-line or delta codes take palette index 0.

`apply_color_key(image, 0xFFFF00FF)` reproduces D3DX colour keying: a pixel whose A8R8G8B8 value
equals the key becomes transparent black. Whoever ports a loader (R1/U1 texture code) decides
whether that loader passes a key; does.

Verification: `tests/assets/image_parity.py` decodes all 2,088 archive images with Pillow and
compares the SHA-256 of the BGRA bytes with `fc_dump igd images`. All are identical.

## 6. Commands

```bash
build/win64/bin/Release/fc_dump.exe igd list NGR                 # JSON: header + entries
build/win64/bin/Release/fc_dump.exe igd images Interface         # decode every .tga/.bmp (exit 1 on a failure)
build/win64/bin/Release/fc_dump.exe igd extract Interface FIGHTINGDATA.TXT "$TEMP/fd.txt"
build/win64/bin/Release/fc_dump.exe image Interface.IGD/MMAP01.BMP --png "$TEMP/mmap01.png"
python -I tests/assets/igd_parity.py      # vs SH/tools/igd.py, all 6 archives
python -I tests/assets/image_parity.py    # vs Pillow, all archive images
```

Write extracted files and PNGs outside the repository. Game content is never committed.
