# Assumptions and corrections

Every rule or value the rewrite had to guess, and every place where the code evidence disagrees
with a report, gets one entry here. Code that depends on an entry cites it (`// ASSUMPTION A-...`).
Parallel phases number their entries per phase (`A-W1-01`, ...) so their branches merge cleanly.

## W1: message codec and in-process links

### Catalog corrections (report 03 `messages.json`)

`data/protocol/messages.json` stays an unedited snapshot of `SH\reports\messages.json`
(the drift test compares the two as JSON). Corrections live in `data/protocol/layout_overrides.json`; each
entry cites the original Deserialize/Serialize.

The catalog writes every message as one flat field list. That is exact for 205 messages. For
the other 20 it is not enough:

| Opcode | Message | What the catalog says | What the code does (evidence) |
|---|---|---|---|
| 0x0167 | AquaStatusReply | `u8, u64 (slot 0x10), f32` | **Error.** `u8 status`; when status == 1 the reader calls Deserialize of an embedded FishListNotify object at +8 (so `u32 count` + 44-byte records), then `f32 `. The "slot 0x10" is the embedded object's, not a stream slot. deser, ser, create |
| 0x01FB | OfferItemNotify | 15 fields in a row | **Error.** Three exclusive branches: `u8 +4, u8 +5`; if +5 != 0: `u8 +8, i32 `; else if +4 == 0: 9 item fields then `u8 +6`; else `u8 +6`. A reader of the flat list desyncs. deser, ser |
| 0x0171 | AquaRankingListReply | three lists, no counts | **Gap.** Three fixed-count loops (5, 5, 12 records of 0x38 bytes), no count on the wire, then `i8 `. deser, ser |
| 0x026F / 0x0270 | AhnHSMakeReq / AhnHSMakeRep | `i16, raw_bytes` | `u16 length` + bytes; the reader takes the bytes only when length < 200 (`if (< 200)`). |
| 0x00DA | FightingFinishReply | 17 fields | Everything after `u8 status` only when status == 1; the 9-field item block only when `u8 ` != 0 (else the reader zeroes). |
| 0x013A, 0x014A, 0x014B, 0x01C4, 0x01FA, 0x01FD, 0x01FF, 0x022F, 0x023B, 0x0253 | ItemUseReply, ItemDivideReply, ItemRecoveryNotify, EventRegistReply, OfferItemReply, AgreementNotify, ConfirmNotify, StartCookingReply, AddFriendNotify, CashItemBuyReply | flat list | Everything after `u8 status` only when status == 1 (a failure reply is 1 byte). Functions in `layout_overrides.json` |
| 0x0259 | CashItemBuyGameClientReply | `u8, u8, i32` | `i32` only when the second byte (+5) == 1. |
| 0x0277 | LuckyBoxUsedFinishReply | flat list | Rest only when status **!= 0** (not == 1). |
| 0x01F9 | OfferItemReq | 7 fields | if +5 == 0: `i32 +8, u8, u8 `; else `u8 +8, i32 `. |
| 0x022B | CollectBaitFinishReply | 12 fields | Tail (`u8` flag + six 8-byte values) only when; see A-W1-05 |

Smaller report/catalog notes (no layout change):

- `off` values in the catalog are not reliable object offsets (several are shifted by one field,
  RemoveItemListNotify's record has `off 0x8`, AquaFeedReply lists twice). They appear only
  in comments of the generated code.
- StrikeFishReply: report 03 §7 says `u16 gauge_a` and `5 x u16`. The reader uses the
  int16 slot for gauge_a and p0..p3 and the uint16 slot for p4. Same widths, so
  the 25 bytes are right; our types follow the slots.
- ServerListNotify: the record names say `u16 a..d`, the reader uses the int16 slot.
- FishListNotify "record is 0x30 bytes" (report 03 §3, PLAN W1) is the in-memory record
  (`operator new(0x30)`, fields up to). On the wire the 14 fields take 0x2C
  (44) bytes; there is no padding on the wire. The test checks both numbers.
- The send limiter: report 03 says "same index twice within 4000 ms is dropped". Exact rule
  a slot that is pending (sent, not yet reset by its reply) drops sends while
  `now - last <= 4000` (unsigned 32-bit); exactly 4000 ms is still dropped. The dropped send does
  not move the window. The limiter has 12 slots (ctor); the slot of each sender is in
  `data/protocol/senders.json` and the comment in `fl_network/send_message.h`.

### Decisions

- **A-W1-01 Overrides, not edits.** Corrections are kept in `layout_overrides.json`, never in the
  snapshot, so report 03 updates still show up as drift. The generator refuses an override whose
  flattened types differ from the catalog unless the entry says `"flat_matches_catalog": false`.
- **A-W1-02 Registration order.** We register the 148 client messages in opcode order. The
  original order has no effect on behaviour: the tables are indexed by opcode.
- **A-W1-03 Short strings up to 0xFF bytes.** The original writer refuses > 0x100 bytes;
  for exactly 0x100 it writes the length byte 0x00 and then 256 bytes, which corrupts the stream.
  We refuse 0x100 too. Encoding fails and the message is not sent.
- **A-W1-04 Bounded decoding.** The original Deserialize reads straight from the socket buffer
  and never compares what it read with `body_len`; a wrong body desyncs the connection. We decode
  each message from exactly `body_len` bytes and always continue at the next frame. A body that
  decodes with bytes left over is still dispatched (logged); one that runs short is dropped
  (logged). Our world service sends exact bodies, so the original client would accept them too.
- **A-W1-05 CollectBaitFinishReply tail.** The reader tests before reading it, on an
  object fresh from `operator new` (Create, no initialisation), so whether the original
  reads the tail depends on heap garbage. We read the tail only when bytes remain after the 11-byte
  head. The world service should never send the tail (the original client would normally not read
  it and then desync).
- **A-W1-06 Limiter reset with a bad slot.** The CharNameCheckReply
  CharChangeNameReply handlers call the reset with their opcode (0x26A, 0x26C)
  instead of slot 7 / 8: the original writes outside its 12-entry arrays. We ignore resets outside
  0..11, so those two slots simply reopen after 4000 ms.
- **A-W1-07 Send functions take filled messages.** `send_<message>(NetClient&, const Msg&)` is
  generated for each of the 81 original Send* functions (plus hand-written `send_logout_req`
  `send_game_unlimited`), fixing the connection and the limiter slot. How each
  original function fills the fields from game globals is ported by the phase that uses it.
- **A-W1-08 Field names.** Names come from the catalog's `field_names` when their count matches the
  fields; otherwise (108 messages have none) fields are `f0, f1, ...` in wire order. Override
  entries use names from the code (`at_0c` = original object when the meaning is open).
- **A-W1-09 Packet censor not ported.** The receive loop tests bit 1 of a third per-opcode table at
  drops the packet when set. The constructor zeroes
  that table and no other code addresses it, so it never fires.
- **A-W1-10 Network log.** The original's network logger writes through its own logger
  object, not the LeCommon Log.txt logger; where it ends up was not traced. We send its
  error/info lines to Log.txt with a `[net] ` prefix and drop the debug lines (handler
  registration, per-packet names); `fc::net::set_net_log_sink` redirects them.

## A4: FLM maps and LoadMap

### A-flm-1: height-mesh candidates are tested in object order (phase A4)

The original walk-height query (LeHMap) only tests the objects listed in the quadtree leaf
under the point (at most 10), and those lists are filled at runtime from the models'
bounds. `fc::assets::height_mesh_height` tests every height mesh in object order instead.
The leaf lists are built in object order, so the results differ only when two outlines overlap
across leaves, or when a leaf holds more than 10 objects and the mesh object is not among the first
10. Replace by porting the runtime quadtree insertion once A3 provides model bounds.

### A-flm-2: walk-step rule from the move code (phase A4)

`fl_main::walk_sample` reads the avatar move step from the only
: a height mesh wins; otherwise a tile outside the grid, attribute 1, or an
attribute that is a multiple of 100 in the 400 range (400) stops the step, and attribute/100 == 4
sets the cooking-area flag. G3 should confirm when it ports FLMyAvatar.

### A-map-1: Map Select slot = map index (phase A4b research, recorded in A4)

The client loads ChannelList row 0's `map_index`, which the server chose. The world service sets
`map_index = slot`. It is the only pairing where the tile names match the file names and the dd31
editor ids (`docs/formats/flm.md` §6).

### A-flm-3: LoadMap error log line format (phase A4)

The original logs `LeCLogger::PrintErrTag` ("<source>(<line>): ERROR: ") and then `Print(message)`
as two. We write both on one line. Cosmetic.

## A3: I3D models

- **A-A3-01 (correction, plan §3 A3).** "F000100 has 18 nodes, 373 vertices and 674 triangles"
  describes the skinned body mesh of `Fishes\F000100_H.i3d` (node 0). The whole file has two more
  static eye meshes (20 + 20 vertices / triangles): 413 vertices, 714 triangles. The tests check
  both. (`Fishes\AquaFishes\F000100_A.i3d` is a different model: 20 nodes, 413/714 in one mesh.)
- **A-A3-02 (settled, was "probably 30" in report 01 §3).** Animation runs at 30 frames per
  second: callers multiply elapsed seconds by the constant 30.0
  Evidence in `docs/formats/i3d.md` §5.
- **A-A3-03 (correction, report 01 §3 "Open").** Node transforms do not compose through the
  parent chain: bind poses and keys are model space; skin matrix = inverse(bind) × animated
  Report 01 §3 also says "key counts = end-start+1"; that holds for 473 of 757 clips.
- **A-A3-04 (settled).** Material flag -sided (cull none); texture1 non-empty = alpha
  blending on, its texture is never bound. Report 01 listed both as open.
- **A-A3-05 (choice).** The loader rejects malformed or truncated files with an error where the
  original would read past the end or crash; on every shipped file the result is identical
  (parity test). Chunks the original skips are skipped too and recorded in `Model::notes`
  (none in shipped files).
- **A-A3-06 (choice).** Matrix inverse and slerp compute in double where the original used x87
  80-bit; results are stored as float like the original. Differences are below float rounding.

## A2: FOB and TXT data tables

### A-A2-01: Shop record +4 is the map index, not a "shop level"
R01 §2.5 called `<ZONE>SHOP.FOB` record +4 the shop level. FLShop keeps a record only
when its low byte equals, the first field of the current channel row; MainGame init
passes that same value to LoadMap, so it is the map index (0..10). The
15x15 counts table is `[map index][category]`; its rows 0..10 match the per-map record counts of
the shipped files exactly. **Proven** by code and data (test `assets.fob.shops`).

### A-A2-02: 280 shop records per zone carry map index 20 and are never loaded
EORI/SOMI/KINYO/SENA SHOP.FOB each hold 280 records with +4 = 20. No channel has map index 20
and the counts table has only 15 rows, so the original never loads them. The port keeps them in
`ShopFile::records` (tools, parity) but `build_shop_lists` drops them like the original.
**Open:** what map 20 was meant for (perhaps a removed map or the ServerList id 20 of the
tournament slot, R03 §6.9).

### A-A2-03: ITEM `code` (disk) is the 3 key bytes as one integer
R01 §2.4 said the second key form "equals the first only for 33 records". Read as a
little-endian u32 it equals `(k0 << 16) | (k1 << 8) | k2` for all 1309 rows, and the shop files'
field holds the same value for all 6205 shop records. The client looks items up by this
value. **Proven** by data (tests `assets.fob.item`, `assets.fob.shops`).

### A-A2-04: Cash-shop slots never receive the item name
FLCashShop copies the C string starting at record
In every shipped record is the byte 0x14 followed by NUL; the visible name sits
is not loaded. The port keeps both (`text25` = what the original has,
`disk_name28` for tools). The cash-shop UI must get its names elsewhere (ITEM.FOB by key) [I].

### A-A2-05: Loader hardening on x64 (behaviour differs only on corrupt files)
The original loaders write records without bounds checks. The port refuses instead of
overflowing: a CHARACTER/FISH record cursor past the declared count, a chunk smaller than its
6-byte header (the original would loop forever), a SOUNDLOG count above its 19-entry block, shop
records whose category/slot fall outside their list (counted in `ShopLists::dropped`), cash-shop
records with a slot index >= 750 (`out_of_grid`). `atoi`/`atof` on a missing strtok token is 0
(an access violation in the original). None of these cases occurs in the shipped files (tests).

### A-A2-06: Text fields keep their original line ends
Fields taken from the last strtok token of a GetString line keep the `\n` (REWARDATA text,
SPEECHDATA speech, FISHMENU prey, ITEM descriptions); GAMEINMESSAGE/GUIDEMESSAGE entries keep the
`\r` of their CRLF (split on LF only). The data structs keep the bytes exactly as the original;
`MessageTable::text`, `strip_cr` and `strip_lf` give display forms. Whether the original UI
prints the `\r`/`\n` is decided by the UI port (U1) [I].

### A-A2-07: Meanings of FOB fields are placeholders until proven
FISH fields keep their chunk names (`f5105`...); ITEM fields keep their disk offsets (`v4c`...).
Aliases cite their source and confidence: `length_scale = f5106`, `ping_factor_a/b = f5105/f5107`
(R03 §6.4, the ping display formula is proven, the server credit is inferred),
`category = f5103` (R03 §6.8 [I]), `buy_price = v70`, `sell_price = v74`, `stack_size = w60`
(R01 §2.4 data patterns [I]; 7 of 38 bait rows do not stack to 100). CORK.FOB, EFFECT u16s,
CHARACTER parts (7000 chunk) and the SOUNDLOG columns have no proven meaning.

### A-A2-08: Missing assets referenced by the tables
Fish id 39 "Santa Carp" names `F005900_H.i3d`, absent from Models\Fishes. Characters 5 and 6
(C05, C06) have no Models\Character folder (slots 1..4 are the playable ones, R03 §6.8). Nine
ITEM icons `L*.tga` are missing from ItemIcon.IGD (7 names: LC03_H193 and LC03_H111 on 2 rows each, LC04_H191,
LC03_C101, LC03_G101, LC01_L102, LC02_L102; 9 of 1282 = 0.7%); "B" and "no.tga" are icon
placeholders for aquarium items, feed and a movie ticket. Consumers must tolerate these.

## R2: model rendering, skinning, animation, avatar assembly

- **A-R2-01 (choice).** Skinning runs on the CPU like the original, not on the GPU as
  PLAN §3 R2 suggested: it reproduces the original exactly (first zero weight ends the blend,
  normals stay in the bind pose, stale/zero matrices of untracked nodes, bones outside the
  palette ignored) and keeps the R1 uber-shader unchanged. Characters have ~1,000 vertices.
- **A-R2-02 (guess).** The scene material is white (diffuse = ambient = 1). The D3D application
  object's material (set every frame) was not traced to its values. The
  character-select lights and ambient are ported (see `docs/avatars.md` §5).
- **A-R2-03 (approximation).** D3DX_DEFAULT texture size rounds up to a power of two with the
  D3DX triangle filter; we resample bilinearly. Only 3 shipped model textures are affected
  (C03_C203.bmp, PLobpost_02.bmp, Ton_placard_01.bmp).
- **A-R2-04 (choice).** The group draw always sets CULLMODE; the original skips the call when
  its cache already holds the value, which only differs if other code changed
  CULLMODE behind the cache's back.
- **A-R2-05 (correction of docs/formats/i3d.md §2 + D3DX semantics).** The texture manager's
  sticky "KC_" colour-key flag IS set by model loads (looks the key up before creating
  the texture, and the miss on a "KC_" key sets). From the first "KC_" texture on
  (`KC_c02_c000.bmp`, C02's body, loaded at character select) every new texture is colour keyed
  and drawn with alpha blend + alpha test 0xB0. The key is 0x00FF00FF (alpha 0); we assume D3DX
  compares it in the source format, so alpha-less BMP magenta matches (Wine's d3dx9 does this).
  Visible effects: C02's coat frills are cut out (no magenta), and semi-transparent texels of
  later textures (sunglasses lenses) fail the alpha test. To be checked against the original
  client (phase O1).
- **A-R2-06 (guess).** The original's Le3D model object has a flag that forces one WORLD
  matrix for the whole model; no writer was traced, we treat it as 0.
- **A-R2-07 (resolved).** R2 first read CHARACTER/ITEM with a minimal local reader; after A2
  landed on main the avatar code uses `fl_data` (`data::ItemManager`) and the reader was removed.
- **A-R2-08 (choice).** The viewer and the R2 tests frame the camera on the model's bounding
  sphere (fixed direction, FOV π/4); the game's own cameras come with G2/G3. The fish acceptance
  "fixed camera" is this rule (one fish is 0.1 units long, the others about 1.0).

## W2: world service, session and characters

Values live in `data/world_rules.json` (embedded; `--rules FILE` replaces it). The session order
and the rules are described in `docs/server_rules.md`.

### A-W2-01: MyCharListNotify must come before ChannelListReply (corrects R03 §5 and PLAN W2)
R03 §5 lists the GSLogin answers as `0B, 3D, 3F, 33`. The MyCharListNotify handler
starts by fetching the character-select screen object (valid only while the app state is 2) and
writes a field of it with no null check. After
ChannelListReply asked for state 4, the app state is 4, so the original would write to
address 0x120 and crash. The world therefore answers GSLoginReq with `0B, 33 (+78, 12D per
character, 3F, 3D`: the character list arrives in state 2 and the channel list moves the client
to state 4 last. (The old stub sent `07, 3D, 3F, 33`; its malformed 3D/3F desynced the stream, so
its 33 was probably never parsed, R03 §5.) The client port logs instead of crashing when the
order is wrong.

### A-W2-02: UpdateGoldNotify is part of the world-entry pushes
CharCreateNotify carries no gold, and the player-info copy
only has what MyCharListNotify gave. A character created in this session would show 0 ping
until the first UpdateGoldNotify, so the world sends one after the other entry pushes. Its
"+N ping" chat line depends on byte, which is not on the wire (stale heap, R03 §4); the
port never prints it.

### A-W2-03: Login always succeeds
LoginReq fields are ignored (the offline client has no login form; its login globals are empty).
LoginReply = `{1, gs_key 20070601, 0}`. GSLoginReq must echo that key, else GSLoginReply 0
("GSLogin Reply FAILED!") and nothing else is sent. The second LoginReply number
(stored) has no reader we found; 0.

### A-W2-04: One in-process "map server" per Map Select slot
ServerListNotify carries one record per enabled map: id 10..20, the map
name, host `127.0.0.1` and port `4100 + slot`. The client's slot click connects the game
socket to that host/port (mode 0); `WorldService::connect_game` finds the slot by the
port. The four u16 per record have no reader we found; 0. ServerList's trailing u32
is the server time (`localtime(msg+8)` starts the game clock).

### A-W2-05: Spawn points
Every shipped map has an empty start range (A4b), so the spawn point is a world rule. Values: the
land side of chair 0 (the chair's look vector points at the water), 2..5 units from the chair,
on a tile with terrain height >= 0 and not blocked (attribute 1) and no water flag, found with the
ported `terrain_height`. Aquafarm (5) and Tournament (10): the nearest walkable tile
to chair 0 (19.3 and 9.5 units away). `world.spawn_points_on_land` (label assets) re-checks all 11
against the real maps. The client adds the terrain height itself.

### A-W2-06: Map level gates from the tile art
The Map Select tile images print "Level 30 +" (Whirling, Dragon Island, Zuma Isles), "Level 50 +"
(Aquafarm), "Level 100 +" (Bamboo Forest) (A4b §6, `RE\screen_zone_list_full.png`). The world
refuses ZoneJoinReq below that level with ZoneJoinReply 5 ("Invalid level", text 0x4E
handles 5 and 6 alike). `enforce_map_min_level: false` turns it off. No client-side gate exists.

### A-W2-07: Channels and zones
Each map server lists one channel: `{channel_id = map*100+1, map_index = map, name, 1, 100, 0}`
(R03 §6.9 suggestion; the three numbers are shown by the channel UI [I]). Row 0 must
carry the slot's map: MainGame init loads ` [*13]` and is only
ever 0 (A4b §6). ZoneListReply lists `{id = map index, name, 0}` for every map; the ZoneJoinReq
zone id (set by the zone UI) is accepted as is. Names come from TXTDATA `;MapName[slot]`
(what prints for a slot) when the tables are loaded, else from the rules.

### A-W2-08: Character names and creation statuses
2..12 bytes; ASCII letters/digits or cp949 double-byte characters (bytes >= 0x80). The name field
of the slot struct is, so 34 bytes is the hard limit. Names are unique per account,
compared like `_stricmp` (finds names that way). Statuses: 0 invalid name or
avatar (text 6), 2 the avatar slot already has a character (text 0x51 "Character already
exists"), 5 name in use (text 7). A slot = an avatar (CharCreateReq first byte, R03 §7), so an
account has at most one character per avatar 1..4 (CHARACTER.FOB ids 5 and 6 have no models).

### A-W2-09: Starting character
Level 1, grade 1, exp 0, 1000 ping, strength 10, luck 10, focus power 100, focus rate 10,
equipment capacity 100, HP 100/100. No evidence for any of them (item tips GAMEIN 0xE8..0xF9 give
the item boosts: +5 strength, +10 luck, +100 focus power, +15 focus rate; heals 10..300 HP).
The starter kit (rod, bait ...) belongs to W3.

### A-W2-10: Inventory sizes
InvenSizeNotify `{24, 24, 20, 10, 24, 0}`. Handler by byte: +4 container 1, +5
container 2, +6 keep-net size (after the 50 keep-net slots), +7 aquarium-fish bag
(clamped to 50), +8 container 4, +9 (no reader traced). The generated field
names (`bag3`, `fishbag`, `aquabag`, `f5`) come from the catalog and do not match these targets;
code maps them by offset.

### A-W2-11: Time and weather
The server clock is the local wall clock: ServerListNotify's time_t and GameTimeNotify's
hour/minute at world entry (in-game time = real time; the speed of the original is unknown).
`time.mode: fixed` pins hour:minute for deterministic runs. WeatherNotify at entry: kind 1
(client type 7), value 0 (meaning not traced; G6).

### A-W2-12: ItemListNotify containers 6 and 7 use the record's slot
For containers 6 (quick slots) and 7 (cash bag) the handler copies
the item one dword lower on the stack than for containers 1/2/4, so the callee's slot argument
is a stale stack word. The port uses the record's slot byte.

### A-W2-13: UpdateAbilityNotify for every character on the select screen [I]
Outside state 7, writes the stats and HP into the character slot
slot*, which only makes sense for the select screen. The world sends
one per character after MyCharListNotify and after CharCreateNotify.

### A-W2-14: One ItemListNotify for all containers
The record carries its container, so the world sends one ItemListNotify for containers
1/2/4/5/6/7 at world entry, and one per character (container 5) on the select screen. All are
empty until W3 adds items.

### A-W2-15: Headless front end
The front screens are G2. Until then the procs run only their non-visual logic: GameStartProc's
intro timer (2.7 + 1.7 + 1.7 s, then and state 2), ServerChoiceProc's
30 s wait message, and the scenario command `front slot|create|select` performs what
the screens do: the Map Select click (after the control-id lookup), CharCreateReq
(limiter slot 1), CharSelectReq after setting the selection index.

### A-W2-16: Save file
`<profile-dir>\profile.json` with `--profile-dir`/`FC_PROFILE_DIR`, else
`%LOCALAPPDATA%\FishingChampRewrite\save\profile.json`. UTF-8 JSON (names converted from cp949).
Written after create, delete, select and zone join; atomic (temp file, flush, MoveFileExW
REPLACE_EXISTING | WRITE_THROUGH). A file that exists but cannot be read is reported and never
overwritten; the session then runs without saving.

### A-W2-17: Refusals the client cannot display
ZoneJoinReq for a channel of another map server, or before a character is selected, gets
ZoneJoinReply 0 (ignores it). CharSelectReq for an unknown name gets CharSelectReply 0
(box text 2 + "Character Select Reply FAILED!").

## W3: inventory, equipment, shop, selling, durability

### A-W3-00: Equipment slot meanings (settled from code; corrects R02 §5.3)
R02 §5.3 said equipment slot 8 holds the bait count. The code says otherwise: TryCast
copies equipment slot 8 (player info + 8 * 0x78) and refuses the cast when the copy's
(durability) is below 1, with GAMEIN 0xFB "You must repair your fishing pole!" - slot 8 is
the rod. Slots 10/11/12 must be non-empty or the chat line is /F0/F4; the
GAMEINMESSAGE pointer array starts, so those are GAMEIN 0x16 bait,
0x17 float, 0x18 hook. The full table is in docs/server_rules.md §5.1. **Proven.**

### A-W3-01: Starter kit
A new character wears, in its equipment, the cheapest level-1 tackle of the shops: Basic Rod
`08 0S 01` of its own avatar S (30 ping, level 1, durability ITEM), 20 Earthworms
`0a0003` (sold on map 0 by all four avatar shops), Honeybee float `0b0001` and Bronze hook
`0c0001` (level 1, 10 ping each), plus the starting 1000 ping (A-W2-09). Worn, not bagged, so
the first cast passes the client's checks without a trip to the inventory. A W2 save
without items gets the kit when it is loaded. The kit is sent with CharCreateNotify as an
ItemListNotify (container 5) so CharSelectReply copies it into the player info.

### A-W3-02: What the NPC shop sells, and the order of the buy checks
Stock = the records of the avatar's shop file (slot 1..4 -> EORI/SOMI/KINYO/SENA)
whose +4 is the current map index (A-A2-01); anything else is status 2 (BAD_ITEMID).
Then: avatar byte of the key not 0 and not the buyer's avatar -> 4 (NOT_AVATAR); a cash item
(ITEM) -> 0 (cash shop is L5); qty 0, qty > 250 or qty != 1 for a non-stackable item
-> 0; ITEM (level) above the character level -> 6; gold < buy price x qty -> 3; no room ->
5; else 1 + UpdateGoldNotify. The level gate uses the same byte the client checks before wearing
which A2 had named "kind". Price = ITEM x qty, as the shop UI shows

### A-W3-03: ItemMoveReq is a swap of two places
The client sends both orders for the same action ((5, slot, 7, 0), (7, 0, 6,
slot)), and ItemMoveReply carries both records, so the server swaps the contents
of the two places. Each item must fit where it lands: equipment = category equals the slot,
level and avatar ok (rules); quick slots = consumables (home bag 7) whose ITEM is
not 0x11/0x12; bags 1/2/4 = the item's home bag (A-W3-04); the cash bag 7 takes
anything (gift box). A refused move is status 0 (the client logs three error lines; it shows no
text because its own UI checks the same rules first). Keep-net/aquarium moves are refused (L1).
Always answered: the reply frees the send-limiter slot 0.

### A-W3-04: Which bag an item lives in
GameInUI.mpd has three bag windows ("inven cloth back", "inven equip back", "inven somo back")
and the container-2 window refuses to move a rod while fishing (GAMEIN 0x19). Chosen:
categories 1-7 (hair, clothes, glasses, bags) -> container 1; 8-13 (rod, net, bait, float,
hook, light) -> 2; 17 and 20+ (food, cash items) -> 7; everything else (aquarium 14, fish food
16) -> 4. [I]

### A-W3-05: Stacks
Items with ITEM > 1 (the baits: 100) stack: a purchase is added to the first record of the
same key with room, up to 250 units per record (the client's quantity box accepts 1..250 and the
count is a u8); the reply carries the whole stack's count. ITEM's "100" is not used as the cap.

### A-W3-06: Selling
ItemSellReq sells the WHOLE record (the client clears the slot on status 1) at
ITEM per unit. Worn or quick-slot items, cash items and items whose sell price
is 0 -> status 4 (GAMEIN 0x13). A wrong uid or empty slot -> 0. A keep-net fish (container 3)
sells for its stored value. The 20-items-per-sale limit (GAMEIN 0x12) is the client's.

### A-W3-07: Fish value and SellAllFish (corrects R03 §6.4)
prints "%s %.2fcm%s You earned %d %s" with STRINGDATA 0x3A " is added to net." and
0x3E "experience points": `trunc(length_cm * 0.1f)` (+20% with)
is the catch's EXP, not ping, and a catch pays no gold (coordinator note from W4). The ping a
fish is worth is the "value" stored with it (FightingFinishReply / FishListNotify),
chosen by the catch rule (W4 uses the same number by default). SellAllFish pays the SUM OF THE
STORED VALUES and empties the keep-net; nothing is recomputed. `world::fish_catch_exp` is the
port of the formula (double arithmetic = x87 at 53-bit precision, float constants
_ftol truncation).

### A-W3-08: Rod wear and the server's cast check
Durability falls by 1 per catch (`rod_wear_per_catch`, called by W4) and never below 0; each
change is a ChangeDurabilityNotify {5, 8, d} (writes the EQUIPMENT slot's durability
whatever the container byte; at 0 it shows box 0xFB). The server refuses a cast (ThrowCorkReply 0,
which ignores) with the client's own checks: slots 10/11/12 filled and bait count >= 1,
a rod, durability >= 1, keep-net not full (GAMEIN 0x1E). Until W4 lands, the world answers
ThrowCorkReq with these checks only (status 1 = accepted, no bite).

### A-W3-09: The four item stats on the wire (corrects the W2 port)
The item records keep the four wire u16 and every handler
builds the client record into dwords
[7], [8], [9], [10]; the setters fill the same dwords from ITEM getters
(v4c), (v54), (v50), (v58). So the wire order is ITEM
v4c, v50, v54, v58, and the world sends exactly that. The W2 port had [8]/[9] swapped
(fl_network/handlers/player_items.cpp `item_from_wire` fixes it).

### A-W3-10: Generated names of ItemBuyReply and RemoveItemListNotify are wrong
messages.json names ItemBuyReply's fields (status, new_item_uid, item_key, qty, container, slot)
in wire order, but the handler reads them as status, container, slot
serial, item key, count. RemoveItemListNotify's i32 "char_slot" is an
object id (compares it with). The snapshot is not edited (W1 drift rule); the
world and the handlers use the correct meanings with comments.

## U1: UI toolkit on the MPD screens

Details and evidence: `docs/ui.md` §3.

- **A-U1-01 Radio state from the file.** The checked flag 0x10000 stored on the Sanctuary tile does
  not show at load: `RE\character_select.png` and `RE\step4_fresh.png` draw it Normal. Check
  buttons start unchecked.
- **A-U1-02 Modal message boxes.** While box 0x2089000/0x2089100 is up only the common page gets
  mouse input (panel sub-object /(0) around the box).
- **A-U1-03 Missing button state children** fall back PushOver -> Push -> Normal, Over -> Normal.
- **A-U1-04 Radio groups.** A checked radio unchecks the radios with the same parent.
- **A-U1-05 Progress bar range** defaults to 100.
- **A-U1-06 List columns.** MColumnInfo field 2 read as DT_ flags (1 centre, 2 right, 4 vcentre).
- **A-U1-07 Caret.** 1 px wide, line height tall, no blink.
- **A-U1-08 Two-button box.** OK (2) and Cancel (3) both close FlCErrMsgBoxTwo_Common.
- **A-U1-09 Escape on Map Select** reacts on the key-down (the original: WM_KEYUP).
- **A-U1-10 No mouse cursor sprite** until FLMouse (G3).
- **Report correction.** R02 §4 says code finds controls by name strings; the code finds panels
  by class tag and children by ControlID (A5 report §2). R02 lists
  FLCommonControl: that is the release entry of a manager; the common
  manager's Init is and its message handler.


## HUD: in-game HUD panels (state 7)
Details and evidence: `docs/hud.md`.

- **A-HUD-01 Chat echo.** The offline world answers a ChatReq with a ChatNotify to the sender
  (object id, character name, the text and the type as sent; `world/chat.cpp`). The original
  server relayed the line to the zone; the client prints its own line only from that ChatNotify
  (stores nothing for types != 100, prints "%s : %s").
- **A-HUD-02 Input mode 4.** run the hotkeys and the Tab/Escape cases only
  while FLApp. Its writers were not traced; state 7 is taken as mode 4.
- **A-HUD-03 Exp is a percentage.** FlCGameInMyChaInfo compares ftol(player-info)
  with 100, splits it into three digits and feeds a bar of range 100, so the field holds 0..100.
  W2 documents MyCharList rec b as "0..1 inside the current level" (`world/profile.h`): the client
  code wins; the world should send percent (W4/G6w). The original client confirms it: with O1's
  world it shows "078%" and a bar 78 % full (`RE\oracle\oracle_sanctuary_seated_night.png`).
- **A-HUD-04 WM_KEYUP keys.** The in-game manager reacts to WM_KEYUP of Enter, Tab and Escape
  The app delivers key-downs only, so they run on the key-down / WM_CHAR (like A-U1-09).
  Enter is handled after the focused edit box saw the same WM_CHAR, the original order.
- **A-HUD-05 CP_ACP.** The word filters convert with MultiByteToWideChar(CP_ACP); the Korean client
  ran with CP 949, so cp949 is used.
- **A-HUD-06 Chat colour default.** leaves the caller's colour for a type that has no colour
  in the current tab; that colour was not traced: white.
- **A-HUD-07 Popup page.** FLCommonControl's popups (HELP, HOTKEY, LEVEL_GRADE_INFO, FishingOn_Help,
  CashItem_Expired, GameInUIPopUp) live in page slot 1 in the original, which the shop
  page and CharCreate also use. Here the popup page is held by the common manager itself, drawn
  below common.mpd (message boxes stay on top).
- **A-HUD-08 Minimap marker.** FLMiniMap turns the 16x16 marker by the avatar heading
  through a Y rotation; the heading source is G3's. Until G3 the marker is
  unrotated on the ZoneJoinReply spawn point. Placement per map (offsets, sizes) is the ported table.
- **A-HUD-09 Quick-slot cooldown.** The cooldown overlay of consumables (ITEM)
  is drawn as a grey-tinted icon; the original's partial redraw was not ported.
- **A-HUD-10 Server notices.** ChatNotify type 3 goes to the system log and the notice panel at once;
  the 30 s notice timer are not ported.
- **A-HUD-11 Slash commands.** "/name text" whispers need other
  players: offline the line "Unable to find user." (GAMEIN 0xCE) is printed.
- **A-HUD-12 CR/LF in single-line edit boxes** keep their GDI advance for the alignment and draw
  nothing. Evidence: the original client's centred player-box texts that end with "\n" sit 5 px
  left of ours without the LF (O1 capture `RE\oracle\oracle_sanctuary_enter.png`); with the fix
  the text pixels are identical (ctest `scenario.hud_basic.oracle`). Changes U1's `EditBox::layout`
  and `GdiFont::width/draw` (U1 screens re-checked: unchanged).
- **A-HUD-13 Chat type 1.** refuses type 1 unless (club membership [I])
  say otherwise and prints GAMEIN 0x3F; offline it is always refused.
- **A-HUD-14 Avatar answers** (busy, seated, minimap blocked
  position/heading) default to "standing, idle, at the spawn point" until G3 sets `HudAvatarHooks`.
- **A-HUD-15 Item use.** F1/F2 / quick-slot right click reach (`GameInContext::use_item`);
  its per-category checks and ItemUseReq are G6's, so nothing is sent yet (logged).
- **A-HUD-16 System menu targets.** MAP-SELECT, AQUARIUM, CHARACTER-SELECT
  are ported since FIX2 (`fl_2dui/panels/system_menu.*`); OPTION opens L9's options page
  (A-FIX2-03); CHARACTER INFO opens L11's window (`docs/hud.md` §6); TOURNAMENT and the
  fishing-pole options still call `HudAction` hooks that nothing implements (A-FIX2-09). GAME EXIT is ported (box 0x2089100 text 0x37, OK ->
  LogoutReq, disconnect, state 8).
## G2: front screens (intro, Map Select, character create/select)

Details and evidence: `docs/front_screens.md` §3.

- **A-G2-01 Two creatable characters (supervisor decision: faithful).** The shipped create screen
  offers Cory and Cindy only: FlCCharacterCreateChoice OnShow sets slot pictures 3..5
  to the "Ready" frame 8 and its click handler has cases only for slot buttons 1 and 2
  (ids 4/8 only play a sound); avatar 3 (Kinyo) went through a cash unlock
  CashRefreshGameClientReq + box 0xE3, FlCCharKinyoFrame 0x2082604. The PLAN's "4 characters"
  is therefore not followed. The world still accepts avatars 1..4 (W2). **Follow-up (L5):** an
  offline unlock of Kinyo/Sena (portrait frames 4..7 and intro frames 2/3 exist in CharCreate.mpd)
  through the cash-shop path.
- **A-G2-02 Map Select "Ready".** Its ControlID is 0, so does nothing for it; the tile
  click itself connects (corrects PLAN G2 "click + Ready"). The click is ignored until
  CheckInReply, which is the state RE\screen_zone_list_full.png shows.
- **A-G2-03 Map Select "slot full".** The flags tests (slot*4 -> box 0x38) have
  no writer we traced; offline they stay 0.
- **A-G2-04 Intro publisher.** (initial value and what writes):
  INTROPARAN.BMP (GamesCampus art), then INTROBETO.BMP, INTROFISHINGON.BMP.
- **A-G2-05 Clear colour before the login.** FLApp is white until GameStart calls
  ("Set BackGround Color OK!"); the initial value was not traced. The intro pictures
  have white backgrounds and fade in from white.
- **A-G2-06 Preview rotation sign.** The preview avatar turns about its up axis by +-0.03 (modes
  1/2) or +-0.06 (3/4) rad per frame unit (frames = dt * 30); builds the turn
  from a quaternion with -angle, whose on-screen direction was not checked. Mode 2 is negative.
- **A-G2-07 Name word filter.** ends with the word filter (substring search in
  the ABUSE word list); it is not ported yet, names pass it.
- **A-G2-08 Character select "Back".** It sends CheckOutReq (once). **Resolved by
  FIX2:** the world answers CheckOutReply {1} and the client's reconnects the login server,
  which brings it back to Map Select (A-FIX2-01).
- **A-G2-09 State 7 placeholder.** UI state 7 releases the character UI; one text line (not
  original) shows while no state UI is installed (G5UI installs its in-game panels in state 7)
  until G3 builds the in-game view.
- **A-G2-10 Test harness.** The G1/P0/R1 skeleton scenarios now run with `--no-ui` (with a UI the
  intro draws in state 1 and state 2 shows Map Select); the U1 screen scenarios first switch to
  state 2 with the debug `state 2`.
- **A-G2-11 Two-button box texts.** FlCErrMsgBoxTwo_Common's handler is ported for the
  delete texts 4 and 5; the other texts keep A-U1-08 (OK and Cancel close the box).

## R3: world scene (terrain, water, sky, objects, sun, camera)

Details in `docs/world_scene.md`.

- **A-R3-01 (choice).** Only the default terrain path is ported: MapOption = 0 (registry
  `HKLM\Software\BETO\FishingOn\MapOption`, written 0 on first run).
  MapOption = 1 (LeNewMap two-stream tile groups) is an options-page
  choice of the original and is not reproduced.
- **A-R3-02 (equivalent).** Culling tests each tile box and each object box against the frustum
  instead of walking the dda0 quadtree and its runtime object lists. Only invisible
  draws differ. Objects keep the original 7000 squared-distance limit measured from
  the eye to the bounding-sphere centre; the sphere is the world AABB's centre and half diagonal
  (the loader's own bounds were not traced).
- **A-R3-03 (equivalent).** One indexed draw per tile bucket and one for all visible water quads
  replace the original one-TRIANGLESTRIP-per-tile draws (same states, same triangles, same order).
- **A-R3-04 (approximation).** D3DXCreateTextureFromFileInMemory textures (sky BMPs, star TGA)
  get a full mip chain built with a box filter; D3DX uses its default (triangle) filter.
- **A-R3-05 (correction of A-R2-05).** The texture manager's colour-key flag has a setter,
  called by LoadMap with 0 when the object list starts and with the object's
  byte before each new map model, and with 0
  (character-select area, not ported in R3). So the "KC_" flag is not sticky for the whole run:
  `TextureCache::set_color_key_mode` ports the setter; R2's avatar code is unchanged (G2 should
  check the three character-select calls).
- **A-R3-06 (guess).** The render queue (std::sort on item+8 = texture) is
  ordered by the texture's creation serial and sorted stably; the original sort is unstable
  was not traced. Only the order of equal-texture groups can differ.
- **A-R3-07 (guess).** A map model with clips is shown at the start frame of its first clip until
  something plays one; animated NPCs (all NPC objects carry flag 0x4000) then pick IA001..IA003
  like. The loader's initial pose was not traced.
- **A-R3-08 (tools).** Without an avatar (R3 has none), the camera target stands in for the
  avatar position (tall-object fade, cooker light). The clear
  colour is black (the render manager was not traced; the sky and terrain cover the view in
  the game's camera modes). fc_viewer's default target is the map centre at walk height: the FLM
  start range is (0,0,0) in every map, the spawn point is a world rule (A4b).
- **A-R3-09 (observation).** At night the sun direction points upward (keeps turning the
  same axis), so up-facing surfaces get only the ambient light, and a few downward-facing
  surfaces (canopy undersides, Paradise stall) receive the blue night diffuse. This follows the
  code; to be compared with O1 night captures.

## S1: Audio and sound manager

Details and evidence: `docs/audio.md`.

- **A-S1-01 Output format and mixing.** LeSound's DirectSound primary buffer was 22050 Hz, 16-bit,
  stereo (Init); our mixer outputs that format and SDL converts it for the device.
  Resampling is linear interpolation (DirectSound's own resampler is not reproduced). Volumes are
  DirectSound centibels, gain = 10^(cB/2000), -10000 = silence.
- **A-S1-02 SoundLog.ini location.** The original reads and writes `Models\Sounds\SoundLog.ini`
  in the game folder. We read `<profile>\SoundLog.ini` first, then the game
  folder's copy (read only), and only ever write the profile copy (0/0 when none exists, like the
  original's missing-file branch). The install folder is never written.
- **A-S1-03 Mute flags.** LeCSoundMgrDS9::SetSoundPlay / SetStreamingPlay are imported but no
  caller was found in the exe. Ours: off = plays of that class are skipped (logged `MUTE ...`)
  and what is playing in that class stops. Streams = slots 0x23/0x24, sounds = everything else.
- **A-S1-04 Buffer semantics.** Play on a playing buffer only changes the loop flag; Stop keeps
  the position; (called after Stop) is read as "rewind"; a
  one-shot that reaches its end returns to position 0 (IDirectSoundBuffer behaviour).
- **A-S1-05 No device.** The original skips every sound call when LeSound failed to init
  (returns 0). We fall back to the null device instead, so the same plays are logged.
- **A-S1-06 Sound clock.** GetTickCount / LeCTimer in FLSoundMgr are replaced by the game time
  (sum of frame times, starting at 1 ms), so BGM fades, restarts and NPC waits follow `--fixed-dt`.
- **A-S1-07 Where the calls happen.** The procs' Init/Update call; we call
  them from FLApp right after the proc is created (before its init) and after its update, so the
  front-screen procs other phases rewrite keep the sound without carrying it. (NPC
  ambient) and (hour tick) need MainGame's mode 4 / avatar FSM / game hour: they are
  exposed (`update_ambient`, `on_game_hour`) for G3 to call where do.
- **A-S1-08 Avatar flag.** returns local avatar, cleared
  meaning not traced ("seated/fishing" [I]). It gates the 6 s BGM restart and picks the NPC
  flag column. Default false until G3 provides it (`Config::avatar_flag_fc`).

## W4: fishing rules (seats, cast, bites, fight parameters, results, progression)

Code and rules: `world/fishing*.{h,cpp}`, `world/progression.*`, `fl_network/handlers/fishing_handlers.*`;
numbers in `data/world_rules.json` "fishing" / "progression"; rules summary `docs/server_rules.md` §5.

### A-W4-01: Seats are the map's chairs; refusals are status 0
Seat number = index among the chair objects of the map (flag 0x1, A4b), loaded by the world itself
from `Models\Map\<file>` (`world::flm_seat_source`, no LoadMap log lines). A seat must exist, be
free (registry per map) and allowed for the level: **proven** gate, slot 0 (The
Sanctuary) chair 0x33 needs level > 99 (GAMEIN 0xC5 "Must be level 100."); the server repeats it
(`seat_level_gates`). Every refusal answers TakeChairReply 0 (the client prints the text of
0x15 "This seat is already taken.", table base); a missing
bait/float/hook answers 4 the client names the missing piece from equip slots 10/11/12,
Without map data any seat below `fallback_seat_count` (256) is accepted and the cast
distance is not checked.

### A-W4-02: ThrowCork validation
Seated, FishingReady received (once per sitting), no cast running, finite x/z, power > 0, the
cork at most `max_cast_distance` (60 units) from the seat (x/z), a free keep-net slot (GAMEIN 0x1E
is the client's own check), a complete kit with rod durability >= 1 and bait. Refused casts get
ThrowCorkReply 0, which the client ignores. The bite (species, length, delay) is drawn
at the cast, with the hour of the server clock at that moment.

### A-W4-03: A catch earns EXPERIENCE (proven); its ping value is paid on sale (decision)
**Replaced by evidence (L11, A-L11-01)** for the stored value: FightingFinishReply is the map
of the catch, not a ping value. The rest stands: a catch pays exp, gold comes with the sale (now
priced at sale time).
Corrects R03 §6.4 and PLAN W4 ("ping formula"). The catch line is
`"%s %.2fcm%s You earned %d %s"` with STRINGDATA 0x3A " is added to net." and 0x3E
"experience points"; the number is `ftol(((len * 0.1f) * FISH.f5107) * FISH.f5105)` plus
`ftol(n * 0.2f)` while flag is set. ItemUse case 5 sets and prints GAMEIN 0xF8
"You have earned 20% bonus experience."; case 6 sets with 0xF9 "20% bonus Ping" (R03
had the two flags swapped). The arithmetic is single precision: the D3D9 device is created with
behaviour flags 0x20/0x40/0x50/0x80 and no D3DCREATE_FPU_PRESERVE, so Direct3D puts
the x87 unit in 24-bit mode; IEEE float multiplication reproduces it exactly (on all 110,000
simulated catches float and double happen to agree as well). W3's `world::fish_catch_exp` assumed
the CRT's 53-bit mode; at the W4 merge it was switched to the float steps (its tests still hold)
and is the one server-side implementation. The server credits exactly that
exp (UpdateExpNotify), so the bar and the printed number agree.
Gold, by decision of the coordinator (2026-11-15): `"catch_gold": "none"` (default) credits no ping
at catch time; the record's value = `trunc(that product * sell_value_multiplier)` ping
(our choice, multiplier 1) is stored with the keep-net fish, and **W3's SellAllFish/ItemSell must
pay the stored per-fish value**. UpdateGoldNotify (unchanged gold) is still sent after a catch so
the message sequence of PLAN W4 holds. `"catch_gold": "value"` also pays the value at catch time
(tests only).

### A-W4-04: Bite timing
**Replaced by A-FIX7-01** (FIX7: the wait now counts from the cork's landing). The original W4 text:
Delay ThrowCorkReply -> BiteFishNotify uniform in [3, 10] s (R03 §6.3); the world ticks the timer
with the frame time. A bite not struck within 20 s is dropped (the client sends StrikeFishTrade 0
on its own timeout). BiteFishNotify `a` = 0 (unused).

### A-W4-05: The bite "size" is the fish length in cm (corrects R03 §6.3/§6.4 and PLAN W4)
passes the raw size to, which buckets it at 15/50/100/300 (size groups 1..5),
20..150 and 50/200; FlCFightingFishInfo prints it with "%.2f"; indexes
`ftol((size - 1) * 0.05f)`; QUESTDATA RequestSize is 10/20/50 (cm). FISH.f5106 is the fight
DISTANCE per cm: distance = size * f5106 (x0.15f below level 11), reeled to 0 to land the fish
So: factor in 0, 1] the PLAN's "(0,1]" check applies to it), `length_cm = factor *
max_cm` rounded to 0.01 cm, sent as the bite size, the strike size and the result length.
max_cm = FISHMENU.TXT max size ("102cm"); for "-" rows (monstrous fish, Kings) FISH f510d
which matches FISHMENU within ~15% on every big fish that has both. factor = 0.3 + 0.7 *
(u1 + u2) / 2 (triangular, our choice).

### A-W4-06: Species pools per map
No spawn table exists (R03 §6.3; every map's fish-group list is empty, A4b). Pools in
`world_rules.json`: QUESTDATA anchors (map 0: 36, 5, 22, 46 at level 30; map 1: 11, 18, 64, 23;
map 2: 87, 28, 9, 31), FISHMENU habitats (streams, coast/estuary, Amazon/Nile/Mexico), the Kings by
name (pangaia -> Pangaea, Paradise -> Paradise Island/The Whirling, Blue dragon -> Blue Dragon/
Dragon Island, Southern Isle -> The Sanctuary), the monstrous fish 68..85 on the level 30/100 maps.
Weights 100 common / 40 uncommon / 10 rare / 1-5 very rare; FISHMENU "nocturnal" species x3 at
night (21.5-24 h, 0-5.25 h); Kings need levels 30..60. Only species with a catalog
number and category 0 may appear: never the boss 94 (`allow_boss` false), never the catalog-0 rows
39 Santa Carp and King tiers 44/45/50/51/56/57/62/63.

### A-W4-07: Bait affinities
From the ITEM.FOB bait descriptions: sea baits (Lugworm, Bluelugworm, Salted gut, Salt squid) x3
for sea fish; Earthworm x1.5 for earthworm eaters (FISHMENU prey); Leech/Mosquito/Boat bug x2 for
small fish; Maggot/Small fish/Frog x3 for big predators; clean-water insects x2 for trout-like
fish; Salmon egg x3; Sausage x2 for carnivores; pupa/cakes/pastes x2 for the carp family.
Shrimp ("a favourite of all fish") has no multiplier.

### A-W4-08: Fight parameters p0..p4 (G4b validates)
Proven: the handler stores `v * 100 >> 2` of p0..p3 (read as u16) and p4 (i16) in 50
identical rows; the fight code reads `(v << 2) / 100`. Slot use: [0] reel gain per reel turn
(`ftol(p0) + bonus`, the tutorial uses 8), [1] fish-turn chance p1/2 % per
turn, [2]x[3] the turn bonus `p2 * p3 * 0.01` (tutorial 80 * 0.7), [4] an HP pool drained 1 per
0.1 s in the danger zone and written back to the player's HP at 0. Our formula:
`p0 = f5106 * max_cm * 60 / (120 * f5108)` (so landing takes `factor * 120 * f5108 / 60` turns,
x0.15 below level 11), `p1 = 2 * (4 + 2 * f510a)`, `p3 = 50 + 10 * f510b`,
`p2 = p0 * 5 * 100 / p3` (a turn is worth 5 reels), `p4 = max(character HP, 10)` (seeds the
same HUD field from the HP getter). gauge_a = f5108, gauge_b = the distance, flag 0: only
read for category != 0 (the boss). Unknown for G4b: arrow (no writer found in
FLTensionArrow), the round table, the fish pull-back.

**Update (GCORE, A-GC-13):** `hp_floor` is 400, not 10 (p4 = max(character HP, 400)); the fight
simulation showed p4 = 100 loses most fights of a good player (docs/server_rules.md §8).

**Update (FIX4, A-FIX4-01):** p0 now uses the client's distance at the player's level (x0.15 below
11), the integer fraction of the gain moves into the turn bonus p2, `turns_per_factor` is 400 and
`hp_floor` 1000.

**Update (FIX5, A-FIX5-01):** the floor is gone: p4 = the character's HP (maximum 300, A-FIX5-02).

### A-W4-09: Experience curve
`exp_to_next(L) = trunc(100 * L^1.5)`, max level 200 (PLAN W4); a level is never lowered; one
LevelUpNotify `{0, object id, level}` per level crossed, after UpdateExpNotify `{0, 0, total exp,
bar 0..1}`. Pace measured by world.fishing_sim: 10,000 Sanctuary catches reach
level 21, Pangaea level 39 (tuning is a playtest question).

### A-W4-10: Gear over W3's inventory; one bait per accepted cast
`FishingGear` is the interface the rules see (rod/bait/float/hook, rod durability, bait count and
code, consume_bait). The world installs `InventoryGear` over W3's equipment. One bait (equip
slot 10) is used per ACCEPTED cast, after ThrowCorkReply 1, and the client is told with
UsedItemNotify `{0, 5, 10, uid, key, count}`, or status 1 (record cleared) for the last one. Evidence
that the server reports such counts: the handler updates bag 4 / equipment / quick-slot
records from it and names lost floats/hooks (GAMEIN 0xE4/0xE5); when the original used the bait
is not known (per cast is our choice). `StarterGear` (full kit, endless bait) remains for the rule
tests.

### A-W4-11: First catch and best fish
Per character and species: first catch time, count, best length; plus the longest fish overall
(saved under "fishing" in profile.json). No bonus (`first_catch_bonus_exp` 0). UpdateBestfishNotify
is not sent: its handler is a no-op.

### A-W4-12: Strike flag, misses, finish checks (corrects R03 §6.2)
sends `flag = (result == 2)`: 1 = hook set (the window roll succeeded, the client goes to
S5/S6), 0 = miss or late (result 3, the client returns to S2 by itself, case 0x12). The
world answers StrikeFishReply only for 1; 0 ends the cast with no reply. A strike without a
pending bite, or for another object id, is ignored. FightingFinishReq: no fight -> status 0 (the
client's error/reset path); result != 1 or a different fish id -> status 2; the stat xor is only
logged; the HP the request carries is not stored (HP economy: G6w).

### A-W4-13: Catalog registration is the client's request
CatalogUpdateReq (from the keep-net UI) names container 3 and a slot:
the world moves that fish from the keep-net into the species' catalog entry (replacing an older
one; the client asks first) and answers 1; the handler clears the slot and shows UI
0x2082109. The request's two u32 fields are ignored (the server uses its own record).
CatalogListNotify records are `{fish_id, length, time, value}` (reads +0/+4/+8).

### A-W4-14: Keep-net
W3's (`Inventory::keep_net`, saved as "keepnet", sent in FishListNotify at world entry). Capacity =
InvenSizeNotify keep-net (20, A-W2-10). A catch adds through `add_fish_to_keep_net`; the
catalog request removes from it; the catch then wears the rod (`wear_rod`, ChangeDurabilityNotify
after the exp/level messages).

### A-W4-15: Determinism
The world's fishing generator is SplitMix64 seeded by `--seed` (WorldConfig.seed). Draw order per
cast: delay, species, size u1, size u2. world.fishing_golden and the golden constant of
world.fishing_sim pin the hash of 110,000 casts.

### A-W4-16: Messages nobody else sees offline
UpdateMonsterHpReq, FightingStartTrade and FightingMotionTrade are accepted silently (no other
players; the boss is disabled). TakeChairNotify/ThrowCorkNotify/FightingFinishNotify/FishUpNotify
for other players are not sent.
(Superseded by L6: the world now relays them to the other sessions on the map and the NPC
fishers send them, A-L6-xx, docs/server_rules.md §13.)

## O1: original-client oracle (fc_worldd)

### A-O1-01: Launch the patched copy from RE with the install as working directory
`FishingChamp_local.exe` differs from the installed exe only in the login host string
(`218.145.55.164` -> `127.0.0.1`, 12 bytes). It runs from `RE\` (DLL copies next to it) with
`GAME` as its working directory (data). Nothing is copied into the install; the client's own logs
go to the VirtualStore. See docs/oracle.md §2.

### A-O1-02: Adapter rule `zonelist-solicited` stands in for world bug O1-BUG-1
The original's ZoneListReply handler throws in state 2 and the rest of the receive
buffer (ChannelListReply) is lost. Until the world stops pushing 0x3F after GSLogin, `fc_worldd
--compat zonelist-solicited` delivers a ZoneListReply only when it answers a ZoneListReq; each
withheld frame is logged. The world library itself is unchanged.

### A-O1-03: `--no-level-gate` for oracle runs
Bamboo Forest has min_level 100 (A-W2-06). Oracle captures and the play launcher turn the gate off
(`enforce_map_min_level = false`) so a new character can enter every map. Default rules unchanged.

## L2: quests (world/quests.*, docs/quest_rules.md)

### A-L2-01: REWARDATA rows are resolved by image, then by name or texture
REWARDATA has only `{number, image, text}`. "Quest Money.tga" + "N Ping" pays N ping;
"GradeExp.tga" + "N exp" pays N grade exp (the client's grade-exp line kind 1). Any other
image is an item: the ITEM.FOB row whose name equals the text, else the first row whose texture
equals the image. 11..13 resolve by name (Platycodon 0A001B, Codonopsis 0A001C, Ginseng 0A001D);
14..17 ("Fish Soup S/L/F/R") have no such name and resolve by texture to Filet Burger, Fish Taco,
Sushi, Fish and Chips (110001..110004). Checked for all 12 quests by world.quest_tables_real.

### A-L2-02: One quest in progress at a time
The client keeps one current quest (FLQuestData) and its talk/HUD code opens the
panel on it. StartQuestReq while a quest is in progress gets 3 INVALID_ADD; `quests.max_active`
must be 1.

### A-L2-03: StartQuestReq checks what the client's quest list checks
offers a quest only on its Map (the channel row's map index), in state 1, with
ReqLevel <= level and ReqGrade <= grade. The world refuses anything else with 0 (Fail); a quest
already done (state 0) also gets 0 and is never offered again (no repeatable quests in the data).
`quests.check_map` / `check_level` switch the checks off.

### A-L2-04: Grade curve
The grade (second level, client) is raised by quest grade exp. exp_to_next(G) =
100 * G^1.0, at most 15 grades: the client loads exactly 15 grade icons EM_GRADE_001..015.TGA
Each grade crossed sends LevelUpNotify kind 1 after UpdateExpNotify kind 1.
`quests.grade` in data/world_rules.json.

### A-L2-05: Units of an item reward
REWARDATA does not say how many. Baits (category 10, a stack of 100 in ITEM.FOB) give 20, every
other item 1 (`quests.reward_item_count`).

### A-L2-06: Quest reward items use the client's quest bag rule, not W3's home bag
The reward handler stores a record only when its container is 1, 2 or 4, and the quest
panel looks for item categories in the bag names (1..7 -> 1, 8..13 -> 2, 17 -> 4). W3's
`home_container` (A-W3-04) puts category 17 (cooking) into container 7, which the reward handler
ignores. Quest rewards therefore use (cooking -> bag 4); for categories it does not
name, W3's bag if that is 1/2/4, else bag 4. **For W3/L3:** is evidence that the client
expects cooking items in bag 4; A-W3-04 may want revisiting.

### A-L2-07: Reward records have no durability on the wire
FinishQuestReply's record is `{serial, key, count, u32, u16 x4, container, slot}`; the handler also
copies record (durability) which the deserializer never fills (operator new
memory). The client port uses 0; rewards are baits and food, which have none.

### A-L2-08: "any item" match of RequestItem2 writes into the first selection
With RequestItem2 number 0 the original stores the matching bag slot into the RequestItem1
selection instead of RequestItem2's, so FinishQuestReq then names that
slot with RequestItem1's container. Ported as found (world.quest_item_rewards_flow shows the
world refusing it with 7). No shipped quest asks for items.

### A-L2-09: Time limit
TimeLimit is in seconds (the client's window counts down from (float)TimeLimit). The
world refuses a hand-in more than TimeLimit seconds after StartQuestReply's start with 2
QUEST_TIME_OUT; the quest stays in progress until the player gives up (the client then shows
"Time's up!" for Complete, GAMEIN 0xDC). The client's countdown step itself is UI code that was
not traced; `quest_timer_tick` stands in for it.

### A-L2-10: Which FinishQuestReply status for which failure
The status names come from the client; which check gives which one is
ours: unknown or not-in-progress quest 3, too late 2, a slot twice or empty 7, a fish that fills
no request 9, an item that fills no request 10, a container other than 1/2/3/4 6, too few fish 11,
too few item units 12, no room for a reward item 5. 4 and 8 are not used.

### A-L2-11: QuestListNotify carries every quest
At world entry the world sends one record per QUESTDATA row `{id, start, state}` (wire order proven
by the pushes), including available ones, so a character switch on the same
client never keeps the previous character's states.

### A-L2-12: Progress is the keep-net
There is no progress message; the client counts keep-net fish when the panel opens
hands in exactly those slots. The world counts the same way, so selling or registering a fish
before the hand-in lowers the progress.

### A-L2-13: Reply handlers need the panel, `front quest` keeps it open
change the quest state only when finds the
panel; a StartQuestReply without the panel leaves the client thinking the quest is not started
(the world has it in progress; the next QuestListNotify fixes that). `panel_open` models the
panel being up; the headless `front quest` actions open it the way the buttons would be reached.

## A6: effect formats (PTC, I2E, AQU, REF) and the particle update

Details and evidence: `docs/formats/ptc.md`, `i2e.md`, `aqu.md`, `ref.md`.

- **A-A6-01 Legacy PTC layout.** FIRE.PTC and TWINKLE.PTC (Aquarium.IGD) are 24 bytes shorter
  than the layout every exe reader uses. Their sizes and
  values fit the same field order without the 6-float bounds box exactly, so `parse_ptc` reads
  them that way (bounds = 0). No code loads either name (no string, no format string), and
  their textures are not in the archive: editor leftovers. They are simulated as kExtended.
- **A-A6-02 PTC ** is read and copied but no read
  of LeParticleSys was found; kept as `unused_48`.
- **A-A6-03 I2E fields the client never reads.** Header (named frame/texture
  pixel sizes from their values) and frame are copied
  and never used by FLSpriteEffect. Names are descriptive only.
- **A-A6-04 AQU meanings beyond the call targets.** `views` (3 vectors: two unit vectors and a
  point, read as camera presets), `water_height` (named from its use as the particle
  kill height and colour span), `form_80`, `form_14`, `form_18`, `pairs`, the
  sprite `size_bits` and the ITF `*_param` values are named by where they go, not by proven
  meaning.
- **A-A6-05 Float precision.** The particle math runs in float (each x87 step rounded to 24 bits,
  which is what the D3D9 device's default FPU mode gives, no D3DCREATE_FPU_PRESERVE assumed).
  `std::sin/cos` may differ from x87 fsin/fcos in the last bit; positions are not expected to
  match the original bit for bit, only the draw order of rand() and the formulas.
- **A-A6-06 x64 hardening (differs only on corrupt input).** `parse_ptc` rejects a colour count
  > 5 (the client would overrun its 5-slot key table); `parse_i2e` rejects a frame count that does
  not fit the file; `parse_aqu` rejects counts that cannot fit the bytes left; `init_particle`
  ignores an index past the allocated particles and the update loops never read past them
  (the original trusts).
## G5UI: inventory, equipment and shop panels (`docs/ui_items.md`)

- **A-G5U-01 Slot event codes.** The inventory and shop handlers switch on events 1, 2 and 5 of
  their slot frames; where the M library raises them was not
  traced. The rewrite fires 2 on a left press and on the release that ends a press on the same
  slot, 1 on a right press over an inventory slot (equip / unequip at once) and 5 on a right
  press over a shop item frame (info popup).
- **A-G5U-02 The hand.** Every move goes through container 7 slot 0 (only
  send swaps with (7, 0)); FLItemManager is read as the cash-bag record of slot 0. Picking
  keeps the record with container 0 like the original (pushes 0, 0).
- **A-G5U-03 Inventory open flag.** (the main game's "inventory open" flag) is replaced
  by the page's visibility in the toggle.
- **A-G5U-04 Tooltip placement.** The balloon shows 32 px below the hovered slot (adds
  0x20 to a slot-relative cursor offset; the offset is not reproduced). Stats boxes 6..9 show the
  record's four wire stats in order; box 10 = ITEM * 5.
- **A-G5U-05 Shop icon offset.** The 64 x 64 shop icon draws at the item frame + (9, 8)
  computes it from the frame and panel positions; the exact sum was not resolved. Fish images
  in the sell shop at + (9, 24).
- **A-G5U-06 Sell texts.** was not ported line by line: items show " name\r\n sell price
  Ping\r\n" (ITEM) and the quantity; fish " name\r\n length cm\r\n value Ping\r\n".
- **A-G5U-07 Try-on list.** With the basket (FLShop) empty the remove buttons (102..120) of
  FlCBuyList_Frame are hidden and its texts cleared; the try-on itself and the 3D shop
  body (FLBuyShop SubMenu) are G5's.
- **A-G5U-08 Stand-in manager.** Until the HUD lane's FLGameInControl exists, state 7 gets
  `GameInItemsControl` (GameInUI.mpd + the two main bars) and FlCMainPannelBottom gets a fallback
  handler for its shop / inventory / keep-net buttons. Checks that need later phases
  (trading, seated / fishing -> GAMEIN 0x1D) are skipped.
## L1a: aquarium client core (fish behaviour, Aqua* handlers)

Evidence and the world-side contract: `docs/aquarium_rules.md`. Code: `fl_objects/aqua/`,
`fl_network/handlers/aqua_*`, `fl_main/procs/aquarium_scene.*`.

- **A-L1-01 AQU tank fields.** The AQU scene is parsed by A6's loader (`engine/assets/aqu`,
  `docs/formats/aqu.md`); `fl_objects/aqua/aqua_tank.cpp` (`tank_fields_from_aqu`) keeps the tank
  part: size (A6 `size_x`/`size_y`/`size_z` = form +0/+4/+8 = width/depth/height), fish band
  (`form_80`, `water_height`), wall count/mode and the floor grid (`pairs`, `form_14`, `form_18`:
  first float of each pair = floor height, read). Before A6 merged, L1a read the same
  fields with its own walk of the order; both reach the end of all 12 files.
- **A-L1-02 Wall builders.** picks a builder by mode and wall count tables
  All 12 files use mode 0 with 4 walls (box) or 6 (hexagon, only
  AQ_A03_01); only those two are ported, other counts are refused with an error.
- **A-L1-03 Float precision.** The original does its math on the x87 stack, which Direct3D 9 puts
  in 24-bit (single) precision. The port computes in 32-bit floats in the original operation order
  where it matters (Bezier sums, cross products, plane tests). Results agree to float rounding, not
  bit for bit; the port itself is deterministic for a seed (`unit.aqua.deterministic_for_a_seed`).
- **A-L1-04 Placement box.** places a fish at random inside the tank's bounding box
  (x within size_x / 2 - length, z within size_z / 2 - length). In the hexagon tank AQ_A03_01 that
  can be outside the walls; the fish then flees inwards (motion 8). Kept as in the original;
  fish that start inside never leave (`assets.aqua.fish_stay_in_real_tanks_10000_steps`).
- **A-L1-05 Fourth speed.** AddFish copies four dwords from FISH; the fourth is a stack
  leftover. No motion reads it (speeds[3] / fish); the port sets it to 0.
- **A-L1-06 Model box.** The fish model's bound box comes from the engine (min/max over
  the mesh list). The port takes the min/max of every mesh vertex of
  `Models\Fishes\AquaFishes\<FISH mesh with _A>.i3d` (node transforms not applied). 93 of 95 FISH
  rows have such a model.
- **A-L1-07 Reaction.** It is the second entry of the reaction table (start the
  circle motion while the turn counter is short) but nothing calls it. Ported, unused.
- **A-L1-08 Sinking bottom fish.** Motion 3 (only type "H" fish draw it) has a "landed" branch
  that is unreachable: its flag is set only inside that branch. A leveled H fish therefore
  sinks until the floor check or a wall stops it; once its box is below the
  fish band the wall check's "too low" reaction is skipped for motion 3, so over floor
  cells lower than the band (AQ_A03_01 has cells at 0.0, band from 0.53) it sinks on without end.
  Kept as in the original and pinned by the asset test.
- **A-L1-09 Placement guard.** The placement loop has no exit when no grid cell leaves
  room for the fish; the port stops after 100,000 tries and logs it (never reached with the
  shipped tanks and the lengths the bag can hold).
- **A-L1-10 Floor escape outside the grid.** reads the floor cell under the fish without
  a bounds check; outside the grid the port uses height -1.0 (the value returns there).
- **A-L1-11 Escape target quirk.** remembers the nearest same-height or higher cell but
  moves the fish to the centre of the last cell of that list (after the loop). Kept.
- **A-L1-12 Ranking ring.** AquaRankingListReply's i8 index above 12 makes the original read past
  its 12 records; the port wraps the index modulo 12.
- **A-L1-13 Dead fish transform.** For a dead fish the manager and skips the model
  transform update, so the float moves only the pose. Which one the renderer draws is for
  the aquarium render phase to settle.
- **A-L1-14 Not ported here.** Mouse picking of fish (loop 1) and the aquarium
  camera (follows fish) belong to the aquarium UI/render phase.
- **A-L1-15 Aquarium values outside PlayerInfo.** The seven per-fish values player info
  live in `AquaGlobals::fish_stats` so `game_globals.h` stays untouched; the
  original clears them with the player info, the port does not (they are rewritten by
  the next AquaStatusReply).
- **A-L1-16 Defensive bounds.** Fish slots >= 50 are ignored (the original writes past its
  arrays); AquaSelectReq with no aquarium at the index is not sent (throws in the
  original); a select/status reply with no selected entry skips the entry update.
## GCORE: headless fishing logic (fl_objects/fishing, fl_objects/tension)

### A-GC-01: The strike window compares the cork animation frame, not a random number [P]
Report 02 §5.4 (and PLAN G4a) say the full strike "draws a random float ". The code at
with the cork model (avatar); returns
clip, the current frame of the cork's clip, and is a plain getter.
The window rows (read with FILD as int32 pairs) are frame ranges of the bite clips
"Cork_%d%d%d" (A = cork type, B = bite kind, C = strength, chosen). The first three
rows R02 quoted ((200,52), (80,122), (122,50)) are the float bits of the neighbouring table
real windows start at index 29 = Cork_111 (15, 29). The detector therefore takes the
cork frame as an input; `unit.strike_detector` draws frames with a fixed `MsvcRand` seed.

### A-GC-02: Stand-in animation lengths for headless runs
The FSM waits for avatar and cork clips to end. `HeadlessAnimator` uses 30-frame
avatar clips, cast clips from (landing frame - 30) to (+15), cork bite clips 0..120,
nibbles 0..45, "Cork_000" 0..30. G4a replaces it with the real clip ranges (ModelInstance).

### A-GC-03: Nibble branch with an unknown nibble kind
reads an uninitialised stack slot when CORK.FOB `singles[cork]` is neither 1 nor 2;
the port uses 0 (no nibble: go straight to the bite clip).

### A-GC-04: Size tier past the table
indexes the 15-entry bonus table at arrow with ftol((size - 1) * 0.05); sizes
>= 301 would read the next fields. The port clamps to the last entry (75).

### A-GC-05: Timers and srand(time())
The arrow pattern timer is a wall-clock LeCTimer; the port accumulates frame time.
The original reseeds the CRT with srand(time(NULL)) at S3, S6 begin
and every new pull pattern; the port keeps one `MsvcRand` per FishingCore, reseeded
from `FrameInput::wall_time` at the first two sites (deterministic in tests) and not at the third.

### A-GC-06: The keyboard reel detector reads the mouse quadrant
compares the avatar's mouse quadrant written only by the mouse scheme,
for the "skip one quadrant" transitions. Ported as is (it only matters when one frame
turns the vector by more than 90°).

### A-GC-07: Boss-fight effect lists not ported
FLTensionSystem hold timed effects of the boss fight
(fish 94: stun, pull-in, cue sounds). W4 excludes fish 94, so the lists stay empty; the boss
branches of the FSM are reduced to their state changes. **FIX6:** wrong for every fish: the lists
hold the user's critical hit and the fish skill of EVERY fish
from the fish gee at 100; both are ported (A-FIX6-02/03). Only the boss's fixed skill choice
(takes `a` as the type for category 1) is unreached offline.

### A-GC-08: Combo HUD
FLTensionCombo only spawns spark sprites; its paths stay with G4b. The four other HUD
parts are ported as state (fishing tables).

### A-GC-09: Leaving the catch display
After a catch S8 loops the lift animations; the only way back to S2 is the left-click handler
(sit animation, S2). There is no timer: the player clicks.

### A-GC-10: Fight parameters stand-in
`FishColumnStandIn` (a `FightParamSource` usable without W4): p0 = ceil(distance / (4 turns/s *
40 s)), p1 = 20, p2 = p0, p3 = 50, p4 = 400. Since W4 merged, the game and `unit.fight_sim` use
W4's `world::fight_params`; the stand-in stays as a comparison row of the simulation.

### A-GC-11: FightingFinishReply status values [P]
status 1 = caught (S8), status 2 = lost and stand up (avatar virtuals
S7 rise -> S0, lost panel 0x2082150), status 0 and any other value = fish escaped, stay seated
(fight cleanup, sound 8, message 0xD). R03 §6.4 reads "2 lost"; for a normal lost fight the
server should send 0 if the player is meant to keep fishing (the client sends FightingFinishReq
result 0 and has already returned to S2 by itself).

### A-GC-12: Bite size range
The client's own thresholds on the raw bite size (10.99/30.99/50.99/80.99/150.99;
15/50/100/300 and 20..150; (size - 1) * 0.05 tiers up to 15) need sizes of
about 1..300. W4 sends the fish length in cm (A-W4-05), which fits; R03 §6.3's "0, 1]" would put
every fish in the smallest cork class, size group and grade.

### A-GC-13: Line HP floor tuned (changes W4's shipped rules)
`unit.fight_sim` with W4's merged rules (p4 = max(character HP 100, hp_floor 10)) let the good
reeler win only 2222/3400 runs (78 of 85 species below 95 %): the client drains 10 line HP per
second in the danger zone, which a good player cannot avoid for long (docs/server_rules.md §8), so
p4 = 100 is a 10 s budget. `data/world_rules.json` fishing.fight.hp_floor is now 400: 3400/3400
wins, fights 13-33 s mean (max 50 s), keyboard 850/850, no input still loses 680/680 after
77-105 s. World tests updated: `world.fight_table_encoding` (floor 400 applies, a larger HP wins),
`world.fishing_sim` golden hash (every StrikeFishReply p4 changed). Decision by the coordinator.
**Superseded by A-FIX4-01** (hp_floor 1000, measured with keyboard and mouse players at levels
1/10/11/30).

## O1: fishing-loop oracle (world fixes)

### A-W2-18: ZoneListReply only as the answer to ZoneListReq (corrects W2, oracle O1-BUG-1)
W2 pushed 0x3F between MyCharList and ChannelList. The original handler, after filling
the zone table, an object that does not exist in
state 2: it throws, nb.log shows `[fatal] PacketManager::execute ... Packet(ZoneListReply:63)` and
the rest of the receive buffer (ChannelListReply) is lost, so the client hangs on "Connecting".
The original client requests the list itself: the select screen's character click calls
{row 0 channel id} (oracle: `3E 01 00` on Sanctuary,
`91 01` on Pangaea). GSLogin now answers `0B, 33 (+78/12D per character), 3D`; our client's
`front select` sends the same ZoneListReq before CharSelectReq. Verified with the ORIGINAL
client and no compat flag: state 7 on Pangaea and The Sanctuary.

### A-O1-04: The exp bar on the wire is a percent (corrects A-W4 progress 0..1)
UpdateExpNotify kind 0 stores into player info
MyCharList rec b into char; the HUD reads it with and prints
`ftol(p)==100 ? 100 : digits ftol(p*0.1f), ftol(p)%10` - a percent. W4 sent 0..1, so the real
client showed "000%" after a catch. The world keeps the fraction in the save and sends
`world::exp_bar_percent()` (x100). Oracle after the fix: "078%" at 78/100 exp.

### A-O1-05: MoveReq / MoveCompleteReq carry x, z, height (names in the codec are misleading)
Oracle frames: MoveReq = start (x, z, h), target (x, z, h), mode; MoveCompleteReq = arrival
(x, z, h), mode (e.g. `12 AC 3E 42 | 47 00 A4 42 | 20 CE E6 3D | 00` = 47.67, 82.0, 0.11 next to
the Sanctuary spawn 47.93/82.83). The original client walks without any reply; the world now
records the arrival as /player/pos and answers nothing (MoveOKReply/MoveErrorReply are not sent:
their client effect is untraced).

### A-O1-06: A keep-net fish sells for the shop's price (corrects A-W3-07/A-W4-03)
**Replaced by evidence (L11, A-L11-01):** the price is still, but it is no longer stored
in the fish record; the world computes it when the fish is sold. The record's field is the map of
the catch.
The original sell panel prints "Sell price" (STRINGDATA 0x2C)
`ftol(* length_cm * 0.2f)` (+ftol(x*0.2f) with flag). With the
old value (= the catch exp) the client showed 1,030 + 2,654 + 2,195 + 735 Ping but SellAllFish
paid 78. The stored value is now `fish_sell_price()` x sell_value_multiplier (1); oracle after the
fix: shown 2,654 + 2,195 + 735, paid +5,584 (gold 1,078 -> 6,662). Golden hash of
world.fishing_sim updated for this reason.

### A-O1-07: TCP adapter ticks the world with real elapsed time
fc_worldd first ticked the world with dt = 0, so the W4 bite timer never ran (cork floats for
ever). The bridge now passes the steady-clock time between rounds.

## L5: cash shop, item use, lucky box, renames, character unlocks

Rules and evidence: `docs/cash_shop_rules.md`. Numbers: `data/world_rules.json` → `cash_shop`.

### A-L5-01: Container 7 is the mouse-cursor item; food and cash items live in bag 4 (corrects A-W3-04)
ItemListNotify container 7 goes to, which stores ONE record and shows UI 0x2080011 =
FlCMouseItem ("마우스아이템", Common.mpd): the item held on the cursor, not a bag. CashItemBuyReply
adds the bought record only for containers 1/2/4 and logs "Cash Buy Item Fail! Inven-
%d" for 5/6/7; the consumables window uses items with ItemUseReq(key, **4**, slot)
the lucky box always sends container 4. So `home_container()` now puts ITEM categories
17 and 20+ into bag 4 (W3 had 7), and a cash purchase lands in the item's home bag 1/2/4. The
quick-slot fit check keeps W3's meaning (categories 17 / 20+, not use kinds 0x11/0x12).

### A-L5-02: Offline cash = a free local balance per account
OFFLINE REPLACEMENT FOR REAL MONEY. The original cash was a billing balance; the create screen
shows it before any character exists, so it is ONE number per account
(profile.json `cash.balance`), granted once (`start_balance` 50,000) and topped up for free by
CashChargeInfoReq (`charge_amount` 10,000; A-L5-09). It is the second field of UpdateGoldNotify,
ItemSellReply and SellAllFishReply (they all set player); the characters'
W2 `second_currency` is no longer sent. The in-game shop uses the avatar's own CASHSHOP file
(zone = avatar − 1, like for the NPC shop) [I]; CashItemBuyReq's u8 is the grid column
of the offer (buy dialog, the option counter).

### A-L5-03: ItemUseReq carries the ITEM key; every ItemUseReq gets a UsedItemNotify
looks its first argument up with (by ITEM code) and compares it with 0x110014..
0x110016: it is the item key, not the `item_uid` the catalog named. The world uses the record at
(container, slot) when its key matches. UsedItemNotify's handler tail clears the use locks of the
bag-4 window and the quick slots that the senders set; the
reply handlers never do, so the world sends UsedItemNotify after every ItemUseReq - the unchanged
record when it refuses (the refused ItemUseReply is ignored).

### A-L5-04: Item-use numbers
- Stat foods 110001..4 ("Increases Power/Luck/Focus Power/Focus Rate", ITEM use kind 0): + the
  amounts the client prints (GAMEIN 0xE8..0xEB: 5, 10, 100, 15; ITEM's own stats 3/5/50/8 are not
  used) for 600 s (ours; value2 is seconds: makes 100 steps of value2 × 0.01 s). Eating
  the same food again while it lasts only renews the time.
- HP items: the amount of each description "(recovers N HP)"; all 11 amounts have a client text
  (0xEC..0xF6). The world keeps a 10 s cooldown like the client.
- Off the seat the client SETS hp = value instead of adding (on the seat);
  the world therefore sends UpdateAbilityNotify with the true HP after an HP item off the seat.
  "On the seat" stands for the client's avatar, also in the ported sender.
- The fight's HP: FightingFinishReq's s4 (the client HP) becomes the world's HP when it
  is > 0 (W4's rule tests send zeros), so both sides agree on "HP is already full".
- ExpPower / PingPower / Shoestring last until the used item's own rental expiry (its 7/30 days
  from the cash shop), else `days` (7). value = that time_t (the icon tooltip prints it).
  A second one while the first runs is refused (the client shows 0xFD).

### A-L5-05: When effects end
The world checks once per world-clock second while in a zone and sends ExpiredFunctionNotify
{kind, stat} (1..4) or {kind, expiry} (5/6/9). Effects and rentals that ended while offline are
removed silently at the next zone join (UpdateAbility / ItemList / FunctionList carry the result);
the expired rentals are listed with ExpiredItemNotify on the next tick.

### A-L5-06: Character unlocks
Kinyo (avatar 3) is the cash item 140001 "Activates the optional character, Kinyo." bought by
FlCCharKinyoFrame (CashItemBuyGameClientReq {0x140001, 3, name}); its price is ours
(7,700 since LUI: the price FlCCharKinyoFrame prints, A-LUI-01). ITEM.FOB has no Sena item; Sena (avatar
4) gets the same purchase as an offline extension (any key, 7,700). A plain CharCreateReq for a
locked avatar answers status 0 (the client's "Invalid character name."; it has no other text). The
unlock is paid once per account. After {1, 1, cash} the world sends CharCreateReply {1} (refreshes
the create screen) and the normal CharCreateNotify + UpdateAbility + ItemList.

### A-L5-07: Lucky box
The prize table (`cash_shop.lucky_box`, weights) is ours: the original drew prizes on its server.
The prize is drawn at the start (so StartReply 4 "no room" can be decided) and paid at the
finish. The finish proof is the start reply's value XOR the client's token; a wrong
proof is refused. The box is removed with UsedItemNotify before LuckyBoxUsedFinishReply (the
notify frees the bag-4 use lock; nothing else clears it after StartReply 1). Status 2 marks a rare
prize (treats 1 and 2 alike; the others' notify shows "event box_02" for 2).

### A-L5-08: Rentals
A cash-shop item bought for N days keeps `now + N × 86400` in item [2] (`param_c`; CashItemBuyReply
localtime'd). After it the world removes the item: ExpiredItemNotify (the list
window), RemoveItemListNotify for bags/quick slots, UsedItemNotify status 1 for worn
equipment. `cash_shop.rentals_expire` turns this off.
**FIX8:** a rental that expires while the game is off goes at world entry, before the zone pushes.
The client already holds worn equipment from the character list (fills slots 1..13 from it)
and the entry's item list does not clear a missing slot, so the next tick also sends UsedItemNotify
status 1 for each worn rental removed at entry. Without it the client kept the expired item, and a
seat refused for a missing bait/float/hook (TakeChairReply 4) showed no message
(`world.rental_equipment_expired_at_entry`).

### A-L5-09: The charge button
CashChargeInfoReply carried the billing page URL; keeps the first one
opens it. Offline the request adds free cash and the reply text is "offline:free-cash+N"; the
ported handler hands it to `ClientApp::open_charge_page`, which never opens a browser. Like the
original, the client keeps only the first reply of a session.
## L1b: aquarium world rules

Contract: `docs/aquarium_rules.md`; rules: `docs/server_rules.md` §10; numbers:
`data/world_rules.json` `"aquarium"`.

- **A-L1B-01 Pushes on entering.** AquaListNotify follows every CharSelectReply 1 (the client
  needs it in state 5 and ignores it otherwise; the W2 test sequences now include it). The first
  AquaSelectReq of a session also pushes InvenSizeNotify, the keep-net FishListNotify, gold,
  rankings and favourites: entering from character select there were no world-entry pushes.
  Every AquaSelectReply 1 is followed by AquaStatusReply. Not covered: re-entering the aquarium
  from character select in the same GSLogin session when CharSlot is already set (the client
  then sends no AquaSelectReq; its bag keeps what it had).
- **A-L1B-02 Keys.** Aquarium key = (char_id << 8) | number (1..255, never reused), unique in
  the profile; AquaListNotify `kind` = 0.
- **A-L1B-03 Starter tank and the upgrade chain.** Every character owns one Basic Tank
  (0x0E0009), created at its first character select (or when another character's ranking/visit
  needs it), named after the character (the original UI shows "Basic aquarium" anyway). The
  original shop shows a purchased Waterweed 1 as "Reef 1/11" under "Seaweed theme" with an
  "UPgrade" machine (`oracle/oracle_aquarium_shop.png`): an upgrade moves Waterweed N → N+1 for
  N+1's ITEM v70. The Basic Tank is not in the theme: AquaUpgradeReply 6 (AQUA_UP_INVALID_AQUA).
  This corrects the L1a spec's guess "Basic Tank → Waterweed 1".
- **A-L1B-04 Purchases.** At most 5 aquariums per character (ItemBuyReply 5 beyond). A purchase
  needs qty 1 and a name of 1..10 bytes not used by the character (the shop checks the same before
  sending: boxes 6 and 7). Refusals are ItemBuyReply statuses; the aquarium UI's waiting flag is
  only cleared by AquaAddNotify, so after a refusal the shop panel stays waiting (the client's own
  checks make refusals rare).
- **A-L1B-05 Status records.** AquaStatusReply lists every bag slot below the capacity, empty ones
  as fish id 0xFFFFFFFF (empties the slot), so a visit (AquaViewReply overwrites the bag)
  is undone by the next status. Record values: f18 = freshness, f1c = freshness_max (100), u20 =
  time the fish was exhibited, f24 = food, u28 = u29 = u2c = 0 (UI-only, meanings unknown). The
  ItemMoveReply of a fish move is followed by an AquaStatusReply because the reply handler copies
  the aquarium values of the source slot (keep-net slots have none).
- **A-L1B-06 Fish ageing.** Freshness 100 on entry, food 0. Each living fish eats 10 food per day;
  each day without food costs 10 freshness. Freshness 0 = dead (stays in the tank, never fed,
  cannot go back to the keep-net: the client offers only freshness > 0). Ageing is
  applied lazily to now on every access and is exact for any split of the time.
- **A-L1B-07 Water.** Pollution +5 per day up to 100; at ≥ 50 the hunger loss is doubled. A change
  costs 1000 ping (the text of box 0x67), status 0 when short (the reply has no ping status).
- **A-L1B-08 Feed.** The feed is bought with the request at ITEM v70 (5, 5, 10 ping); one unit of
  herbivore/carnivore feed = 1 food, mixed = 2, for every living fish (FISH.FOB has no diet field
  we know of), and the same amount of freshness back. Amounts above 999 or all 0: status 4. No
  living fish: status 0 and nothing is charged.
- **A-L1B-09 Social.** One recommendation per character per aquarium per UTC day (3 =
  ALREADYRECOMMEND); your own: 0. Week counters reset on Monday (UTC). Favourites: at most 10
  (status 4); adding an existing one or deleting a missing one answers 1 (the client stays waiting
  on any other status).
- **A-L1B-10 Ranking records.** {u32 rank, u32 key, i32 week recommends, i32 total recommends,
  name, owner (character name), i32 tank item}; empty rows are all zero. List 3 is written from
  ring position 0 oldest-first and `current` = count % 12, so the client reads newest first.
  FavoriteAquaListNotify uses the same record.
- **A-L1B-11 Visits by name.** AquaViewReq key 0 looks the first string up as a
  character name (its first aquarium in list order), then as an aquarium name, case-insensitive;
  the second string the same way.
- **A-L1B-12 Fish length limit (oracle).** The original aquarium screen says "The aquarium can
  accommodate fish as much as N Cm" and refuses a longer keep-net fish with "Fish greater than N
  Cm can not be put in this aquarium" (`oracle/oracle_aquarium_exhibit_too_long.png`), N = the
  tank's ITEM v54 (Basic Tank 30, Waterweed 1 10, ... Waterweed11 300). The world refuses the same
  move (ItemMoveReply 0) when a client skips that check.

## L3: bait collection and cooking

Rules and evidence: `docs/cooking_rules.md`. The numbers are in `data/world_rules.json` under "cooking".

### A-L3-01: The range checks use the position from MoveCompleteReq (A-O1-05)
The range checks need the player's position. The world records it from **MoveCompleteReq**
(arrival x, z) in O1's walking handlers (world_service.cpp, A-O1-05); before the first walk it is
the ZoneJoin spawn point. Code analysis agrees with O1's oracle frames: MoveReq (sender
call) writes the walk's start point first (z, height; the codec's
`to_*`) and the target second (`from_*`); MoveCompleteReq carries x,
z, height (the codec's `x`, `y`, `z`). L3 registers no move handlers of its own; L6 extends O1's.

### A-L3-02: Range checks: same shapes as the client, a small margin for the bait spot
Bait: the (x, z) must lie inside the bait model's world box, widened by
0.5 (`spot_margin`) because the server's position is the last one the client reported. The
world box is the box of the model's vertices times the object matrix, the same box R3 computes
(LeModel itself was not traced). Cooking: the tile attribute under (x, z) must be 401..499
(the move step's cooking flag, minus the blocked x00). Without map data (`WorldConfig.cook_maps`
empty) both checks are skipped.

### A-L3-03: Bait collection takes at least 12 s
Evidence: the client sends the finish after BC001 (20 frames) and BC002 four times (90 frames
each; loop). That is 380 frames at 30/s = 12.67 s, the same
on C01..C04. The world accepts a finish after 12.0 s. Earlier finishes, or a value other than
`time ^ key`, end with result 0 and no reward.

### A-L3-04: Unfinished sessions are dropped after 120 s
A collection or cooking with no Finish within `max_seconds` is forgotten. A cooked fish is
already gone (A-L3-07).

### A-L3-05: What the bait result byte means
CollectBaitFinishNotify +4 picks BC004/BC005/BC006 and sounds 0x20/0x1E/0x1F (case
0x2B). Chosen: 0 = nothing found, 1 = found, 2 = found something special. BC006 is the longest
clip. Weights 25/60/15.

### A-L3-06: What can be found
GAMEIN 0xB0 says "There are certain types of bait that can only be purchased". So some baits
are collectable, but the client names none. Chosen: result 1 draws a common worm (Earthworm,
Lugworm, Bluelugworm, Leech, Maggot; 2..8 units). Result 2 draws a root: Platycodon 0A001B,
Codonopsis 0A001C or Ginseng 0A001D (1..2 units). The roots are in no avatar shop, their buy
price is 0, and REWARDATA 11-13 also gives them as quest rewards.

### A-L3-07: Cooking outcome kinds and when the fish is used
StartCookingReply +5 is the kind the client gives its cooking frame (gauge target 65 /
95..99 / 100) and the avatar's (result clip BC004/5/6). Chosen: 0 burnt, 1 cooked, 2
cooked very well, weights 20/60/20, decided at Start. The client clears the keep-net slot on
reply 1, so the world removes the fish at Start as well.

### A-L3-08: The dish, and how it arrives
No cooking message carries an item. The four `Cook_00x` items (ITEM 11 00 01..04, REWARDATA
14-17 "Fish Soup S/L/F/R": +Power, +Luck, +Focus Power, +Focus Rate) are the dishes. Chosen:
dish = `dishes[fish id % 4]`, 1 for kind 1, 2 for kind 2, none for kind 0. The dish is sent
with **CollectBaitFinishReply** into the temporary inventory. Its handler is a generic
"reward record → temporary inventory" (nothing in it is bait-specific). The client already
blocks cooking while a reward is pending (GAMEIN 0x1C), and the temporary inventory's
"take" routes category 0x11 (food) on purpose. [I]

### A-L3-09: Cooking takes at least 8 / 12.5 / 15 s
Evidence: the ported gauge (`net::CookingGauge`) reaches 65 after 8.42 s, 95..99
after 13.28..15.18 s and 100 after 15.75 s at 60 fps (slower frame rates take longer). The world
accepts a finish after 8.0 / 12.5 / 15.0 s for kinds 0 / 1 / 2. A wrong `fish ^ key` or an early
finish is answered with kind 0 and no dish.

### A-L3-10: Food lives in bag 4 (agrees with A-L5-01)
moves a temporary-inventory item of category 0x11 into **bag 4**. A-W3-04 had put food
in container 7; L5 (A-L5-01) moved food and cash items to bag 4 in `home_container`, which now
agrees. `fits_container` additionally accepts the bag `temp_take_container` names, so a reward
always fits where the client's "take" puts it.

### A-L3-11: Container 8 and a pending reward across restarts
The world keeps the client's single temporary record as container 8 (one slot). It is saved as
`temp_item` and is not part of ItemListNotify (the client has no container 8 there). It can only
be moved out, into the bag `temp_take_container` names. At world entry a pending record is sent
again with CollectBaitFinishReply, so the pop-up comes back. The world starts no new collection
or cooking while it is pending (the client's own 0x1C rule). StartCookingNotify is also sent to
the cook (like the bait notify that must reach him); ignores the repeated state request.
## L6: other players and NPC fishers

Code and rules: `world/presence.*`, `world/presence_world.cpp`, `world/bots.*`,
`world/bot_rules.h`, `fl_network/handlers/presence_handlers.*`; numbers in
`data/world_rules.json` "bots"; summary `docs/server_rules.md` §13.

### A-L6-01: Bots are deterministic per map
One SplitMix64 generator per map, seeded from `--seed` and the map index, advanced only by that
map's bots, with the world's frame time. The player's W4 generator is separate, so bots do not
change the player's fish (the W4 golden hashes are unchanged). `world.bots_deterministic` checks
that the same seed gives the same bytes and another seed other bytes.

### A-L6-02: How many bots, where
5 on The Sanctuary, 4 on maps 1-4, 3 on maps 5-9, none on the Tournament map (L4). Our choice;
the original population is unknown. Bots take at least the map's level (A-W2-06) and respect
the chair level gate.

### A-L6-03: Bot identity
Object ids from 50000 up (players are 1000 + character id); a bot that leaves is replaced by a
new id. Names from a list of ASCII names (2..12 bytes, A-W2-08), then numbered. Avatar 1..4 at
random; grade 1; equipment = the W3 starter kit worn (rod 08 0S 01 of the bot's avatar, bait,
float, hook).

### A-L6-04: Unknown or unused fields we fill
AddPCNotify: the second float triple (not read) carries the walk target
(or the position), "Move Type" is the walk mode while walking else 0, is 0.
FightingFinishNotify's float (not read) is the fish length. FishUpNotify UI argument:
2 (the original picks 1 or 2 from two MainGame-proc flags we do not have). No MoveOKReply /
MoveErrorReply is sent (empty handler; the original client walks without them).

### A-L6-05: Chairs: players first
Bots never take the `keep_free_near_spawn` (4) chairs nearest the spawn point, never a chair
within 0.5 of the player's walk target, and give up a chair they are still walking to when the
player asks for it (TakeChairReq). A seated bot's chair is refused to the player like any taken
seat (TakeChairReply 0, A-W4-01). This keeps arriving players (and the W4 scenarios) from finding
every near chair taken.

### A-L6-06: Where a bot's cork lands
Along the chair's look direction (FlmChair::look) rotated by an aim in +-0.61 rad (the client's
clamp), 6..14 units out; moved further (2 units at a time, up to the W4 limit of 60)
until the terrain there is below the mean height of the map's water vertices.

### A-L6-07: Bot timing
Standing 1..4 s before choosing a chair, 2..6 s seated before a cast, 0.3..1.5 s to strike, a fight
of 4 s + 0.12 s per cm (5..25 s), 5..8 s after a catch, 3..5 s after a lost fight, 1.5..3 s after a
miss, 3..8 casts per chair, 25% leave after rising, a replacement 20..60 s later, 90 s simulated
before the player's first entry, one arrival per 40 s. Only the walk speed (3.191), the
float-bob period (15 +- 2 s, 30%) and the cast styles are the client's. An
empty bite pool makes the bot reel in after 20 s (motion 0x11).

### A-L6-08: Bot skill
Strike success 85%, fights won 85%. Our numbers; bots do not run the tension system.

### A-L6-09: FishUpNotify
Sent to the zone (not to the catcher's own client) for a catch whose size factor (A-W4-05) is at
least 0.95. The original's threshold is unknown; the handler only shows the notice.

### A-L6-10: Scenarios run without bots
`fc_add_scenario` and `scripts/verify.sh` pass `--no-bots` unless a scenario passes `--bots`
(the last switch wins), so scenarios that wait for BiteFishNotify, RiseChairNotify or
FishingReadyNotify see only the player's (the bots' notifies use the same messages). The game
itself runs with the rules' `bots.enabled` (true).

### A-L6-11: Report corrections (from code)
Report 03 rows: PCStateNotify's i16 is the seat and its u32/f32 the fish id and size
RiseChairNotify's u8 is the chair number, not a flag; MoveReq/MoveNotify/MoveComplete*/
AddPCNotify positions are (x, z, height) and MoveReq's first triple is the current position
(sender). BiteFishNotify and FishingReadyNotify go to every client in the zone (their
handlers act on other avatars too).


## G3: the zone (map, avatar, camera, walking, chairs; `docs/main_game.md`)

- **A-G3-01 (as A-W2-08).** The in-game avatar's CHARACTER row is the character's slot
  (ZoneJoinReply slot - 1), like the character-select preview. The argument of the
  player object's model build was lost by the
  stores the same value.
- **A-G3-02 (reduced).** MainGame is a view-mode machine (draws the
  zone only in mode 4). We model one case: while a shop page is open (set mode
  1, sets 4 back) the zone is not drawn. Other modes were not traced.
- **A-G3-03 (determinism).** S1's running "look around" seeds with `srand(time(NULL))`;
  we draw from the avatar's own MsvcRand seeded with `--seed` so runs repeat. Same 47 % and 7 +- 2 s.
- **A-G3-04 (reading of the callers).** The in-game avatar animates through FLBaseAvatar
  which does not fall back to SM000 when a clip stops (that is FLBasicBaseAvatar
  the preview avatars); the FSM picks the next clip itself (S2: CA001 -> PB000).
  `BaseAvatar::set_idle_fallback(false)`.
- **A-G3-05 (scope).** Pick lists: the chairs and height meshes of LeHMap's per-frame role lists
  (objects drawn in the last frame, R3's `visible`). The bait-spot / NPC, bait-name
  object and cooking-tile picks and their cursors (2/4/6/8) belong to
  the collection / cooking / NPC lanes and are not ported; (a chair-click refusal,
  text 0x87) is taken as 0.
- **A-G3-06 (code + oracle evidence).** RiseChairNotify's byte is the SEAT: passes it to
  which returns the chair whose seat number equals it, and the avatar stands on
  that chair's matrix turned by 180 degrees. W4 sent 0; in O1's night run the original
  client sat on seat 1 and stood up on seat 0 (`oracle_sanctuary_risen_night.png`). The world now
  sends the seat (world/fishing.cpp `on_rise_chair`).
- **A-G3-07 (test tool).** The `chair <n>` probe clicks a pixel near the chair's projected
  bounding-sphere centre that resolves to that chair (first-in-list rule) and that no UI
  control covers (the UI would take the click); none -> "off screen".
- **A-G3-08 (order).** The avatar pass draws the body with its attachments, then the PickedChair
  marker, after the objects and before the water (avatar
  per avatar). The per-avatar stage-1 lamp/shadow projection
  is X1's (done: the lamp light, `fl_sfx/street_lamp_fx.*`; the shadow pass is FLTerrain's
  `fl_sfx/shadow_texture.*`).
- **A-G3-09 (input).** WM_LBUTTONDBLCLK (0x203, message 4 again) is not generated: our window input
  has no double-click message for the proc; the wheel gives message 2 with the DirectInput delta.
- **A-G3-10 (gates).** The UI flags / 20 / 24 that gate
  are read as "a modal box is up" (A-U1-02); FLApp is taken as true
  in state 7.
- **A-G3-11 (not shown).** FLMouse's hardware cursor images (CURSOR_000..009.BMP
  blinking pairs) are not shown; the cursor id is kept (`/avatar/cursor`).
  The name tag over the avatar (name + level emblem) is not drawn in G3.
- **A-G3-12 (comparison).** The oracle's risen picture was taken after the operator turned the
  camera; the yaw (74 degrees) was found by matching renders at 4-degree steps and is applied in
  `g3_walk_sit_sanctuary.fcs` as a 296 px right-drag (0.00437 rad/px). The other O1 in-zone
  captures need no alignment (camera yaw 0, same spawn or seat).
## LUI: the world-side windows (quests, cooking, cash; `docs/lui.md`)

- **A-LUI-01 Kinyo / Sena price 7,700 (evidence).** FlCCharKinyoFrame's OnShow prints the
  price 0x1E14 = 7,700 and the rest as cash - 0x1E14, and the frame art reads "금액: 7,700원". The
  world's `cash_shop.character_unlocks` price changes from 3,000 (A-L5-06) to 7,700, so the frame
  and the charge agree. Sena (offline extension) costs the same.
- **A-LUI-02 Create slots 3 / 4.** The shipped click handler has no case for slot
  buttons 3 / 4 (A-G2-01). LUI picks Kinyo (avatar 3) with button 3 and Sena (avatar 4) with
  button 4, showing their "selected" portrait frames 5 / 7 of "charac select1" (the art marks
  Kinyo "유료", paid) while picked and "Ready" (8) otherwise, so the unpicked screen stays the
  shipped one (`u1_charcreate` unchanged). Create on a locked avatar takes the original's index-2
  branch (CashRefreshGameClientReq + box 0xE3); an unlocked one opens the normal name window. Sena
  sends CashItemBuyGameClientReq with avatar byte 4 and Kinyo's key 0x140001.
- **A-LUI-03 Quest "success" picture.** FLCQuestFrame's static 2 ("q sucess") has no writer in
  the traced code; it is shown in mode 3 (Complete enabled). Static 1 ("q time out") is mode 4
- **A-LUI-04 Quest window parts not ported.** The reward tooltip (0x2082136 with the
  REWARDATA text at the cursor), the time window FLCQuestTime (0x2082152) and the quest NPC's talk
- **A-LUI-05 CRT rand() draws.** The temporary inventory's next show position ((rand % 20 + 15) *
  10, (rand % 20 + 10) * 10 after srand(time)), the CollectBaitStartReq value
  the lucky-box token (rand % 10000) and the cooking target of kind 1 (95 + rand % 5,
  come from MsvcRand generators seeded with `--seed`, so runs repeat.
- **A-LUI-06 Bait gauge.** two ftol operands are not known. The bar shows
  done / total x 100 of the BC002 loops (avatar counting 4 -> 0) and the worm rides at the
  bar's end; the worm blinks between its two frames every 0.5 s.
- **A-LUI-07 Cash shop body.** The avatar radios (6..9), the turn buttons (17..19), "Restore" (16)
  and the try-on of a clicked offer (the 3D shop body) are inert, and the
  offer frames' try-on badge (ItemBG image 1) is not drawn. The second
  line of an offer's text is always empty: prints the character name into a buffer it
  never uses and formats an empty string object instead; the oracle run lui2 shows no
  name (evidence).
- **A-LUI-08 Activity states while standing.** The fishing core (GCORE) runs S10 / S11 while the
  avatar stands (`MyAvatar::start_activity`). As in the original, S10 stays current with the idle
  clip after its result clip, so clicking the spot again without walking does nothing
  only requests S1 for a real walk); a new activity request passes the core through S0 first.
  (busy) is the core's busy flag during the activity.
- **A-LUI-09 Not drawn.** The collection marker (at the bait spot's matrix) and
  the cursor images (A-G3-11; the cursor id is kept: 2 bait, 4 cooking tile, 6 quest NPC, 8 repair).
- **A-LUI-10 Sounds.** The core's sound events of S10 / S11 (0x1D, 0x1E..0x20) play through G4a's
  event handling; the cooking frame's own loop / finish sounds (0x17..0x19
  0x1A..0x1C) are not played yet. The gauge timing does not depend on them.
- **A-LUI-11 Discard.** "Discard" (command 3) sends ItemDropReq and clears the
  client record; the world has no ItemDropReq rule yet, so the record comes back at the next world
  entry (A-L3-11).
- **A-LUI-12 Keep-net cooking press.** runs the cooking gate for its event 1 on a fish
  frame; with G5UI's slot events (A-G5U-01) that is the right press.
- **A-LUI-13 Test-only rules and picks.** `tests/scenarios/lui_rules.py` moves The Sanctuary's
  spawn next to the quest NPC / bait spot and (quest run only) makes Pale Chub the only fish; the
  scenario command `pick` clicks a pixel that the main game's picks resolve to the object.
- **A-LUI-14 System lines in the chat window.** ClientSession's `system_chat` / `chat_line`
  reach the HUD chat window (`GameInControl::system_line`) through LUI's glue,
  or G4b's hook when the glue is not there (one route, no double lines); a GAMEIN line that L5's
  handlers send through both is shown once.
- **A-LUI-15 Rename window placement.** toggles: with popup 6 already loaded it HIDES
  0x2083802; otherwise it loads popup 6 (GameInUIPopUp.mpd) and shows the window centred
  (align 0: (386, 211)). The Apply button sends only while the check mark is not the
  "taken" frame (case 6 reads the mark's frame).
- **A-LUI-16 S10's gauge message.** FLCBaitCollectionFrame (0x2012142) reaches FL2DUI::Broadcast
  through G4b's rule for the core's UI events (only are panel addresses, A-G4B-08).
- **A-LUI-17 List selection picture.** MListBox's MPD reference 0x2070030 ("... push" /
  "... choose") is drawn behind the selected row at its top-left (0x2070040, "... over", the
  hovered row, is not drawn). The quest list of the oracle run lui2 shows the picture on the
  clicked row; the drawing code of MListBox was not traced. It also applies to L4's tournament lists.
- **A-LUI-18 Cash shop radios.** The release of a check/radio only sets the hover
  states and the MRadioButton class overrides no behaviour (differ in
  the clone slot only), so a click leaves no radio of FlCCashShop_Frame checked; the frame draws
  the current tab pushed every frame. The radio-group rule A-U1-04 stays for the other
  screens. After a BUY click the original shows that BUY Normal although the cursor stays on it
  (our hover rule draws Over; the oracle check masks it).
- **A-LUI-19 Panel order.** FL2DUI's render draws the sub UI (Quest.mpd)
  before the state manager, so the HUD (chat window) covers the quest windows and the portrait as
  in the oracle run. A frame's first show after a hide
  case 1 moves it to the end of its parent's list: the last shown frame is on top (the
  quest frame over the portrait). Our port applies the move before the page's next draw.
- **A-LUI-20 HUD Quest button and speech types.** case 0x18 hides the quest frame when it
  is up, else shows it, then shows Give up, hides Complete and sets the quest box to type 2 ("Go
  catch 3 Pale Chubs!", evidence: oracle run lui2): the hand-in is only through the quest NPC. The
  panel's OnShow tail (types 3 "not done" / 4 "done") runs only while the portrait flag
  is set; shows the frame before the portrait, so an NPC talk after the portrait
  was hidden shows type 1 (the offer speech) with Complete.
- **A-LUI-21 Minimap in the shops.** MainGame draws the minimap image with the zone view; with the
  Ping or Cash shop page open it is not drawn (oracle_shop.png, run lui2).
- **A-LUI-22 Quest portrait bulb.** FLCPelikan's draw flips static 1 (the bulb) every
  0.5 s of wall time with one timer for the game; ours counts frame time while the portrait is
  shown, so captures show it on or off by timing (the oracle check does not compare the portrait).

## G4a: fishing part 1 in the real game (`docs/fishing.md` "G4a")

- **A-G4A-01 (seam).** (Joined: `docs/fight.md` section 4 - is the minimap and
  the cork window frame.) G4a stops at the StrikeFishReply that enters S6. The HUD panels the core
  only broadcasts (cork mini window UI 0x2082130 / panel with CORKMINIWINDOW.TGA and its
  hint box, the bite cue (values 0..3), the boss panel) are G4b's; the
  oracle comparison masks the cork window.
- **A-G4A-02 (bait folder).** The bait model is loaded from `Models\Item\Bait\` (path table
  not read from the exe's data): the ITEM names `Bait_00x.i3d` exist only there.
- **A-G4A-03 (cork row).** key byte 2 of the float (reads record +6); the
  Cork_Ani number = CORK.FOB pair[row - 1].first. Wearing another float during a session
  re-creates the model, but the core keeps the cork row it was created with (its config is fixed).
- **A-G4A-04 (time).** `FrameInput::wall_time` (the original's srand(time(NULL)) in S3/S6) is the
  app's elapsed seconds, so fixed-step runs repeat.
- **A-G4A-05 (not drawn yet).** kTip (guide popup) and kAnnounce
  an EFFECT.FOB effect, FL_SFX phase X1 are logged ("Fishing tip n" / "Fishing effect n"); kHint,
  kFishState, kAvatarStep and line modes 3/4 (the fish position, `FishingVisuals::fish_position`)
  are G4b's (done in the join: `docs/fight.md` section 4, A-G4B-10; kAnnounce's screen-space effects
  are G4b's SpriteEffects). The rod trail of line mode 1 (the .ref data) is X1's
  (done: `fl_sfx/rod_trace.*`, docs/effects.md).
- **A-G4A-06 (chemilight).** The chemilight on the cork (FLLight at the cork's
  "Dummy-Chemi") is not drawn; its count (`chemilight_count()`) still decides whether the cork is
  hidden at night.
- **A-G4A-07 (texture cache).** The original has one texture manager whose colour-key flag LoadMap
  leaves at the last map model's before the player object (CastingPt, cork, bait) is loaded.
  Our map and avatar models use two caches; MainGame Init copies the map cache's flag into the
  avatar cache after LoadMap. Without it the C02 "KC_" body (character select) left the flag on and
  the cast cursor was colour keyed and failed the 0xB0 alpha test (invisible).
- **A-G4A-08 (tests).** The G4a scenarios pin the bite delay to 12 s (`bite_delay_s` [12, 12]) so
  the cork has landed (6 s) and floats when the bite comes; the O1 runs had 5..7 s (the bite then
  interrupts the cast clip, which the port also handles).
- **A-G4A-09 (GCORE fixes).** `enter_seated()` resets the aim angle; the
  StrikeFishReply sound is SFX 0xC, now `Ev::kSfx` instead of kFightSound.
- **A-G4A-10 (frames.log).** Every run writes `<profile>/frames.log` (each message sent or
  received, body bytes) so runs can be compared with the O1 frame logs.

## L6c: other avatars in our client (`docs/server_rules.md` §13.5, `fl_objects/other_avatar.*`)

- **A-L6C-01 (one object, two views).** The original's handlers call virtual functions on the
  same FLOtherAvatar the MainGame updates every frame. We keep L6's handler record
  (`net::OtherAvatars`, /client/others) and let each handler notify the MainGame's frame-updated
  object (`OtherAvatars::on_event`, `fl_main/other_avatars_view.*`), which runs the same virtual
  call. The object's live position is written back into the record every frame, so the
  handlers' distance tests (MoveNotify 1e-4, MoveCompleteNotify 0.3) see what the original sees.
  The record's own "turn and sit at once" shortcut of TakeChairNotify (L6) stays as it was; the
  object turns at 9.42 rad/s and sits when the turn ends.
- **A-L6C-02 (kinds 4 and 5).** AddPC kinds 4/5 (CHARACTER C05/C06) have no models
  (`kCharacterEnabled`); the object gets the model of kind 3. The world never sends them.
- **A-L6C-03 (no FLFish yet).** The fish on the line (FLFish, G4b) does not exist for other
  avatars: in line modes 3/4 the line ends at the cast point (ThrowCork x, -0.2, z) instead of
  the fish [since the G4b join the line ends at FishingVisuals' FLFish position like the
  local avatar's: the cork's last position, risen to -0.4; no fish model];
  the cork's bite clips chosen (state 4, clip 0xF) are not played;
  the boss-fish placement of state 6 begin (fish 0x5E) is skipped.
- **A-L6C-04 (fish direction and size class).** States 5/6 pick the fight clips 0x14/0x16/0x18
  by the fish's swim direction and state 8 its show clip by the fish's size class
  (FLFish); without FLFish both are 1 (PF101 / PL101). FightingMotionTrade 0x14..0x1B still
  plays the relayed clip, as does.
- **A-L6C-05 (random clips).** State 8's clip choice (`rand() % 3`) uses a
  per-object MSVC generator seeded with `--seed` xor the object id (the original's global rand).
- **A-L6C-06 (cork, bait, line: G4a's FishingVisuals).** Each other avatar owns one
  `fl_objects/fishing_visuals.*` (G4a; it was written while G4a was open behind a small interim
  interface, then switched to G4a's class when G4a reached main). The float / bait come from the
  AddPC equipment slots 11 / 10, the parts, the CKWAVE ring from state 3's begin /
  end, the cast world from `BaseAvatar::set_cast_world` while the cork has landed; other
  avatars hold no chemilight (the night rule hides the cork). The cast cursor stays hidden.
- **A-L6C-07 (name tag look).** The font is created like D3DXCreateFontA: height 12,
  DEFAULT_CHARSET, face "굴림체" given as the cp949 bytes read through the ANSI code page, so the
  same GDI substitution happens as for the original on this machine (the oracle's glyphs match
  pixel for pixel). The emblem quads are drawn with the scene's LINEAR sampler (no
  sampler state is set there); LINEAR matches the oracle best (level emblem RMSE 10.5, against 23
  point-sampled and 31 as a blended sprite).
- **A-L6C-08 (name tag order).** The original draws each tag inside the avatar pass (before the
  water); we draw all tags after the world (after G4b's fight HUD and effects, before the cork
  mini window), texts first, then the emblems. A tag over water is
  therefore not tinted by it. ("in view") is "in front of the camera" here.
- **A-L6C-09 (oracle alignment of l6c_bots).** The O1 run behind `oracle_bots.png` walked to
  (46.07, 84.48) and turned the camera without a message. Our scenario clicks the ground at
  (374, 389) (arrives at 46.22, 84.50) and right-drags 634 px: the drag was chosen by the whole
  picture's RMSE (600 px: 24.8, 634 px: 20.7, 646 px: 22.8); the map viewer alone puts the yaw at
  150 degrees. The bots use the O1 run's rules (`rules_l6_oracle_near.json`: prewarm 30 s, a bot
  every 12 s, the nearest chair, nobody leaves) and the same world, so the same bots arrive with
  the same names, levels, seats and casts; their clip phase at the shot differs. The test rules
  also lower `fishup_min_factor` to 0.7 so a FishUpNotify comes within the run. Remaining
  differences: the umbrella's and the avatars' shadows (not drawn by R3), texture filtering.
- **A-L6C-10 (left out).** The FishUp panel (FlCFishRelayPannel) stays up until the next
  message (its own hide timer is not ported); the boss-win UI is not shown (bots never
  catch fish 0x5E: `allow_boss` false); the cooking-area render (cookers instead of the
  rod) and the chat balloon of the tag are not ported; the jump state 7 plays its two
  clips only.
- **A-L6C-11 (waiting for a fight).** `l6c_bots.fcs` uses G4a's `waitworld <timeout> <pointer>
  <op> <value>` on `/avatar/others/fighting` (`waitmsg` counts messages from the start of the
  run, so it cannot wait for "the next fight".

## L4: tournaments against bots (`docs/tournament_rules.md`)

### A-L4-01: Where tournaments happen
TMT* requests are answered only on the maps of `tournament.maps` (default [10], TXTDATA ;MapName 10
"TournamentMap"). The client itself opens the room list on any map (T key, has no map
check); on other maps the world answers an empty TMTListNotify and refuses create/join.

### A-L4-02: The hosted room
No server code survives that says who creates rooms. So that the player always has a tournament to
join, the world creates one bot-owned room per tournament map on the first visit ("Let's get
fishin'!" = ;TournamentName 0, mode 1, 5 min, 5 users, 100 ping, no limit, 3 bots; all rule
values), announces it with TMTCreateNotify, and starts it `host_start_delay_s` (5 s) after all
members are ready.

### A-L4-03: Bots in the player's room
A room the player creates gets `bots_join_player_room` (2) bots, one every 3..8 s, each ready 2..5 s
after joining (TMTJoinNotify, TMTReadyNotify). They never leave unless kicked.

### A-L4-04: Bot participants
Names from `bot_names` (suffixed after the list), level 1..15 and grade 1..4 drawn from the world
generator, avatar 1..4. They are L6 NPC fishers enlisted on the map (`BotDirector::enlist`), also
when `--no-bots` turns the ambient fishers off; without map data a member exists but cannot catch.

### A-L4-05: Tournament length
A room lasts minutes x `seconds_per_minute` (60) of world time. Tests and the oracle shorten it
(24, 12, 6 s); the client's clock (display only) still counts real minutes then.

### A-L4-06: Fee, pot and prizes
The fee is taken at the start (GAMEIN 0x2C says quitting loses it); bots pay a virtual fee. Pot = fee
x participants. Place k gets `prize_shares[k]` (0.5, 0.3, 0.2) of the pot, normalised over the paid
places (min of participants, shares and members with a catch); the rest of the rounding goes to the
winner. Nobody caught anything: everyone gets the fee back. Prizes are ping only; tournaments do
not raise the grade here (report 03 mentions grade from tournaments, no amount is known).

### A-L4-07: Level-limit field
TMTJoinReply / TMTReviewReply go into room as a char with -1 -> 9, and the
client's own create path stores the panel index there; so the world sends the index (limit / 10 -
1, -1 = none) and not the level that TMTCreateReq carries.

### A-L4-08: Ties
Equal scores keep the join order (world: stable sort). The original client sorts with qsort, which
is not stable; its comparators return -1 for equal values.

### A-L4-09: TMTModifyRelay
No client code builds TMTModifyRelay as a request (its constructor is only the prototype
registered), so room settings never change after creation; a stray one is logged and
ignored. The client handler is ported anyway (it stores the room size as an index 0..5).

### A-L4-10: Client parts not ported
check that no avatar of a ranked row still plays a rank effect (the effect list)
is not done; MainGame (the NPC shop's buy/sell tab is open) are
the `TmtClient::shop_open` field (L4c: set while the shop page is up); read by TMTOwnerNotify
is FLTournament (the ranking frame is up, L4c), not an avatar field
switches the chat tab (L4c: the tab follows, A-L4C-07). Room
is sent as 1, the value the client's create path stores; its meaning is unknown.

## G4b: the fight, finish, result (`docs/fight.md`)

- **A-G4B-01 (lost fight status, coordinator decision).** A normal lost fight (line HP drained,
  the fish got away, a give-up) is FightingFinishReply **0**: the client stays seated
  skips its switch for 0: fight reset, sounds, LOSE effect 0x0D, no error line. Status
  **2** (stand up through S7, effect 0x18, fish-god count frame 0x2082150 hidden) only when the rod
  breaks: a lost fight wears the rod by `items.rod_wear_per_lost_fight` (1) and answers 2 when that
  takes the durability to 0 (`world.fishing_rod_breaks`). O1's world answered 2 for every loss,
  so `oracle_pangaea_lost.png` (avatar knocked down) is the rod-break picture now.
- **A-G4B-02 ("lost panel").** There is no lost panel: 0x2082150 is FLCFGCountFrame (the fish-god
  timer, tag 02082150 in GameInUI.mpd) and HIDES it (argument 1). What the player sees on a
  loss is the avatar's lost clip 0x1A and the LOSE.I2E effect (EFFECT row 0x0D). The reward popup
  0x2082104 is FLCTemporaryInven_Frame (a bonus item); W4 never sends a reward item, so it stays
  unshown (its content is not ported).
- **A-G4B-03 (effect ids).** plays EFFECT.FOB row `id` (0-based): 0x0A FIGHTING,
  0x0C WIN, 0x0D LOSE, 0x18 STEAL, 0x19 FIG_CRI, 0x2C..0x2F COMBO / COMBO_NUM, 0x30..0x32 M_GREAT /
  GOOD / BAD - every name matches its call site. Only screen-space sprite effects (I2E
  EFFECT) are drawn here; world-space and avatar-attached ones are X1's
  (logged "not drawn"). Effect frames are timed with the frame time, not QPC.
- **A-G4B-04 (not ported).** The '1' key's critical hit (the user gee is spent, the tier is
  logged), the fish skill at 100 fish gee (logged; boss effect lists, A-GC-07), the fish
  viewer's recent-catch icons (FlCRecentFishPannel 0x2082102 + the catch list) and the S8
  fish in the hands (FLFish): **ported by FIX3** (A-FIX3-01..09; the
  original draws no fish model on the hook, A-FIX3-07). The hooked fish's swim, its FGTWAVE rings
  and FIGHTPTC burst are G4c's (A-G4C-02).
- **A-G4B-05 (sounds).** DirectSound's Play on a buffer that still plays changes nothing; the fight
  code calls Play every frame for loops (danger 0x15, fight sounds 0, 2, 4, 0xE), so the MainGame glue
  asks `SoundHook::effect_playing / fighting_playing` and keeps the started loops until their stop.
- **A-G4B-06 (debug path).** `front fish core cast` sets the cast point 5 units in front of the
  seated avatar (kept over the cast cursor's point until stand-up) and clicks, and
  `front fish core hook` makes the strike detector hook the next bite
  (`FishingCore::debug_force_hook`, result 2). Every message is still the real one
  (StrikeFishTrade 1 to a pending bite). Since the join with G4a this is only the extra test
  `g4b_debug_fight`; `g4b_catch` / `g4b_lose` use the real aim, cast and Space strike.
- **A-G4B-07 (control scheme).** comes from the registry value bUsePoll
  0 or 2 and the options page (0 or 1); the rewrite keeps GCORE's 0 (keyboard + mouse
  buttons) until L9's options, and `front fish core scheme 1` switches to the mouse circles.
- **A-G4B-08 (G3 UI filter).** G3's MainGameProc forwarded only UI messages below, which
  dropped every GameInUI class tag (0x2082xxx). Only the panel addresses are
  skipped now, so S6/S8's 0x2082134 / 0x2082151 / 0x2082155 / 0x2082102 / 0x2082130 reach the HUD.
- **A-G4B-09 (cork mini window).** FLCorkWindow (`fl_objects/cork_window.*`) follows
  (`docs/fight.md` section 4). Choices: (a) the cork model's (half its height, set
  by the model loader, not traced) is half the y extent of the cork's drawn bounds, taken once per
  model (our Cork_001 with its line: 0.586); (b) the backdrop sets TEXCOORDINDEX 0 / no texture
  transform, because our water pass leaves camera-space texgen on stage 0 (whether the original's
  restores it was not traced); (c) dragging the frame (clamps x 60..888, y
  20..446, moves the view) is not ported: the window stays /64's default
  (0x2E0, 0x70); (d) the chemilight on the cork stays out (A-G4A-06). Open difference:
  in our 3D view the backdrop ends 55 % down and the rest is the clear colour (black), while the O1
  capture shows water to the bottom of the window. The camera (RotX(-40) x cast world, eye 1.0
  away, LookAtLH), the projection and the backdrop corners (local (+-0.5, 0.7 / 0.1,
  -0.9), y = -0.2 + 0.6 / - 0.8) were checked twice against the original code
  the cork sits at the same place in both pictures. Cause found in G4c: the water
  plane drawn on the window (A-G4C-01); dragging is ported (A-G4C-04).
- **A-G4B-10 (join with G4a).** One reader per input: the proc reads the "pressed" keys and copies
  the player's stats (the key-up latch is consumed by the first read, so G4b's copy was removed);
  the fight bank loads once at S6 begin. The fishing hints act on the guide
  object (COMDAT-folded setters shared with the tension system) and are recorded and
  logged, not drawn (guide lane, like kTip). The S7 step uses the walk's ground test (no height mesh
  and blocked tile -> no move) and does not change y, as.

## G4c: fishing visual polish (`docs/fishing.md` "G4c", `docs/fight.md` section 4)

- **A-G4C-01 (cork window water, root cause of A-G4B-09's black bottom).** FLCorkWindow's render
  with the window itself after the
  backdrop: the window derives from the 2D/3D object base ctor new object in
  whose 3D branch draws the quad that builds: a 0.54 x 0.4
  horizontal water plane at y -0.2 around the cork, uv (0,1) (0,0) (0.4,1) (0.4,0), the water
  frame, depth-tested after the cork (it hides the submerged cork and line). The camera,
  projection and backdrop were right; the plane was missing. Ported as
  `cork_window_water_plane()`; region RMSE vs oracle_pangaea_cast.png 39.59 -> 10.94.
- **A-G4C-02 (the swim's scope).** `FishSwim` ports FLFish's hooked state for the normal fish
  (motion). The boss circle (motion 1, around MainGame) and
  fish 94's frame branch are the boss lane (A-GC-07); the tutorial hints at the end of
  are L7's. The CRT rand() (srand(time(0))
  at every level roll) is one MsvcRand per FishSwim, re-seeded with `FrameInput::wall_time`
  (A-G4A-04); the original shares the CRT state with the rest of the client. The FIGHTPTC burst
  is simulated headless (`sfx::ParticleSystem`, kBasic; the shipped files loop with
  duration 0, so a burst runs until the hooked state ends) and exposed as
  `FishingVisuals::fight_particles()`; drawing it is X1's.
  Only the local avatar enters the hooked state (other avatars' FLFish states come from no
  message here; their line ends rise as before, A-L6C-03).
- **A-G4C-03 (alarm clock).** LeCAlarm (LeCommon.dll `Alarm()`: one shot with count 0, re-armed
  with the current on the next frame) measures QueryPerformanceCounter; the port
  sums the frame times, so fixed-step runs repeat.
- **A-G4C-04 (frame drag).** The cork window frame's MPD flags are 5 (visible | 4 = movable); the
  MLib MFrame mouse code (down: capture + grab point, move: position + (point -
  grab), release when the left button is up) is ported on `CorkWindowFramePanel` only (no general
  MFrame drag in the UI framework yet); (activate) is not needed with
  one frame. /64 is `CorkWindowFramePanel::saved_pos()` (process-wide, like the
  original's global), set every draw (clamped x 60..888, y 20..446) and used by the
  next show, FLCorkWindow's creation and its hide.
- **A-G4C-05 (test fish).** `g4c_swim` pins Pangaea's pool to fish 89 with size factor >= 0.9
  (`test_out/g4c/rules_fish89.json`) so the level rolls (rank 10: 10 or 8) start bursts; the
  g4b_catch Perch (rank 2) rolls 2 or 0 and only sways 0.3 x 0.15 units.

## L1c: the aquarium screens (docs/aquarium_ui.md)

- **A-L1C-01 (oracle evidence) Text layout.** MEditBox's multi-line wrap breaks at the character
  that no longer fits: the original box 0x4D reads "Fish greater than  30  Cm can not be p" /
  "ut in this aquarium" (`oracle/oracle_aquarium_exhibit.png`); the disconnect box of
  `step4_fresh.png` still breaks before "server." (its "s" does not fit). The aquarium's list
  boxes draw each cell left aligned at the column's first field, vertically centred (rounded down),
  clipped to the second field: MColumnInfo [x, right edge, ...] — not U1's [x, width, DT_ flags]
  guess (A-U1-06), which centred "Pale Chub" and right-aligned "Basic aquarium" off the list.
- **A-L1C-02 (code + oracle) Hidden at start.** AquaSelect: the notice bar (0x2083003) is not in
  show list; the "no light" frames 0x90..0x9A hide at OnInit and only a
  capacity of exactly 10 or 20 known at OnInit shows them. AquaShop: Purchase / OK /
  Cancel, the name box and Upgrade / OK / Cancel hide at OnInit; every machine picture is at
  frame 0, the box animation at frame 2 (the ctor's table {2, 0, 1, 2, 2}).
- **A-L1C-03 (choice) Page slots.** The original loads every aquarium page into page slot 1 and
  keeps the replaced page object alive (keeps it at +8); a visited aquarium's tank view
  opened over the public room (also slot 1) goes to slot 4 here. Exit from the tank view = back
  (is not covered; it returns to the page underneath).
- **A-L1C-04 (traced by L11) Capture place.** The fish data's "Capture place" is TXTDATA ;MapName
  [keep-net] (reads prints of it): the map of the
  catch (A-L11-01). The panel now shows it.
- **A-L1C-05 (choice) Formatted texts.** Box 1000: STRINGDATA 9 for the Basic aquarium, else
  "<STRINGDATA 10><name>?"; box 0x3E9: "<STRINGDATA 11> <price> <STRINGDATA 12>?" (the format
  strings are not visible). Box 0x4D is "%s %d %s" exactly. The shop's sale
  text is ITEM v74.
- **A-L1C-06 (not ported).** Visit by name (Exhibit_Top button 2), the favourites'
  delete ticks (op 0), the abuse-word check of aquarium names (any non-empty
  name passes, the world checks length and uniqueness), the system menu's options (map move: FIX2), the
  AVI recorder (REC, LeAviVFW: dropped by the plan), mouse picking of fish and the fish-following
  cameras (the camera arrows step through the AQU presets).
- **A-L1C-07 (oracle evidence) Tank-view bar.** The view arrows around the camera picture (0x11 /
  0x12) and the fish-condition button (0x18) of FLCAqua_Main_Lower are not on the original's bar
  (`oracle_aquarium_tank.png`): hidden at OnInit. The address / recommendation boxes and the
  favourite / recommend buttons of FLCAqua_Main_Functional show only while visiting.
- **A-L1C-08 (choice + oracle) Room drawing.** The caustics: stage 1 takes the reflect
  ITF through the form's matrix, which is built from the top-down light view
  (eye (0, 10, 0), ortho -1..1); the exact product was not traced: here
  uv = (x, -z) / 2 + 0.5 in world space (the brightness of the sand and plants then matches the
  oracle to within 1 level). Walls: the four quads of the n = 4 builder (rooms with six
  walls use the same rule); "front" = the wall's outward side faces the camera. Particles: camera-
  facing quads of the PTC point size, additive (the original draws D3D point sprites).

## X1: effects in the 3D world (`docs/effects.md`, `fl_sfx/`)

- **A-X1-01 (guess) Effect anchor.** case 0 (every world EFFECT.FOB row has)
  adds to the avatar world's y: the world y of the node matrix builds from body
  node (it carries the avatar's head attachment, container). Which dummy names
  was not traced; the Dum_Hair node of the current pose stands for it. The original adds the
  node's WORLD y to the world y (an avatar standing higher gets the effect higher still); kept.
- **A-X1-02 (equivalent) Timers.** FLSpriteEffect times its frames with QueryPerformanceCounter
  FLFish uses a LeCAlarm; both run on the frame time here (fixed-step
  runs repeat). A frame's time starts at the update after the previous frame ended, as in the
  original (re-armed on the next call).
- **A-X1-03 (seam) Fight sparks.** FLFish's FIGHTPTC scheduling and lifetime are G4c's
  (`FishSwim`, A-G4C-xx); X1 only draws the burst `FishingVisuals::fight_particles()` returns (no
  second system). The texture is the fight texture whose record names the burst's texture
  (gives records 1..9 record 0's FightPtc_8.bmp, which they also name). X1's own FLFish
  port (`FishFightFx::update`) remains for the debug `front fx fight` only.
- **A-X1-04 (equivalent / not ported) Shadow texture.** The original renders into an R5G6B5 target
  with a D16 depth surface; ours is A8R8G8B8 + D24S8 (the grey keeps its 8 bits instead of 5/6).
  Receivers: the terrain only; the render-queue groups with the flag (stage 1:
  docks) are not ported. Casters: every avatar's models (BaseAvatar::draw: body, head, glasses,
  bag, rod); the flagged objects of the list (NPCs) are not drawn into it. The visible-tile
  bounds come from the last frame's visible tiles (x = index % grid width), as LeHMap
  do. The noon shadow of `oracle_pangaea_enter.png` lies right behind the legs like ours.
- **A-X1-05 (code + choice) Moths.** fills one 10-vertex block per lamp in a 50-vertex
  stack buffer and draws the sum of the moth counts from its start, so the unused tail of each
  block is drawn as black points at the origin (kept); more than 5 lamps within 40 units would
  overrun that buffer: we stop at 5. The blend state is whatever the avatar pass left (off).
- **A-X1-06 (choice) Lamp light state.** After an avatar's draw the original only clears texture
  1 and turns LIGHTING back on, leaving stage 1 = MODULATE with camera-space coordinates (harmless
  with no texture, A-R1-02); we also reset stage 1 to DISABLE so the passes after it start clean.
- **A-X1-07 (equivalent) Sprite effect list.** with a row already in a list clones the
  loaded effect and adds it: a new instance per call here as well. An
  owner that is not in the avatar list keeps the last anchor (returns 1); an effect that
  never found its owner is drawn at the origin, as the original's identity matrix would.
- **A-X1-08 (seam) Tournament effects.** TMTRankNotify's handler (L4) queues the effects in
  `GameGlobals::tmt.effects`; `effects_total` counts them so the MainGame update plays the new
  ones (directly). The original skips the effects while an avatar of a
  ranked row still plays one (A-L4-10): still not ported.
- **A-X1-09 (code) Cooker smoke.** The two drawn systems (loops to 2; COOKER002 is updated
  but never drawn) sit 0.1 above the cooker's origin in its own space, under the grate: with the Z
  test on, the smoke shows only between the bars. Kept.
- **A-X1-10 (seam) Weather.** Only types 4..6 (snow) are wired here; type 7 (fog) is
  R3's `WorldScene::set_fog` and G6's to drive. A WeatherNotify that arrives outside state 7 is
  lost, as in the original (returns no proc).
- **A-X1-12 (code) Rod trail lifetime.** FLRodTrace's segment list is reset only when the rod object
  is destroyed and never shrinks (expired segments only move `first`), so it
  is full after about two and a half casts: then clamps the count to 49 and Prints its
  source line every frame (no error tag), and no trail is drawn any more until the rod is re-created.
  Kept; the line is logged once per rod (Q1's full playthrough casts many times).
- **A-X1-11 (tools) Debug commands.** `front fx ...` (fl_main/fx_front_probe.h) and the
  `/avatar/fx` probe are not in the original; `fx levelup`, `fx motion`, `fx weather` and `fx tmt`
  enter through the same functions the network handlers call.
## Q1: full playthrough and release candidate

- **A-Q1-01 (reel input option).** The fight's reel scheme is 0 (keys / mouse buttons)
  or 2 (the DBPoll fishing-pole device, registry `bUsePoll`): the options page
  (FLCSoundOption) sets radio 0x42 -> 0 and 0x43 -> 2, so
  the mouse-circle scheme 1 that the reel code still handles is not
  selectable in the shipped client. The rewrite keeps 0 by default (as the original) and adds
  `--reel keyboard|mouse` (0 / 1) as a launch option; `q1_full_loop` and the soak bot reel with
  circles. Corrects A-G4B-07 ("0 or 1"). Scheme 2 (the USB rod) is not supported.
- **A-Q1-02 (test rules overlay).** A rules file with `"$extends": "builtin"` is a JSON merge patch
  over `data/world_rules.json` (`world::load_rules_file`), so test rules list only what they
  change. `tests/data/q1_rules.json`: 14:00, bite after 12 s (the float clip and the cork mini
  window are up, A-G4A-08), first level at 45 exp (exponent 1) so the playthrough's fourth catch
  (41 -> 46 exp) levels up.
- **A-Q1-03 (cash in every UpdateGoldNotify).** UpdateGoldNotify +8 is the client's cash balance
  The catch, quest and aquarium senders filled in the character's unused
  `second_currency` (0), so after the first catch the shop showed "My Cash 0" until a shop reply
  restored 50,000. `WorldService::send` now puts the account's offline cash (L5) into every
  UpdateGoldNotify (`world.item_use_exp_bonus_fishing` checks it after a catch).
  The O1 aquarium captures (`oracle_aquarium_shop.png`, run l1b_run2) show "0 Cash" because that
  run's world had no cash account; `scripts/verify.sh` replays them with `start_balance` 0.
- **A-Q1-04 (soak rules).** `tests/data/soak_rules.json` turns bait use and rod wear off (and
  pins 14:00, bites 8..14 s) so `--autoplay-fishing` can fish for 30 minutes without the equip
  and repair screens; the bot still sells the keep-net and buys bait every five casts. A soak
  measure, not a game rule.
- **A-Q1-05 (exp panel refresh, from code).** UpdateExpNotify and LevelUpNotify
  end with a show/refresh call on the FlCGameInMyChaInfo panel.
  The port only set the exp value, so the exp % and
  "LV." lagged one catch (seen in the Q1 screenshots); `ClientApp::refresh_player_panel` now
  re-runs.

### Q1 review of every entry

Each entry above, checked against the later phases and the O1 oracle: **kept** (still what the
code does) or **replaced by evidence** (a later entry or capture proved something else; the code
follows the later entry). 297 kept, 5 replaced by evidence, out of 302.

| Entry | Subject | Q1 review |
|---|---|---|
| A-W1-01 | Overrides, not edits | kept |
| A-W1-02 | Registration order | kept |
| A-W1-03 | Short strings up to 0xFF bytes | kept |
| A-W1-04 | Bounded decoding | kept |
| A-W1-05 | CollectBaitFinishReply tail | kept |
| A-W1-06 | Limiter reset with a bad slot | kept |
| A-W1-07 | Send functions take filled messages | kept |
| A-W1-08 | Field names | kept |
| A-W1-09 | Packet censor not ported | kept |
| A-W1-10 | Network log | kept |
| A-flm-1 | height-mesh candidates are tested in object order (phase A4 | kept |
| A-flm-2 | walk-step rule from the move code (phase A4 | kept |
| A-map-1 | Map Select slot = map index (phase A4b research, recorded in A4 | kept |
| A-flm-3 | LoadMap error log line format (phase A4 | kept |
| A-A3-01 | correction, plan §3 A3 | kept |
| A-A3-02 | settled, was "probably 30" in report 01 §3 | kept |
| A-A3-03 | correction, report 01 §3 "Open" | kept |
| A-A3-04 | settled | kept |
| A-A3-05 | choice | kept |
| A-A3-06 | choice | kept |
| A-A2-01 | Shop record +4 is the map index, not a "shop level" | kept |
| A-A2-02 | 280 shop records per zone carry map index 20 and are never loaded | kept |
| A-A2-03 | ITEM `code` (disk) is the 3 key bytes as one integer | kept |
| A-A2-04 | Cash-shop slots never receive the item name | kept |
| A-A2-05 | Loader hardening on x64 (behaviour differs only on corrupt files | kept |
| A-A2-06 | Text fields keep their original line ends | kept |
| A-A2-07 | Meanings of FOB fields are placeholders until proven | kept |
| A-A2-08 | Missing assets referenced by the tables | kept |
| A-R2-01 | choice | kept |
| A-R2-02 | guess | kept |
| A-R2-03 | approximation | kept |
| A-R2-04 | choice | kept |
| A-R2-05 | correction of docs/formats/i3d.md §2 + D3DX semantics | replaced by evidence: A-R3-05 (the colour-key flag has a setter; LoadMap state) |
| A-R2-06 | guess | kept |
| A-R2-07 | resolved | kept |
| A-R2-08 | choice | kept |
| A-W2-01 | MyCharListNotify must come before ChannelListReply (corrects R03 §5... | replaced by evidence: A-W2-18 (no 3F push: GSLogin answers 0B, 33, 3D - the original throws on an unasked ZoneListReply); "33 before the channel list" still holds |
| A-W2-02 | UpdateGoldNotify is part of the world-entry pushes | kept |
| A-W2-03 | Login always succeeds | kept |
| A-W2-04 | One in-process "map server" per Map Select slot | kept |
| A-W2-05 | Spawn points | kept |
| A-W2-06 | Map level gates from the tile art | kept |
| A-W2-07 | Channels and zones | kept (ZoneListReply only on request since A-W2-18) |
| A-W2-08 | Character names and creation statuses | kept |
| A-W2-09 | Starting character | kept |
| A-W2-10 | Inventory sizes | kept |
| A-W2-11 | Time and weather | kept |
| A-W2-12 | ItemListNotify containers 6 and 7 use the record's slot | kept |
| A-W2-13 | UpdateAbilityNotify for every character on the select screen [I] | kept |
| A-W2-14 | One ItemListNotify for all containers | kept |
| A-W2-15 | Headless front end | kept |
| A-W2-16 | Save file | kept |
| A-W2-17 | Refusals the client cannot display | kept |
| A-W3-00 | Equipment slot meanings (settled from code; corrects R02 §5.3 | kept |
| A-W3-01 | Starter kit | kept |
| A-W3-02 | What the NPC shop sells, and the order of the buy checks | kept |
| A-W3-03 | ItemMoveReq is a swap of two places | kept |
| A-W3-04 | Which bag an item lives in | replaced by evidence: A-L5-01 (container 7 is the cursor item; food and cash items live in bag 4) |
| A-W3-05 | Stacks | kept |
| A-W3-06 | Selling | kept |
| A-W3-07 | Fish value and SellAllFish (corrects R03 §6.4 | replaced by evidence: A-O1-06 (the stored value is the shop price, not the catch exp); then L11 A-L11-01 (nothing is stored: priced at sale time) |
| A-W3-08 | Rod wear and the server's cast check | kept |
| A-W3-09 | The four item stats on the wire (corrects the W2 port | kept |
| A-W3-10 | Generated names of ItemBuyReply and RemoveItemListNotify are wrong | kept |
| A-U1-01 | Radio state from the file | kept |
| A-U1-02 | Modal message boxes | kept |
| A-U1-03 | Missing button state children | kept |
| A-U1-04 | Radio groups | kept |
| A-U1-05 | Progress bar range | kept |
| A-U1-06 | List columns | kept |
| A-U1-07 | Caret | kept |
| A-U1-08 | Two-button box | kept |
| A-U1-09 | Escape on Map Select | kept |
| A-U1-10 | No mouse cursor sprite | kept |
| A-HUD-01 | Chat echo | kept |
| A-HUD-02 | Input mode 4 | kept |
| A-HUD-03 | Exp is a percentage | kept |
| A-HUD-04 | WM_KEYUP keys | kept |
| A-HUD-05 | CP_ACP | kept |
| A-HUD-06 | Chat colour default | kept |
| A-HUD-07 | Popup page | kept |
| A-HUD-08 | Minimap marker | kept |
| A-HUD-09 | Quick-slot cooldown | kept |
| A-HUD-10 | Server notices | kept |
| A-HUD-11 | Slash commands | kept |
| A-HUD-12 | CR/LF in single-line edit boxes | kept |
| A-HUD-13 | Chat type 1 | kept |
| A-HUD-14 | Avatar answers | kept |
| A-HUD-15 | Item use | kept |
| A-HUD-16 | System menu targets | kept |
| A-G2-01 | Two creatable characters (supervisor decision: faithful | kept |
| A-G2-02 | Map Select "Ready" | kept |
| A-G2-03 | Map Select "slot full" | kept |
| A-G2-04 | Intro publisher | kept |
| A-G2-05 | Clear colour before the login | kept |
| A-G2-06 | Preview rotation sign | kept |
| A-G2-07 | Name word filter | kept |
| A-G2-08 | Character select "Back" | resolved by FIX2 (A-FIX2-01) |
| A-G2-09 | State 7 placeholder | kept |
| A-G2-10 | Test harness | kept |
| A-G2-11 | Two-button box texts | kept |
| A-R3-01 | choice | kept |
| A-R3-02 | equivalent | kept |
| A-R3-03 | equivalent | kept |
| A-R3-04 | approximation | kept |
| A-R3-05 | correction of A-R2-05 | kept |
| A-R3-06 | guess | kept |
| A-R3-07 | guess | kept |
| A-R3-08 | tools | kept |
| A-R3-09 | observation | kept |
| A-S1-01 | Output format and mixing | kept |
| A-S1-02 | SoundLog.ini location | kept |
| A-S1-03 | Mute flags | kept |
| A-S1-04 | Buffer semantics | kept |
| A-S1-05 | No device | kept |
| A-S1-06 | Sound clock | kept |
| A-S1-07 | Where the calls happen | kept |
| A-S1-08 | Avatar flag | kept |
| A-W4-01 | Seats are the map's chairs; refusals are status 0 | kept |
| A-W4-02 | ThrowCork validation | kept |
| A-W4-03 | A catch earns EXPERIENCE (proven); its ping value is paid on sale (... | kept for the exp (proven) and "gold only on sale"; the stored value replaced by evidence: A-O1-06, then A-L11-01 (is the catch map) |
| A-W4-04 | Bite timing | replaced by A-FIX7-01 (the wait counts from the cork's landing, 5-15 s by bait and pool) |
| A-W4-05 | The bite "size" is the fish length in cm (corrects R03 §6.3/§6.4 an... | kept |
| A-W4-06 | Species pools per map | kept |
| A-W4-07 | Bait affinities | kept |
| A-W4-08 | Fight parameters p0..p4 (G4b validates | replaced by A-FIX4-01 (p0 per level, bonus carries the fraction, turns_per_factor 400, hp_floor 1000); p4 = the HP since FIX5 (A-FIX5-01) |
| A-W4-09 | Experience curve | kept (the curve); the bar unit 0..1 replaced by evidence: A-O1-04 (a percent) |
| A-W4-10 | Gear over W3's inventory; one bait per accepted cast | kept |
| A-W4-11 | First catch and best fish | kept |
| A-W4-12 | Strike flag, misses, finish checks (corrects R03 §6.2 | kept |
| A-W4-13 | Catalog registration is the client's request | kept |
| A-W4-14 | Keep-net | kept |
| A-W4-15 | Determinism | kept |
| A-W4-16 | Messages nobody else sees offline | kept |
| A-O1-01 | Launch the patched copy from RE with the install as working directory | kept |
| A-O1-02 | Adapter rule `zonelist-solicited` stands in for world bug O1-BUG-1 | kept |
| A-O1-03 | `--no-level-gate` for oracle runs | kept |
| A-L2-01 | REWARDATA rows are resolved by image, then by name or texture | kept |
| A-L2-02 | One quest in progress at a time | kept |
| A-L2-03 | StartQuestReq checks what the client's quest list checks | kept |
| A-L2-04 | Grade curve | kept |
| A-L2-05 | Units of an item reward | kept |
| A-L2-06 | Quest reward items use the client's quest bag rule, not W3's home bag | kept |
| A-L2-07 | Reward records have no durability on the wire | kept |
| A-L2-08 | "any item" match of RequestItem2 writes into the first s... | kept |
| A-L2-09 | Time limit | kept |
| A-L2-10 | Which FinishQuestReply status for which failure | kept |
| A-L2-11 | QuestListNotify carries every quest | kept |
| A-L2-12 | Progress is the keep-net | kept |
| A-L2-13 | Reply handlers need the panel, `front quest` keeps it open | kept |
| A-A6-01 | Legacy PTC layout | kept |
| A-A6-02 | PTC | kept |
| A-A6-03 | I2E fields the client never reads | kept |
| A-A6-04 | AQU meanings beyond the call targets | kept |
| A-A6-05 | Float precision | kept |
| A-A6-06 | x64 hardening (differs only on corrupt input | kept |
| A-G5U-01 | Slot event codes | kept |
| A-G5U-02 | The hand | kept |
| A-G5U-03 | Inventory open flag | kept |
| A-G5U-04 | Tooltip placement | kept |
| A-G5U-05 | Shop icon offset | kept |
| A-G5U-06 | Sell texts | kept |
| A-G5U-07 | Try-on list | kept |
| A-G5U-08 | Stand-in manager | kept |
| A-L1-01 | AQU tank fields | kept |
| A-L1-02 | Wall builders | kept |
| A-L1-03 | Float precision | kept |
| A-L1-04 | Placement box | kept |
| A-L1-05 | Fourth speed | kept |
| A-L1-06 | Model box | kept |
| A-L1-07 | Reaction | kept |
| A-L1-08 | Sinking bottom fish | kept |
| A-L1-09 | Placement guard | kept |
| A-L1-10 | Floor escape outside the grid | kept |
| A-L1-11 | Escape target quirk | kept |
| A-L1-12 | Ranking ring | kept |
| A-L1-13 | Dead fish transform | kept |
| A-L1-14 | Not ported here | kept |
| A-L1-15 | Aquarium values outside PlayerInfo | kept |
| A-L1-16 | Defensive bounds | kept |
| A-GC-01 | The strike window compares the cork animation frame, not a random n... | kept |
| A-GC-02 | Stand-in animation lengths for headless runs | kept |
| A-GC-03 | Nibble branch with an unknown nibble kind | kept |
| A-GC-04 | Size tier past the table | kept |
| A-GC-05 | Timers and srand(time | kept |
| A-GC-06 | The keyboard reel detector reads the mouse quadrant | kept |
| A-GC-07 | Boss-fight effect lists not ported | replaced by FIX6 (A-FIX6-02/03: the lists are the critical hit and every fish's skill) |
| A-GC-08 | Combo HUD | kept |
| A-GC-09 | Leaving the catch display | kept |
| A-GC-10 | Fight parameters stand-in | kept |
| A-GC-11 | FightingFinishReply status values [P] | kept |
| A-GC-12 | Bite size range | kept |
| A-GC-13 | Line HP floor tuned (changes W4's shipped rules | replaced by A-FIX4-01 (hp_floor 1000), removed by A-FIX5-01 (p4 = the HP) |
| A-W2-18 | ZoneListReply only as the answer to ZoneListReq (corrects W2, oracl... | kept |
| A-O1-04 | The exp bar on the wire is a percent (corrects A-W4 progress 0..1 | kept |
| A-O1-05 | MoveReq / MoveCompleteReq carry x, z, height (names in the codec ar... | kept |
| A-O1-06 | A keep-net fish sells for the shop's price (corrects A-W3-... | replaced by evidence (L11, A-L11-01): the price is computed at sale time, the record holds the catch map |
| A-O1-07 | TCP adapter ticks the world with real elapsed time | kept |
| A-L5-01 | Container 7 is the mouse-cursor item; food and cash items live in b... | kept |
| A-L5-02 | Offline cash = a free local balance per account | kept |
| A-L5-03 | ItemUseReq carries the ITEM key; every ItemUseReq gets a UsedItemNo... | kept |
| A-L5-04 | Item-use numbers | kept |
| A-L5-05 | When effects end | kept |
| A-L5-06 | Character unlocks | kept |
| A-L5-07 | Lucky box | kept |
| A-L5-08 | Rentals | kept |
| A-L5-09 | The charge button | kept |
| A-L1B-01 | Pushes on entering | kept |
| A-L1B-02 | Keys | kept |
| A-L1B-03 | Starter tank and the upgrade chain | kept |
| A-L1B-04 | Purchases | kept |
| A-L1B-05 | Status records | kept |
| A-L1B-06 | Fish ageing | kept |
| A-L1B-07 | Water | kept |
| A-L1B-08 | Feed | kept |
| A-L1B-09 | Social | kept |
| A-L1B-10 | Ranking records | kept |
| A-L1B-11 | Visits by name | kept |
| A-L1B-12 | Fish length limit (oracle | kept |
| A-L3-01 | The range checks use the position from MoveCompleteReq (A-O1-05 | kept |
| A-L3-02 | Range checks: same shapes as the client, a small margin for the bai... | kept |
| A-L3-03 | Bait collection takes at least 12 s | kept |
| A-L3-04 | Unfinished sessions are dropped after 120 s | kept |
| A-L3-05 | What the bait result byte means | kept |
| A-L3-06 | What can be found | kept |
| A-L3-07 | Cooking outcome kinds and when the fish is used | kept |
| A-L3-08 | The dish, and how it arrives | kept |
| A-L3-09 | Cooking takes at least 8 / 12.5 / 15 s | kept |
| A-L3-10 | Food lives in bag 4 (agrees with A-L5-01 | kept |
| A-L3-11 | Container 8 and a pending reward across restarts | kept |
| A-L6-01 | Bots are deterministic per map | kept |
| A-L6-02 | How many bots, where | kept |
| A-L6-03 | Bot identity | kept |
| A-L6-04 | Unknown or unused fields we fill | kept |
| A-L6-05 | Chairs: players first | kept |
| A-L6-06 | Where a bot's cork lands | kept |
| A-L6-07 | Bot timing | kept |
| A-L6-08 | Bot skill | kept |
| A-L6-09 | FishUpNotify | kept |
| A-L6-10 | Scenarios run without bots | kept |
| A-L6-11 | Report corrections (from code | kept |
| A-G3-01 | as A-W2-08 | kept |
| A-G3-02 | reduced | kept |
| A-G3-03 | determinism | kept |
| A-G3-04 | reading of the callers | kept |
| A-G3-05 | scope | kept |
| A-G3-06 | code + oracle evidence | kept |
| A-G3-07 | test tool | kept |
| A-G3-08 | order | kept |
| A-G3-09 | input | kept |
| A-G3-10 | gates | kept |
| A-G3-11 | not shown | kept |
| A-G3-12 | comparison | kept |
| A-G4A-01 | seam | kept |
| A-G4A-02 | bait folder | kept |
| A-G4A-03 | cork row | kept |
| A-G4A-04 | time | kept |
| A-G4A-05 | not drawn yet | kept |
| A-G4A-06 | chemilight | kept |
| A-G4A-07 | texture cache | kept |
| A-G4A-08 | tests | kept |
| A-G4A-09 | GCORE fixes | kept |
| A-G4A-10 | frames.log | kept |
| A-L6C-01 | one object, two views | kept |
| A-L6C-02 | kinds 4 and 5 | kept |
| A-L6C-03 | no FLFish yet | kept |
| A-L6C-04 | fish direction and size class | the size class: replaced by FIX3 (A-FIX3-10, from the bite size); the direction: kept |
| A-L6C-05 | random clips | kept |
| A-L6C-06 | cork, bait, line: G4a's FishingVisuals | kept |
| A-L6C-07 | name tag look | kept |
| A-L6C-08 | name tag order | kept |
| A-L6C-09 | oracle alignment of l6c_bots | kept |
| A-L6C-10 | left out | kept |
| A-L6C-11 | waiting for a fight | kept |
| A-L4-01 | Where tournaments happen | kept |
| A-L4-02 | The hosted room | kept |
| A-L4-03 | Bots in the player's room | kept |
| A-L4-04 | Bot participants | kept |
| A-L4-05 | Tournament length | kept |
| A-L4-06 | Fee, pot and prizes | kept |
| A-L4-07 | Level-limit field | kept |
| A-L4-08 | Ties | kept |
| A-L4-09 | TMTModifyRelay | kept |
| A-L4-10 | Client parts not ported | kept |
| A-G4B-01 | lost fight status, coordinator decision | kept |
| A-G4B-02 | "lost panel" | kept |
| A-G4B-03 | effect ids | kept |
| A-G4B-04 | not ported | the Fish viewer, the catch list and the fish in the hand: replaced by FIX3 (A-FIX3-01..09); the critical hit and the fish skill: replaced by FIX6 (A-FIX6-01..06) |
| A-G4B-05 | sounds | kept |
| A-G4B-06 | debug path | kept |
| A-G4B-07 | control scheme | replaced by evidence: A-Q1-01 (the options page offers 0 / 2, not 1) |
| A-G4B-08 | G3 UI filter | kept |
| A-G4B-09 | cork mini window | kept |
| A-G4B-10 | join with G4a | kept |
| A-L1C-01 | oracle evidence | kept |
| A-L1C-02 | code + oracle | kept |
| A-L1C-03 | choice | kept |
| A-L1C-04 | gap | traced by L11 (A-L11-01):MapName[keep-net] |
| A-L1C-05 | choice | kept |
| A-L1C-06 | not ported | kept |
| A-L1C-07 | oracle evidence | kept |
| A-L1C-08 | choice + oracle | kept |

## FIX2: the system menus, the ways back, and the clickable-control sweep

User report (session 11:48, real hardware): the system menu on the front screens did nothing
(MAP-SELECT, CHARACTER, GAME EXIT), and the select screen's "Back" sent CheckOutReq, which the world
logged as unhandled. **Root cause:** FlCMapSystemMenu (common.mpd class 0x2089901) had no panel
class. So its handler (close the menu, play the sound, run the action) never ran, and
neither did its OnShow (enable the buttons for the current state). The world also had no
rule for CheckOutReq.

Code:
- `fl_2dui/panels/system_menu.*`: the panel and the five shared actions
  The in-game and aquarium menus use the same actions.
- `fl_main/front_screens.cpp`: the game side of those actions.
- `fl_network/handlers/session_handlers.cpp`: CheckOutReply and ZoneExitReply.
- `world/world_service.cpp`: CheckOutReq and LogoutReq.
- `fl_2dui/panels/popup_panels.*` and `world/world_items.cpp`: the sweep's fixes.

Checked by `tests/scenarios/front_sysmenu.fcs`, `fix2_hud_popups.fcs`, ctest `world.fix2_*` and
`unit.fix2_system_menus`. The original client was checked on our world with the oracle (run
`RE/oracle/runs/fix2_sysmenu`). In state 2 its menu shows only OPTION and GAME EXIT; in state 4 it
shows MAP-SELECT, AQUARIUM, OPTION and GAME EXIT. A click on a disabled button changes nothing.
MAP-SELECT in state 4 sends CheckOutReq; after CheckOutReply the client is back on Map Select. Our
menu matches the original's capture: RMSE 0.02 in state 4 (pixels of the menu box).

- **A-FIX2-01 CheckOut (evidence: code and the original client).** CheckOutReq gets CheckOutReply
  {1}. The client handler does four things in order:
  1. frees limiter slot 2;
  2. sleeps 1.5 s (Sleep(0x5DC); the port blocks the same way, `ClientApp::block_ms`);
  3. clears both "expected" flags;
  4. connects to the login server again.

  The new link then runs LoginConnectedNotify -> LoginReq -> ServerListNotify -> CheckInReq ->
  CheckInReply, and that reply sets state 2. The world ends the map-server session (zone,
  seat, presence, tournament room, bait and cooking) and keeps the game link up. The original client
  does not close that link either. In the oracle's frames.log the old game socket stays open until
  exit, and the client closes the old login socket itself when it reconnects. The next Map Select
  tile click replaces the game link. For the same reason `WorldService::connect_login` first closes a
  login link that is still open, as a new socket would.
- **A-FIX2-02 CheckOut status 0.** The world answers status 0 when the client never logged in on
  this map server (no GSLogin). The client then only logs "CheckOutReply Reply FAILED!". This was
  never seen in play.
- **A-FIX2-03 OPTION.** shows FLCSoundOption (0x2088100) and fills it. The
  options page is L9's (`fl_2dui/panels/options_panel.*`, merged into this branch). Every menu's
  OPTION (Map Select / character screens, in-game, aquarium) goes through `system_option` ->
  L9's `open_options`. L9's partial FlCMapSystemMenu class (OPTION and GAME EXIT only) was removed
  in the merge; `system_menu.*` has all six buttons.
- **A-FIX2-04 AQUARIUM with no character.** In state 4 the system menu's AQUARIUM sends
  CharSelectReq with the selected slot's name and does not check that a slot is selected. The select
  screen's own aquarium button does check, and shows box 0x47. With no selection
  (0xFF) the original reads past the slot table. The port sends an empty name, which the world
  refuses (box 2).
- **A-FIX2-05 Repair (evidence: client code; the world's price rule is our choice).** The repair
  NPC's window FlCDurability shows the price `(max - durability) * (ITEM * 0.01f / max)`
  It shows 1 when the result is below 0, otherwise the truncated result. The world charges
  exactly that price (`world::repair_price`) and restores the durability to ITEM. Its answer is
  RepaireItemReply {1, item serial} plus UpdateGoldNotify, or status 2 when nothing needs repairing,
  or status 4 when the player lacks the ping. The client shows text 0xD9, 0xD7 or 0xD8.
  The catalog calls the reply's second field "gold", but compares it with the item serial
  (ItemData), so the world sends the serial there. A full repair of the Basic Rod costs 0 ping
  (50 durability, price 30).
- **A-FIX2-06 Repair NPC animation.** After OK or Cancel, also plays a sound and sets clip
  7 on every object with. That NPC animation is not ported (A-LUI-09).
- **A-FIX2-07 Popup close flag.** The close buttons of the guides and the help window set
  The common manager's tick then releases the popup page. The original also
  uses that global for the quest list (sets it when the list opens). The port keeps a
  separate flag in `CommonPopups`, so opening the quest list does not release an open help window.
- **A-FIX2-08 Album pages.** FLCFishAlbumFrame's close button is ported. Its page buttons 2 and 3
  need the album's page fill, OnShow and tick, which are not
  ported. Clicks on them are logged and do nothing. **Done by L11** (`docs/hud.md` §6).
- **A-FIX2-09 Remaining controls and requests with no effect** (the sweep tables below). They are
  left for their own phases: some need a feature that does not exist offline (trading, friends,
  tutorial), the rest need a larger port than this fix.
- **A-FIX2-10 Club resets.** In state 7, first reset the club state
  (then with 0). Clubs do not exist
  offline (A-HUD-13), so the port has nothing to reset. also sets FLApp, which
  nothing in the port reads. **L4c:** that state is the TOURNAMENT one FLTournament
  ported as `ui::tmt::zone_leave_reset()`.

- **A-FIX2-11 Typed text (found by the hardware run).** SDL3 sends text-input events only after
  `SDL_StartTextInput`, which nothing called: on real hardware no typed character reached an edit box
  (the character name stayed empty, so OK sent no CharCreateReq; chat had the same problem). The
  scenario runner injects text directly, so no test saw it. `Window::create` now starts text input
  for the window's whole life, as the original window gets WM_CHAR all the time.
- **Hardware check.** `tests/scenarios/fix2_hw_sysmenu.py` runs the rewrite on the real GPU in a
  normal window and drives it with real OS input (SendInput), with the same clicks as
  `front_sysmenu.fcs`. Each step waits for the log line that proves its effect. It is not in ctest
  because it takes over the real mouse and keyboard.

### The sweep (method and result)

Method:
1. List every clickable control (MButton, MCheckButton or MRadioButton with a ControlID) of every
   MPD panel class, from the A5 control inventory (`SH\a5\controls_by_file.txt`, 26 files).
2. Find the original handler of each class (factory -> constructor ->
   sub-object) and the ControlIDs its switch tests.
3. Check whether the rewrite registers a panel class for that tag (`registered_panel_tags()`, ctest
   `unit.fix2_system_menus`), and whether the rewrite can show the panel at all.
4. In the world, list every C->S message that has no `replace_handler` in `world/`. Those are the
   ones that log "[net] unhandled ... server side".
5. Cross-check with the user's session log and the oracle run.

Script: `SH\fix2\sweep.py`. Panels whose original handler tests no ControlID (CashItem_Expired, the
beginner guide, the tutorial menu, ...) do nothing in the original either, so they are not listed.

Clickable controls whose click was logged with no effect:

| Where | Control(s) | Before FIX2 | Now |
|---|---|---|---|
| common.mpd FlCMapSystemMenu (states 2-4) | 1 MAP-SELECT, 2 AQUARIUM, 3 CHARACTER, 4 OPTION, 5 GAME EXIT, 6 X | logged, then nothing (the menu did not even close); disabled buttons were clickable | **fixed**: OnShow per state and all six buttons; OPTION opens L9's page (A-FIX2-03) |
| CharSelect.mpd FlCCharacter_Main_Menu | 1 Back | CheckOutReq got no answer | **fixed** (A-FIX2-01) |
| common.mpd FlCGameSystemMenu (state 7) | 11 MAP-SELECT, 12 AQUARIUM, 13 CHARACTER-SELECT | "[hud] leave the zone: not available yet" | **fixed** (CheckOut, or ZoneExitReq + ZoneExitReply) |
| same | 14 OPTION | "not available" | L9's options page (A-FIX2-03) |
| same | 5 CHARACTER INFO, 7 TOURNAMENT, 8 POLE OPTIONS | "not available" | documented (A-FIX2-09): the character info panel and the USB pole are not ported; **7 TOURNAMENT: done by L4c** (the room list) |

| same | 5 CHARACTER INFO, 7 TOURNAMENT, 8 POLE OPTIONS | "not available" | 5: **L11** (FlCCharacterInfo_Pannel, `docs/hud.md` §6); 7, 8 documented (A-FIX2-09): L4's tournament UI and the USB pole are not ported |
| common.mpd FlCAquaSystemMenu (state 5) | 5 MAP-SELECT, 8 OPTION | nothing | **fixed** (8: L9's page) |
| FishingOn_Help.mpd FlCFishingOnHelp (the HUD "?" button) | 1-4 tabs, 6 close | nothing; its X could not close it | **fixed** |
| LEVEL_GRADE_INFO.mpd FlCGradeGuide_Frame / FlCLevelGuide_Frame | 1 close | nothing | **fixed** |
| common.mpd FlCDurability (the repair NPC's window) | 3 OK, 4 Cancel | nothing; the window stayed open and RepaireItemReq was never sent | **fixed**, plus a world repair rule (A-FIX2-05) |
| GameInUISub.mpd FLCFishAlbumFrame (L key / CATALOG) | 1 close, 2 / 3 pages | nothing | **1 fixed**; 2 and 3 documented (A-FIX2-08) |

| GameInUISub.mpd FLCFishAlbumFrame (L key / CATALOG) | 1 close, 2 / 3 pages | nothing | **1 fixed**; 2 and 3: **L11** (A-FIX2-08) |
| GameInUI.mpd FlCRecentFishPannel (the fish viewer while seated) | 5 up, 6 down | nothing | **fixed by FIX3**: the catch list, the cells, scrolling and the fish card (A-FIX3-01..09) |
| GameInUI.mpd tournament frames (0x2082401..0x2082413), FLCFriendListFrame, the trade frames, FlCCoupon, FlCItemDivide, FLCSpecialItemInfoFrame, FlCFishInfoPannel, FlCFishingPoll_Option | all | never shown in the rewrite (whatever opens them is "not available" or missing) | documented (A-FIX2-09) |
| common.mpd FlCBuyShopBasket* | all | never shown | documented: nothing in the G5UI shop opens the basket boxes (FlCSoundOption: ported by L9) |
| TutorialMain.mpd, Help.mpd | all | never loaded (no tutorial map, PLAN risk 4; nothing opens popup 1) | documented |

World requests that logged "unhandled" (77 C->S messages; 57 had a handler before FIX2, 60 have
one now):

| Request | Who sends it in the port | Now |
|---|---|---|
| CheckOutReq 0x000C | the select screen's Back, every MAP-SELECT | **handled** (A-FIX2-01) |
| RepaireItemReq 0x0144 | the repair window's OK (new in FIX2) | **handled** (A-FIX2-05) |
| LogoutReq 0x0001 | GAME EXIT's OK | **handled**: the world saves; no reply message exists and the client closes both links |
| ItemDropReq 0x0137 | the temporary inventory's Discard (A-LUI-11), the aquarium's "throw the dead fish away" | documented. It needs world rules for bags, the keep-net, aquarium tanks and the cooking reward, plus the 282-line ItemDropReply handler. Known effect: after a dead fish is thrown away, the aquarium UI keeps its "waiting" flag (`AquaUiState::waiting`), and the aquarium buttons that test it stay refused until another aquarium reply clears it (for example AquaSelectReply). That path was not run in this fix. |
| ItemDivideReq, TutorialCompleteReq, EventRegistReq, the 6 trade and 6 friend requests, AhnHSMakeRep | nothing in the port | documented: there is no UI for them offline |
## L9: the options page, options.json, the window icon (`docs/options.md`)

- **A-L9-01 (storage).** The original keeps its options in the registry key
  `HKLM\Software\BETO\FishingOn` (MapOption DWORD; FishingPoll 2 bytes, bMotor
  DWORD, bUsePoll BYTE) and the volumes in `Models\Sounds\SoundLog.ini`
  `[Sound Option]` StreamVolum / EffectVolum. The rewrite stores all six in
  `<profile-dir>\options.json` with those names as the fields (the registry on this machine holds
  exactly these values: `HKLM\...\WOW6432Node\BETO\FishingOn` MapOption 0, FishingPoll 01 02,
  bMotor 1, bUsePoll 00). The file is created at the first start (like first-run branch);
  a missing StreamVolum/EffectVolum falls back to S1's SoundLog.ini reading (A-S1-02), and from
  then on the volumes are written to options.json, never to SoundLog.ini. Out-of-range values fall
  back to the defaults; a broken file is logged and replaced by the defaults on the next save.
  `--reel keyboard|mouse` overrides bUsePoll for one run without writing it.
- **A-L9-02 (deviation: the Controls tab, an offline extension, not original behaviour).** The
  shipped page shows two tabs: the Controls tab's Disable picture is empty and ends with
  SetEnable(0) on it, and the original client confirms it
  (`RE\oracle\oracle_options_sound.png`: no Controls tab; `oracle_options_controls_click.png`: a click
  there does nothing). Its choices were Keyboard + Mouse (check 0x42 -> 0) and
  FishingPole (check 0x43 -> 2, the USB rod, not supported). The rewrite enables the tab and makes
  the second choice select the mouse-circle reel 1, which the fight code still handles
  drawn with the file's own grey "Mouse" picture (the check's Disable-state image) in
  every state; when selected, the 12 x 12 cyan dot of "kee-push" is drawn over the Mouse picture's
  dot. bUsePoll stores 0 or 1 (the original wrote `scheme == 2`). Approved by the coordinator.
- **A-L9-03 (choice).** On every open the page takes the pending control choice and the texture
  radios from the current values. The original keeps the radios from the last visit and the pending
  choice of FLFishingPoll, so an OK without a Video-tab visit after a fresh start saved
  MapOption 0 (its radios start unchecked); the rewrite does not lose the setting that way.
  The page's radios share one parent, so after a click the tab and texture radios are put back the
  way sets them (A-U1-04 would otherwise uncheck the current tab).
- **A-L9-04 (not ported).** FlCFishingPoll_Option (0x2082135, the USB rod's button mapping, opened
  from the system-menu handler's case 8, else the box "Fishing rod not equipped.",
  GAMEINMESSAGE 0x77) is not ported: the shipped FlCGameSystemMenu has no button with ControlID 8
  (GameInUI's menu holds 1-7 and 9-16), so the player cannot reach it. FishingPoll and bMotor are
  stored with their defaults (1, 2 and 1).
  MapOption is stored and shown but has no rendering effect (A-R3-01). On Map Select the system
  menu handles OPTION and GAME EXIT; map move, aquarium and character change (ids 1-3)
  only close it there.
- **A-L9-05 (scrollbar thumb).** The thumb behaviour of MScrollBar (count, position,
  paging by 2, drag within 50 px of the bar, flag 0x40000 = back to the start when
  the cursor leaves) runs only on scrollbars a panel gives a count (the option sliders); the other
  scrollbars keep U1's arrow-only behaviour, so their thumbs stay where the files put them. The drag
  is evaluated once per frame from the page cursor (the original on every mouse message).
- **A-L9-06 (window icon).** The original's class icon is its own resource 0x69 (WinMain
  `LoadIconA(hInstance, 0x69)`); the rewrite loads the game folder's `FishingChamp.ico` (one 32 x 32
  image) at run time for the class (GCLP_HICON / GCLP_HICONSM) and WM_SETICON. Nothing is copied.

## L11: the character info window and the fish album (`docs/hud.md` §6)

- **A-L11-01 The place-caught field (evidence; supervisor decision 2026-11-16: fix the world).**
  The u32 the world sends as FightingFinishReply, FishListNotify / AquaStatusReply "value" and
  CatalogListNotify (and the client echoes in CatalogUpdateReq) is the index of the map where
  the fish was caught. The client stores it at keep-net (read) and
  catalog (which takes it from the keep-net record), and
  all three UIs that show it print TXTDATA ;MapName[field] through LETxtData: the album
  fill, the keep-net fish info panel and the aquarium select panel
  The MPD sample text of those edit boxes is a map name, and the oracle run showed
  "Blue Dragon" / "Piscis" / "The Sanctuary" for records saved with maps 3 / 2 / 0. Before L11 the
  world stored the fish's sell price there (A-W4-03 / A-O1-06), which put an out-of-range number
  into ;MapName ("(null)"). Now the world stores the map of the zone where the fish was caught
  (`FishingService` s_.map = the Map Select slot) in the keep-net record, the catalog entry and the
  aquarium fish, and sends it in all those messages (`world/catch_map.h`). A fish is priced when it
  is sold: `keep_net_fish_price` = `catch_value` (x sell_value_multiplier) + the PingPower
  bonus. That is exactly the number that used to be stored (q1_full_loop still sells for +1,679).
  The "catch_gold": "value" switch still pays that price at catch time. `world.fishing_sim`'s golden
  hash changed for this reason (0x504F63480F670695 over FIX2's rules; 0x7B6134EBABA5BBC6 after the
  merge with FIX4's fight rules).
- **A-L11-02 Old saves (choice).** A fish record saved before L11 has "value" (a price) and no
  "map". On load it gets the first map whose `world_rules.json` pool lists the species (0 when no
  pool does). The profile is then saved again with "map", and Log.txt says how many records
  changed. Every record without a "map" key is migrated, including a legacy price below 11, which
  would otherwise pass as a map. A "map" outside 0..10 is treated the same way. This applies to the
  keep-net, the catalog and the aquarium tanks.
- **A-L11-03 Character info refresh.** The original writes the window's texts after every draw
  The port writes them before each draw, so a change shows one frame earlier than in
  the original. The flag, which makes the tick call once more, is not ported:
  the per-draw refresh already covers it.
- **A-L11-04 Messages only on change.** In the original, the album tick and the character info tick
  send their show/hide message again every frame. FL2DUI logs every message, so the port sends
  them only when the entry or label under the cursor changes. The result is the same, because
  ShowAt positions a panel only on its first show. The oracle confirms it: when the
  cursor moves straight from one entry onto another, the Fish Data panel stays at the first
  entry's place and shows the new fish's text.
- **A-L11-05 Catalog slots.** The client's catalog slots now start with fish -1 (fills new
  slots with -1). CatalogListNotify starts a fresh catalog when the selected character is not the
  catalog's owner (compares +8 with). Before L11 the
  slots started at fish 0 and were never cleared, so a second character saw the first one's album.
  With fish -1, an entry that was never registered shows no Fish Data panel, as in the oracle.
  Registering a caught fish into the album needs the keep-net fish info panel (FlCFishInfoPannel
  0x2082109, its button), which belongs to FIX3. CatalogUpdateReply now refills an open
  album page.

## FIX4: the fight balance (`docs/server_rules.md` §8)

User report: every fight lasts only seconds. **Root cause (confirmed by `unit.fight_sim` at levels
1/10/11/30):** W4's p0 was computed from `f5106 * max_cm` and ignored the client's x0.15 fight
distance below level 11, so a level 1..10 player needed 15 % of the turns; and GCORE's
13-33 s were measured only at level 30 with mouse circles (4 turns/s). The keyboard reel, the
default, lands about 13.5 turns per second (not 7): the keyboard turn detector, in its
prev-quadrant-2 case, tests the MOUSE quadrant, which is always true in keyboard mode,
so one revolution of Reply_Kebord 43.96 rad/s counts twice (faithful, kept). Before the fix the
keyboard fights were 0.8-1.5 s (species means) at levels 1-10 and 4-9 s at 11+.

- **A-FIX4-01 (offline decision; the original server's p0 is lost).** The user's target: with the
  default keyboard reel, typical fish take 13-33 s (species mean), at most about 50 s, at every
  level. `world::fight_params`: the expected gain per hit is
  `E = d_max(level) * 60 / (turns_per_factor * f5108)`, d_max = the client's distance of the
  species' largest fish at the player's level (x0.15 below 11), so landing takes the same number of
  hits at every level; `p0 = max(1, floor(E / (1 + chance * bonus_reels)))` and the fraction goes
  into the turn bonus `p2 = (E - p0) / chance * 100 / p3` (chance = p1/2 %), so the integer p0 does
  not distort small gains (a level-1 Loach: E 1.5 -> p0 1 + bonus). `turns_per_factor` 120 -> 400,
  `hp_floor` 400 -> 1000. Result at 60 fps (85 species, 24 sizes each): keyboard 2040/2040 wins per
  level, species means 13.1-30.7 s (median 21 s), max 46 s at every level; mouse circles (4/s)
  2040/2040, means 44-110 s (median 71 s), max 164 s; no input loses 510/510 after 189-241 s.
  Exempt: species whose whole distance at the level is shorter than the hit target (E < 1, p0 stays
  1 and the bonus 0): at levels 1-10 Asiatic Ricefish, Pale Chub, Kumgang Minnow, Tench and
  Shuttles Hoppfish (2.4-22 s); at 11+ Asiatic Ricefish. hp_floor is the smallest hundred where the
  mouse player keeps >= 95 % per species at 60 and 155 fps; at 240 fps the Axolotl drops to 21/24
  (the arrow can wrap past the bottom of the dial and stay in the danger zone; the drain ticks every
  0.104 s there instead of 0.117 s at 60 fps, see A-FIX4-03). Decision by the user / coordinator.
  **Superseded in part by A-FIX5-01/02:** `hp_floor` is removed (p4 = the character's HP, maximum
  300); `turns_per_factor` 400 and the fight lengths stay.
- **A-FIX4-02 (port bug, fixed).** The fish-turn chance after a hit is
  `(stored slot1 << 2) / 200` on the RAW stored value `p1 * 100 >> 2`, i.e. p1/2 %; unlike slots 0,
  2, 3 and 4 it is not de-obfuscated first. The port read the de-obfuscated p1, which made the chance
  p1/50 = 0 % for every species (no fish turns, no turn bonus, no turn event). Fixed in
  `fl_objects/tension/tension_arrow.cpp`; `unit.fight_turn_chance_*`.
- **A-FIX4-03 (frame rate, kept).** The fight length and the strike window do not depend on the
  frame rate (`unit.fight_fps`: mean fight within 2 % at 60/155/240 fps; `unit.strike_window_fps`:
  the hooked presses are the window's frames / 30 at every rate, e.g. Perch Cork_113 1.27..2.72 s).
  Two parts are per frame in the original too and stay so: the arrow's swing-back during the 0.03 s
  hit pause (rotates by `(1 - t * 33.3) * opp` every frame, so 1.4 x opp per hit at 60 fps
  and 4.1 x at 240 fps) and the danger drain timer, reset to 0 at > 0.1 s (one line HP per 0.117 s
  at 60 fps, per 0.104 s at 240 fps). They change the line HP a fight costs, not its length.
- **A-FIX4-04 (logs, rewrite only).** The client logs `Fight: FightingFinishReq result R after S s
  (S6 begin -> finish; ..., reel turns N, hits H)` at the finish (FishingCore::finish; turns and
  hits are counted by the rewrite for this line only, the world `[world] fight finished
  (...): result R after S s (StrikeFishReply -> FightingFinishReq); p0 .. p4 ..` (world tick time,
  so it includes the S5 hook clip. Hardware (vsync 240 fps, real OS keys, level 1): 17.1-31.4 s
  for five fish, mean 22.8 s against the sim's 22.2 s (docs/server_rules.md §8).

## FIX5: the fight's fail state, line HP = HP (`docs/server_rules.md` §8)

User report (main 13a0eed, 2026-11-16): the line never snapped, no fight was lost, the HP bar never
moved. Root cause: StrikeFishReply p4 (the line HP) was `max(character HP, hp_floor)` with
`hp_floor` 1000 (A-FIX4-01) against a character maximum of 100. The client drains slot 4 by 1 every
0.1 s in the danger zone, so losing needed 100 s in danger (FIX4's fights last 13-33 s, about 45 %
of that in danger). It also writes slot 4 into the player's HP clamped to the maximum
so the HUD bar stayed full until fewer than 100 line HP were left. The fight panel's
gauge (`ftol(line HP * 100 / max)`, drawn only up to 100 %) showed 999 % on every drain-tick frame,
which is why FIX6's `gee_full` shot had the bar empty for one frame (`unit.fight_line_hp_gauge_in_range`
reproduces it with p4 1000 / max 100).

- **A-FIX5-01 (p4 = the character's HP, no floor).** The client treats the line HP as the player's
  HP: seeds the shown value from the HP getter, every drain tick writes slot 4 - 1
  through, and the HP item add writes the new HP into the fight table's slot 4 of
  the current round. `world::fight_params` sends p4 = the character's HP as it is (0..32767);
  `fishing.fight.hp_floor` is gone (a key left in a rules file is ignored). At 0 the line snaps
  (FightingFinishReq result 0, s4 = 0); the world now keeps a reported 0 for a lost
  fight. A won fight always reports HP > 0, and a 0 there (a rule test's all-zero stats) is still
  ignored. The original client's presentation is already ported: the lost clip 0x1A, the LOSE effect
  0x0D, sound 8, and FightingFinishReply 0, which keeps the avatar seated (A-G4B-01/02). O1 run 5
  shows the original doing the same against p4 = 100: no reeling, lost after 19.5 s, s4 = 0, and an
  empty HP bar (`oracle_pangaea_lost.png`).
- **A-FIX5-02 (offline decision: maximum HP 300).** The original server's HP numbers are lost. The
  maximum is set in `characters.start` (`hp` and `hp_max` both 300). A save with a smaller `hp_max`
  is raised on load, and its HP grows by the same amount, so a full character stays full. 300
  matches the largest HP item ("recovers 300 HP", 110012): one item refills an empty character. The
  shop's 130-300 HP items would make no sense against a maximum of 100. With 100 the good keyboard
  player of `unit.fight_sim` wins only 69 % of full-HP fights (table in §8). Decision by the
  FIX5 lane; the coordinator was told and can change it in `data/world_rules.json`.
- **A-FIX5-03 (HP regeneration, from the code).** FLMyAvatar's update runs the tension
  update while avatar is set (at StrikeFishReply, 0 at the end of the fight).
  Otherwise its timer adds dt. When the timer reaches s (ctor
  0x3ECCCCCD), it restarts at 0 and the HP grows, up to the maximum. That is 2.5 HP
  per second whenever no fight runs, seated or not; nothing else restores HP besides the HP items.
  The client does this in `MainGameProc::update`. The world mirrors it in
  `FishingService::regen_hp` (in a zone, outside the fight phase, same step and residual drop), so
  the next p4 is the HP the client shows. `world.fishing_line_hp` and the scenario
  `fix5_fail_state` check it. The client also copies the fight's HP to the HUD on the frame the
  fight ends, so a snapped line shows HP 0.
- **A-FIX5-04 (the danger zone is mostly not avoidable, faithful).** The port's arrow matches
  On each frame of the 0.03 s hit pause a hit
  turns the arrow back by `opp = clamp((17 - (size + FISH f5109 + tier) * 0.04545) * Opposition
  0.004, Min 0.003, Max 0.04`. FISH f5109 is 160..440, so opp is at most 0.037 and is the minimum
  0.003 for most fish (size + pull >= 374). One pull pattern turns the arrow by
  `(f5109 + tier) / 120` = 1.3..4.3 rad over 1-4 s. The danger zone is |angle| > 84 degrees.
  Holding the right key therefore spends about the same share of the fight in danger as no input:
  49 % against 52 % (`unit.fight_arrow_control`). A player who watches the arrow and reels only
  while it leans toward the pull gets 20 %, but the fight takes 37 s instead of 21 s. In the
  original the skill is to reel fast and on the right side, so the fight ends before the line HP
  runs out. GCORE's sentence was right; only the floor that covered it was wrong. The per-frame
  parts (A-FIX4-03) stay. Balance with p4 = HP 300 and FIX4's unchanged fight lengths (keyboard
  species means 13.1-30.7 s):
  - per fight from full HP: good keyboard 2039/2040 per level, careless keyboard 1954-1961/2040,
    no input 510/510 lost after 53-78 s;
  - eight fights in a row with 50 HP of regeneration between them (`unit.fight_sim_session`):
    keyboard 572/680, careless 378/680.

  The mouse scheme (L9's option, one circle per 0.25 s, so fights take about 3.4 x as long) wins
  945-963/2040; this is left to the user, together with A-FIX4-01's mouse note.

## FIX3: the catch display (`docs/fishing.md` "FIX3")

The user's bug "after a catch nothing shows the fish" was never ported (A-G4B-04 left it to a
G6u lane that never ran). FIX3 ports the Fish viewer and the catch list, the fish card and manual a
click on the viewer opens, the fish model in the hand at S8, the rod hidden at S8 and the real catch
effect.

- **A-FIX3-01 Catch effect (evidence: code).** status-1 branch pushes 0x0C before
  (`push 0Ch`; status 2 pushes 0x18, status 0 0x0D).
  The port pushed 0 (row 0 = B0001.I2E, the world-space "tournament 1st place"), which logged
  "effect 0 not drawn". Row 0x0C is WIN.I2E, a screen-space effect that G4b's 2D list draws.
- **A-FIX3-02 Catch list out of range.** throws the CRT "vector" error
  The viewer's index math never asks past the end; the port returns fish -1 there, which
  every caller treats as "no fish".
- **A-FIX3-03 An entry whose keep-net slot is empty.** The viewer draws the picture of the fish NOW
  in the entry's slot, not the entry's own fish id. Only selling, sell-all, cooking, the
  album and quests remove entries; a fish moved out of the keep-net any other way (ItemMoveReply,
  e.g. into the aquarium) keeps its entry. With that slot empty the original reads FISH row -1
  the port draws nothing for that cell.
- **A-FIX3-04 Clicks on the viewer cells.** The cells 7/8/9 are MFrames; the M library reports a
  mouse press on any control to its panel's handler, and does not test the event code for
  them (only buttons 5/6 test 0x10000). The port's MFrame is a plain image, so FlCRecentFishPannel
  takes the left-button press on a cell itself and fires the click (`hit_children_first`: its
  buttons 5/6 are still hit first). The exact event code the library sends was not traced.
- **A-FIX3-05 The fish card.** Its tick runs while is set: that is ShowAt's shown
  flag (sets `(panel + 8) + 0xC8`), cleared by Hide(class) and by the card's X. The picture
  box's is taken as "the cursor is over it" (it gets the GetCursorPos point), so the fish
  manual (FlCFishMenuPannel) is a hover over the picture. The card's draw sets its texts
  AFTER the base draw (they show from the next frame); the port sets them first. The place line is
  TXTDATA ;MapName[keep-net]: the original prints "(null)" when the index is past
  the list, and so does the port; the world's value in that field is L11's (coordinator note).
  Button 8 (cook) opens "Start cooking?"; its OK cooks the keep-net panel's selected fish
  not the card's - kept as is.
- **A-FIX3-06 Not ported.** The keep-net window's own path to the card (case 0x2082109
  with b 0/1: left/right of the keep-net window) and the second writer of the card's
  picture (the keep-net panel).
- **A-FIX3-07 No fish while it fights (evidence: code; replaces the brief's expectation).**
  FLFish's state lists (ctor): state 1 (hooked) never
  loads a model; the only caller of the loader is state 2's enter (S8). The render
  draws only when loaded. So the original draws the fish in the hand at S8 and not on
  the hook; the hooked fish is shown by its FGTWAVE rings and FIGHTPTC burst (G4c, X1).
- **A-FIX3-08 The model box of lift groups 4/5.** x the x extent of the model's bound
  box scaled; the box is the min/max of the mesh vertices, as A-L1-06.
- **A-FIX3-09 Size.** The fish is scaled by its length in cm x 0.01, so a 28.63 cm Perch
  is 0.29 units long next to the ~2.8-unit avatar: a small shape in the raised hand, as in
  oracle_pangaea_result.png.
- **A-FIX3-10 Other avatars (bots) lift their fish too.** FLOtherAvatar's state 8 begin sets
  the same hold data as the player's S8 (groups 2/3: -forward; groups 4/5 through group 4's branch:
  the seated matrix), but group 1 sets NO direction (keeps its old value), then the rod
  = 0 and FLFish state 2; its exit releases the fish and shows the rod. The size class
  comes from the bite size (on that avatar's FLFish), which replaces
  A-L6C-04's "always 1" for the show clip. `OtherAvatarsView::update` runs the lift on the state-8
  transitions; probes `/avatar/others/lifts`, `holding`, `list/N/fish_in_hand`, `size_class`.

## L4c: the tournament windows (`docs/tournament_rules.md` §7, `fl_2dui/panels/tmt_panels.*`)

- **A-L4C-01 (tags).** The class tags are those of GameInUI.mpd / classes_exe.json: 0x2082402 is the
  REVIEW frame (FlCTournamentRoomInfoFrame), 0x2082403 the create panel, 0x2082410 the password box,
  0x2082411 its "wrong password" message, 0x2072402 the participants list class. L4's handler
  constants broadcast the original's values; only their labels and the old §7 table were wrong.
- **A-L4C-02 (modal password box).** turns on the sub-object of 0x2082410 / 0x2082411
  like the message boxes' modality (A-U1-02). Ported as: while one of them is up, mouse
  presses outside it are swallowed (`tmt::modal_filter`); keys still reach the focused box.
- **A-L4C-03 (whole glyphs).** In the original's review frame the left-aligned boxes show only the
  characters that fit whole ("1Number of", "Biggest fish cau", RE/oracle/runs/l4_tmt1/s05_row.png);
  the tournament frames cut their left-aligned one-line texts that way. U1's EditBox (pixel clip) is
  unchanged for the other screens.
- **A-L4C-04 (the original's LF advance varies).** The original centres "%s
" texts 5 px apart
  between its own captures: the HUD's "Larvae" starts at x 17 in oracle_sanctuary_enter.png and at
  x 22 in every capture of run l4_tmt1, and the member frame's "All" sits 5 px right of ours. We keep
  the HUD rule (the LF's GDI advance counts, which matches the earlier capture); the oracle check
  masks that one box (the member frame's Rank, ControlID 5).
- **A-L4C-05 (a private hosted room, tests only).** `tournament.host_room.password` (default "": public,
  as A-L4-02). tests/data/l4c_private_rules.json sets "1234" so the password box and its refusal run
  for real; the original game had player-made private rooms.
- **A-L4C-06 (system lines before the HUD).** The chat log is a global in the original:
  TMTCreateNotify's "Marlin created a new tournament room right now." arrives with the zone entry,
  before FLGameInControl's Init, and is in the oracle captures. Lines of state 7 that come before the
  HUD exists are kept and put into the log by Init (`GameInControl::early_lines`).
- **A-L4C-07 (chat tab).** sets MainGame and sends message 5 with the tab to the
  chat lists; the TMT handlers call it with 1 in a room (the "Tournament" tab, id 0x12, as
  oracle_tournament_room.png shows) and 0 when leaving. The HUD's chat lists now take that tab.
- **A-L4C-08 (not ported).** The lists' scroll bars do not move the rows (a room shows 10 of at most 20
  participants; the original's scroll is 0 in every run we have); the password
  box's invitation mode (no TMTInviteReq exists offline) only logs. The double click on a
  room row (review + join) is ported but not exercised: the scenario runner has no double
  click.
- **A-L4C-09 (the clock).** measures with QueryPerformanceCounter from the show of the big
  ranking; the port counts the frame time (L4's `tmt_clock_tick`); display only, the end comes from
  TMTFinishNotify.
- **A-L4C-10 (the pier).** On the Tournament map the camera at the spawn looks away from the pier and
  its chairs, and a click on the pier's planks hits nothing (the ray starts inside the pier's
  height-mesh sphere, and the port ray-sphere test rejects such a ray). The player turns the camera with a right-button
  drag (as the oracle notes say for the original) and clicks a chair. The
  original run l4_tmt1 did not reach a chair either; the scenario does it with real input.

## FIX6: the gee bars, the critical hit, the fish skill (`docs/fight.md` section 5)

User issue 5: "My superpower bar never fills. The fish's bar does fill, and sometimes resets at 4
bars, but it has no effect on anything."

- **A-FIX6-01 (the user gee, root cause).** The combo path was already right: with the scenario
  runner's injected keys in a hidden WARP run, 14 of 14 Space presses timed on the yellow ring
  (pattern progress 0.85..1.0) gave COOL / GOOD, 14 sparks and 41 user gee (`fix6_superpower`).
  Nothing in our input path blocks it. The user's session log has no COMBO effect (rows 0x2C /
  0x2D), so no Space press landed in the ring's last 20 %; BAD judgements were not logged then
  (FlCFightingCombo now logs every judgement). The original teaches it only through the random system-chat
  tips at levels <= 10 (GAMEINMESSAGE 0xA8 "Use the [Space Bar] to fill up your Combo Gauge!", 0xA9,
  0xAA "Press [1] to use your special power and deplete your Combo Gauge.", 0xA3 / 0xA4 on Luck /
  Focus Power; FlCSystemChattingPannel: every 10 s one of 0x89 + rand() % 0x3B), which
  were already ported; the guide popup (GUIDEMESSAGE) and the fight panels have no Space / '1' hint
  (the combo panel's "point" / "road" controls stay hidden in the original too). What the full bar
  did was missing: the '1' key logged its tier and nothing else (A-G4B-04).
- **A-FIX6-02 (critical hit).** Ported from the original code (`fl_objects/tension/fight_skills.*`):
  damage = ftol(focus power * (3 tier + 2)), off the fish distance with no clamp (<= 0 is the catch
  of the S6 update), + score / total gain (FightingFinishReq's score grows with it), the damage
  digits, mood 7 (TB_FISH_014/015) or for tier 3 USKILL_001_01 and the face hidden, sound 0xD for
  tier 3, the 1 s record and FlCFightingContol (written only). The digits read
  arrow, which sets to the damage around the effect calls; the port carries the
  value in the event (`Event::f`). The damage is on the client's distance only: the world does not
  check it (FightingFinishReq carries the score, `docs/server_rules.md` §8).
  "Focus Rate" (the tip's "Focus Power and Focus Rate") is not; it sets the line
  tension zones.
- **A-FIX6-03 (the fish skill).** Type ((rand() % 123456789) / 1000) % 3 from
  the fishing core's MsvcRand (A-GC-05): 0 flee (5..10 s, the arrow and the face hidden, FISH_SKILL_001
  CLOSED then OPEN 0.4 s before the end), 1 recover (5 s, the fish swims away by distance0 * 2..4 %
  at 1, 2, 3, 4 s, at most distance0), 2 resist (4..10 s, avatar: the arrow's new
  patterns cue the side with 0x1F / 0x20, the reel turn flags cleared). The fish gee
  stops growing per second until the list is empty; the 3.334 of a pattern
  without Space still adds (has no check), so a new skill can start during one, as in the
  original. Avatar lives in `FightSkills` and goes to the arrow through
  `ArrowContext::input_enabled` (TensionSystem::animate); FightingReset sets it back to 1.
- **A-FIX6-04 (face images).** loads the images of moods 4..7 (TB_FISH_008..015) into the
  face's second list when the mood starts; `TensionView` loads all sixteen once and draws the
  absolute index (kFaceMoods now has the eight rows).
- **A-FIX6-05 (digit cells).** sets the atlas cell of the digit effects (for
  F_CRI_NUM*, for COMBO_NUM_*: grid mode, the cell, hides a leading
  zero; uvs). Before FIX6 every digit showed the atlas's first cell ("0"), the combo
  count too.
- **A-FIX6-06 (not drawn).** EFFECT rows with stay undrawn (A-G4B-03's limit):
  FISH_RERY_001 (0x1C), FISHBALL_PONG (0x1E), FISHBALL_ORA01_LEFT / RIGHT (0x1F / 0x20); they are
  logged "not drawn". The skills' other presentation (FISH_SKILL_001 / 002, the face moods, the
  hidden arrow, the sounds) is drawn and played.

## FIX7: the pool fish and the wait before a bite (`docs/server_rules.md` §7, `docs/world_scene.md` §6)

User report: the fish in the water are frozen (issue 3), and a bite comes right after the cast
(issue 4).

**Issue 3: not reproduced; the port already matches the original.** The Sanctuary's four
`NPC\N008_Fish.i3d` (flag 0x4000) have one clip, IA001 (frames 0..100, two skinned fish whose
root bones move along z 0.48 -> 0.65 -> 0.48 while their bodies bend). starts
IA001/IA002/IA003 by `rand() % clip count` when the clip has stopped (always IA001 here), and
advances every visible animated NPC by dt * 30 frames. Nothing else moves them. Seated on
seat 0 (the user's seat), our fish 757 plays IA001 in a loop and its pixels change between shots 25
clip frames apart (`scenario.fix7_pool_fish` + `.shots`, probe `/avatar/npcs`). Paradise's FLM fish
path (LeHMap) is NOT for the decorative fish: its only reader
is (from the message handler), which creates the "fish god"
FLMonsterFish at MainGame. Our world never sends that message (docs/effects.md §6). This
corrects the A4b report's "ambient swimming path for the decorative fish".

**Issue 4, root cause (confirmed):** W4 counted the 3-10 s bite delay from ThrowCorkReq. The cast
clip lands the cork 6 s after the cast for C01 (PC001/PC002 frames 10 -> 190, table
30 fps), so most bites came while the cork was flying or just as it landed. The client
does not report the landing (FightingMotionTrade 8..11 is sent when the cast clip STARTS,
0xD is the impatience clip), so the world adds the flight itself.

- **A-FIX7-01 (offline decision; the original server's wait is not in the client).** The bite is
  sent at `flight + wait` after ThrowCorkReply. `flight` = the cast clip's landing time for the
  caster's body (CHARACTER id = `CharacterRecord::slot`) and the cast motion the client sends next
  (`FishingService::on_motion`; before it arrives, the body's longest of PC001/PC002).
  `wait` = `min + (max - min) * clamp(0.5 u + 0.3 [the bait does not attract the species] +
  0.2 (1 - the species' share of the map's effective pool)`, with `u` the cast's uniform draw
  (roll_bite's `delay_s`, draw order unchanged) and `bite_delay_s` = [5, 15]. The real pools give
  6.3-15 s after the landing: about 9.2 s mean with a matching bait, 12.3 s without
  (`world.fishing_sim`). Client evidence for the size of the wait: the float's impatience clip
  0xD comes only every 15 +- 2 s at 30 %, so the client expects waits of that
  order; the oracle's 5-7 s (run5) came from our own W4 server. Pinned test rules ([12, 12]) give
  exactly 12 s after the landing.
- **A-FIX7-02 (data quirk).** Two entries are below their clip's first frame (C02 PC002
  frame 200 of 620..900; C03 PC003 frame 70 of 80..120): the client then flags "landed" at once.
  The world uses C02's PC001 time (4.8 s) and C03 PC003's clip length (1.33 s), so the bite still
  waits for the visible landing.
- **Bots** (world/bots.cpp) still count `roll_bite`'s delay from their own cast; with the new range
  that is 5-15 s (L6's code, not changed here).

## FIX9: the beginner bite (evidence: code)

- **A-FIX9-01 The beginner flag is on for every player (port bug, fixed).**, which creates
  the player's avatar, with `push 1`, so avatar in normal play.
  The tutorial sets it. The level decides what the flag does: the cork's bite clip
  loops until the strike up to level 10 (the bite branch of the cork pick), and the cork window
  shows whether the cork is inside its strike window below level 21. The port never set
  it, so every player got one bite clip, then the automatic late miss (StrikeFishTrade 0 and the
  strike/fail clips: "the game pulled by itself"), and no cue. A level-2 user missed 7 bites in a
  row this way (session 2026-12-06). `scenario.fix9_beginner_bite`: a level-1 bite waits 15 s
  without input, then one Space in the window hooks; without the fix it fails with the late miss.
