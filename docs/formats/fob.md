# FOB and TXT data tables (phase A2, FL_DATA)

Code: `fl_data/` (one file per original loader). Tool: `fc_dump fob <table> [--map N]`,
`fc_dump txt <table>` (JSON on stdout). Tests: `tests/assets/test_fl_data_real.cpp`,
`tests/assets/test_fl_data_text_real.cpp`, `tests/unit/test_fl_data.cpp`,
`tests/assets/fob_parity.py` (vs `SH\tools\fob.py` and `SH\reports\fish_table_decoded.csv`).
Corrections and guesses: `docs/assumptions.md` A-A2-01..A-A2-08.

Status: **PROVEN** on the shipped files: every table parses with the original loader logic,
fob_parity reports 0 differences over 27,044 checks, every acceptance check of PLAN §3 A2 passes.

All tables live in NGR.IGD (archive slot 4) except FIGHTINGDATA.TXT (Interface.IGD).
Text is raw cp949 (mostly ASCII); `fc_dump` converts to UTF-8. Runtime records are parsed field
by field into typed structs; each field comment names its offset in the original struct.

## Loaders ported

| File(s) | Original | Port | Notes |
|---|---|---|---|
| CHARACTER.FOB | header, chars, parts | `load_character_fob` | chunked, string XOR 0xC5, dword XOR 0x07990604 |
| ITEM.FOB | (+ push, lookup) | `load_item_fob` | 1309 x 0x2FC → 0x2A4 runtime |
| FISH.FOB | header, records | `load_fish_fob` | chunked, string XOR 0xA9, dword XOR 0x97032393 |
| EFFECT.FOB | | `load_effect_fob` | disk not copied |
| CORK.FOB | | `load_cork_fob` | `Close` before the 3rd list is a no-op |
| *SHOP.FOB | | `load_shop`, `build_shop_lists` | record +4 = map index (A-A2-01) |
| *CASHSHOP.FOB | | `load_cash_shop` | 750-slot grid, name not loaded (A-A2-04) |
| GAMEINMESSAGE.TXT | (FL_2DUI) | `load_gamein_message` | whole file, strtok "\n" |
| GUIDEMESSAGE.TXT | | `load_guide_message` | whole file, strtok "\n" |
| FISHMENU.TXT | | `load_fish_menu` | 0x124-byte rows |
| TXTDATA.TXT | x9 | `load_txt_data` | 9 comma lists, fixed widths |
| STRINGDATA.TXT | lookup | `load_txt_data` | must be exactly 94 entries |
| FILTERINGMESSAGE.TXT | | `load_filtering_message` | 33 entries (array room: 33) |
| QUESTDATA / REWARDATA / SPEECHDATA | (order) | `load_quest_data` | sub-lists strtok "," + ftol(atof) |
| FIGHTINGDATA.TXT | (FLTensionArrow.cpp) | `load_fighting_data` | 17 floats, 7 scaled by 0.01f |
| SOUNDLOG.TXT | (FLSoundMgr.cpp) | `load_sound_log` | overlapping sscanf writes, see below |
| PARADISE/SOUTHFISH/BLUEDRAGON/FOREST.TXT | | `load_map_sound_list` | map → file switch, `NPCE%02d.wav` |
| (all) | order | `load_game_data` | `LoadLog::lines` = original Log.txt texts |

Not ported in A2 (owners elsewhere): ABUSE.TXT / CHATWORD.TXT (FLWordFilter.cpp, word filter in
fl_main), SANCTUARYLIST.TXT (no loader found yet), FIGHTPTC/COOKER PTC (`docs/formats/ptc.md`, A6).

## Chunked FOBs (CHARACTER, FISH)

`[u16 id][u32 size incl. 6-byte header][body]`. Each loader is a recursive function that reads
one header and switches on the id: a container (3000/5000/7000) reads a `u16 count`, allocates
`count` records and walks its children (only 3100/5100/7700 recurse, others are skipped); a
record chunk walks its leaves (id ranges 3101..310A, 5101..510D + 5110..511E, 7701..7704) and
then advances the record cursor; a leaf reads `u16` (plain), `u32` (XOR dword key) or a string
(`u16 len` + `len` bytes XOR the byte key). Quirks kept: an unknown id at the top returns success
without reading its body; a zero-length string fails the load (Read of 0 bytes returns 0); only
a Read that copies nothing fails, short reads pass. FISH 5102 non-zero rows are counted into
(85 in the shipped file).

## SOUNDLOG overlap

`sscanf("%s : %d,%d,%d,%d,%d,%d,%d,%d,%d")` writes nine 4-byte ints at entry offsets
+0, +4, +6, and a dummy. Later writes overwrite parts of earlier
ones, so the entry keeps: +0 int v1, +4 u16 low(v2), +6 u16 low(v3), +8 u16 high(v3) (forced to
100 when is 100), u16 low(v4), int v5, v6, v7, v8.

## Values pinned by tests

CHARACTER 6 (+2 parts: 90.0 "ppp.bmp", 80.0 "mmm.bmp"); ITEM 1309 (8 + 1309 x 764 = 1,000,084
bytes); FISH 95 (row 0 Snakehead f5106 = 210.0, id 94 8thFishGod category 1); EFFECT 51; CORK
94/14/29; shops 1551/1551/1546/1546/11; cash shops 51/51/116/116; GAMEINMESSAGE 258 entries,
0x3A = "You have been disconnected from the server."; STRINGDATA 94; FIGHTINGDATA = R02 §5.5
(43.96, 0.0004, 0.004, 1.9, 1, 2.0, 0.5, 0.7, 0.9, 0.5, 0.3, 1.2, -1, -3, 0.04, 0.003, 1);
QUESTDATA 12, REWARDATA 17; SOUNDLOG 15 entries, every NPCE wav exists.

ITEM fields proven by their readers in W3 (docs/server_rules.md §5.2): runtime (disk
A2 "kind") is the **level** to wear/buy (disk)
are the ping **buy/sell** prices (shop UI sell UI);
+0x3C (disk) is a bought rod's durability (disk) the
cash flag. Shop record is the buy quantity (ItemBuyReq qty; 1 in
every shipped record).
