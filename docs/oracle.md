# Original-client oracle (phase O1)

`tools/fc_worldd` serves our world service (`world/`, the same library the rewrite runs
in-process) over TCP to the **original** client `FishingChamp_local.exe`. It does two jobs:

1. **Byte check.** Every frame in both directions is logged and decoded with the W1 codec. A frame
   whose body our codec cannot decode exactly (too short, too long, unknown opcode) is flagged.
2. **Reference captures.** The original client is driven into the world, and its window is
   captured. Before O1 the only references were Map Select and Character Creation.

Captures live in `..\oracle\`, the `oracle` folder next to the repo (never overwritten, see §5).
Paths below that start with `..` are relative to the repo root.

## 1. Parts

| File | What |
|---|---|
| `tools/fc_worldd/tcp_bridge.*` | TCP framing adapter. It listens on the login port (4000) and on one port per enabled map server (`127.0.0.1`, 4100 + slot, A-W2-04). It copies socket bytes to and from the world's in-process links: an accept on 4000 calls `connect_login()`, and an accept on port P calls `connect_game(host, P)`. It has one thread, with one `select()` round per `step()`. |
| `tools/fc_worldd/frame_log.*` | `FrameSplitter` (rebuilds `u16 op, u16 len, body` frames from any TCP segmentation), `inspect_frame` (catalog name and exact decode), the log line format |
| `tools/fc_worldd/compat.*` | Opt-in adapter workarounds for world bugs the original client trips on (§4). They are named rules, and every dropped frame is logged. |
| `tools/fc_worldd/main.cpp` | `fc_worldd.exe` CLI |
| `tools/fc_worldd/oracle_client.py` | Window driver for the original client: launch, click, drag, key, type, client-area capture, log wait, kill |
| `tools/fc_worldd/play_original.bat` | One-click launcher for a human player (§3). A copy is at `..\play_original.bat`. |
| `tests/world/test_worldd_tcp.cpp` | `world` label tests: frame splitting byte by byte, layout-mismatch flagging, the compat rule, and a full loopback TCP session (login → ServerList port → game socket → create → select → zone join; every frame decodes cleanly, in the A-W2-01 order) |

## 2. Running the oracle (automated captures)

Prerequisites:
- Nothing may listen on 127.0.0.1:4000 or 4100–4110. Close `stub_server.py` and any other `fc_worldd`.
- No window may be titled exactly `FishingChamp`. The original is single-instance by that title
  (WinMain) and quits silently, and our rewrite's window and some terminal tabs use the
  same title. `oracle_client.py launch` refuses to start when such a window exists.
- Nobody else may use mouse or keyboard while the client is in the foreground. Input goes to the
  foreground window: in run 2 a second actor created and selected a character ("ogkai") in our
  session, and those frames are visible in `runs/run2/frames.log`.

```bash
B=build/win64/bin/Release
R=../oracle/runs/<name>
$B/fc_worldd.exe --profile-dir "$R" --no-level-gate --time 12:00 &   # frames -> $R/frames.log (no --compat needed any more)
O="python -I tools/fc_worldd/oracle_client.py"
$O launch --backup-dir ../oracle/prev_client_logs   # copies the old client Log.txt first
$O log --wait "Receive GS Key" --timeout 60        # login + ServerList + CheckIn done (state 2)
$O click 225 310                                   # Map Select: The Sanctuary tile (connects at once)
$O click 175 247; $O click 410 583                 # Char create: avatar 1, "Create Character"
$O type Oracle; $O click 680 480; $O click 503 436 # name, OK, dismiss "Character created."
$O click 170 728                                   # EXIT -> character select
$O click 160 171                                   # select the character
$O click 625 445                                   # "1 Channel" = CharSelectReq + ZoneJoinReq
$O log --wait "Begin StateMainGame OK!"            # state 7
$O shot ../oracle/oracle_<map>_enter.png
$O kill                                            # always end with this
```

Client-area coordinates (1024x768 window). Map Select tiles: Sanctuary (225,310), Bamboo Forest
(800,505), Ready (800,608). In the world: left-click walks, a right-button drag
(`drag x1 y1 x2 y2 --right`) turns the camera, and a left-click on a chair walks there and sends
TakeChairReq.

**Launch method (non-destructive).** The patched copy differs from the installed exe only in the
login host string (file offset): `218.145.55.164` becomes `127.0.0.1`. It is
started from `..\` with the install folder as its working directory.
It loads the DLL copies next to it and the data from the working directory. Nothing is copied into
the install folder. The client writes `Log.txt`, `nb.log` and `exception.log` into the VirtualStore
(`%LOCALAPPDATA%\VirtualStore\Program Files (x86)\Gamescampus\FishingChamp\`). `launch
--backup-dir` saves the previous `Log.txt`/`nb.log` first. `nb.log` (network log) and
`exception.log` are where the client reports handler exceptions.

**Capture.** `shot` brings the window to the front and grabs ONLY the client rectangle
(`GetClientRect` + `ClientToScreen`, DPI aware, Pillow `ImageGrab`). It refuses to overwrite an
existing file.

`fc_worldd` options: `--game-dir`, `--profile-dir` (save file, `fc_worldd.log`, `frames.log`),
`--rules`, `--no-level-gate` (A-O1-03), `--time HH:MM` (fixed server clock), `--login-port`,
`--frame-log`, `--hex N`, `--compat LIST|all`, `--seconds N`.

Frame log line: `<ms> C->S|S->C <link> #<seq> 0x<op> <Name> len=<n> [problem] | <hex>`. The
problem is `UNKNOWN OPCODE`, `DECODE FAILED: ...` or `LAYOUT MISMATCH: decoder used a of b bytes`.
Connection events and compat drops are lines with `----`.

## 3. Playing the original client yourself

Double-click `tools\fc_worldd\play_original.bat`. It:
1. refuses to start if `FishingChamp_local.exe` or `fc_worldd.exe` is already running;
2. starts `fc_worldd` in its own console window with the persistent profile
   `..\oracle\user_profile` (characters survive restarts) and
   `--no-level-gate` (no compat rule: the world needs none since A-W2-18), with the real wall clock.
   `--profile-dir` is always passed, so characters are never written to the default folder;
3. starts the original client exactly as the harness does (same exe, same working directory).

There is no automation and no window driving. To stop, quit the game (F4 / Exit), then close the
`fc_worldd` console. The launcher uses the `fc_worldd.exe` of the `phase/o1` build tree. Set
It uses `build\win64\bin\Release\fc_worldd.exe` of the checkout it sits in when that exists,
else the `phase/o1` worktree build (`..\rewrite-wt\o1`); `FC_WORLDD=<path>` overrides both.
It prints the server exe and profile folder it uses.

Tested: the launcher brought the client to Map Select via our server ("Receive GS Key: 20070601"), and the user played a session with it. It waits with `ping`, not `timeout`, because `timeout.exe` fails when stdin is not a console.

Expect what our world supports today: login, map choice, character create/select, entering every
map, and walking. Seating, fishing, shops and friends are not answered yet (§4).

## 4. Results (2026-11-15, world = main through W3, R3)

Four oracle runs (`oracle/runs/run1..run4`) produced 209 frames: 107 client → server and
102 server → client. **No frame in either direction was flagged.** Every body the real client sent
decoded with our layouts using exactly `body_len` bytes, and the real client accepted every frame
we sent at the byte level. That includes the 113-byte W3 starter-kit ItemListNotify: the avatar
holds the rod.

The client reached **state 7 ("Begin StateMainGame OK!") on The Sanctuary (map 0) and Bamboo
Forest (map 6)** through our server (`runs/run3/client_Log_*.txt`, `runs/run4/client_Log.txt`).

### Incompatibilities found in the first pass (status after the fishing-loop pass in §6)

| ID | What happens with the original client | Evidence | World-side fix |
|---|---|---|---|
| **O1-BUG-1** | W2 pushes **ZoneListReply 0x3F right after GSLoginReply**, while the client is still in state 2. The original handler fills the zone table and then calls a method of the in-game UI object, which does not exist yet, so it throws. `PacketManager::execute` logs `[fatal] PacketManager::execute - Player(768) Packet(ZoneListReply:63)` (nb.log, also `exception.log`), and `Connection::processInput` drops the rest of the receive buffer. The **ChannelListReply behind it is lost**, and the client hangs on "Connecting / Please wait" in Map Select. | run1 (`runs/run1/`, no compat); lines after the loop | Do not push 0x3F in the GSLogin answer. Send it only as the reply to ZoneListReq (0x3E). The real client sends ZoneListReq itself when the character screen opens (`runs/run3/frames.log` #17) and handles the reply there ("Zone List Reply Success!"). GSLogin then answers `0B, 33 (+78/12D per char), 3D`. Update server_rules.md §2 rows 11–14, A-W2-01 and `world.session_fresh`. The rewrite's own handler port should not depend on the early push either. |
| O1-BUG-2 | **TakeChairReq (0xC9) is unanswered.** The client walks to the chair, highlights it and sends `C9 01` (seat 1), then waits forever: no TakeChairReply, so no seating. | run4 #42; `oracle_sanctuary_chair_no_reply.png` | W4: TakeChairReply 1 + FishingReadyNotify(objid) (PLAN W4 sequence) and TakeChairNotify. |
| O1-BUG-3 | **MoveReq (0x6A, 25 B) and MoveCompleteReq (0x6C, 13 B) are unhandled** (33 each). The client walks locally without a reply, but the world never learns the player's position (`/player/pos` stays at the spawn), and the logs fill with `[net] unhandled`. | runs 3–4 | Store the position from MoveReq (from-xyz, to-xyz, flag) and MoveCompleteReq (xyz, flag). Decide whether MoveOKReply / MoveErrorReply is expected: the client moved fine without it, so trace the handler before sending one. Broadcast MoveNotify/MoveCompleteNotify only when other players exist (L6). **Fixed in L6** (position stored, relayed to the other sessions; docs/server_rules.md §13). |
| O1-BUG-4 | **FriendListReq (0x235, empty)** is sent on every zone entry and is unhandled. The client did not visibly need the reply. | runs 3–4 | Reply with an empty FriendListReply (L10 can fill it). |
| O1-BUG-5 | **CheckOutReq (0x0C, empty)** is unhandled. It was seen once during the stray-input session in run 2, so the trigger is not traced. | run2 #21 | **Fixed (FIX2).** Senders: the select screen's Back and every MAP-SELECT. The world answers CheckOutReply {1}; the original returns to Map Select (run `fix2_sysmenu`). |
| note | Pressing Enter on character select without a selection sends **CharSelectReq with an uninitialised name** (`08 C9 1F 3D 44 65 1F 3D D0`). The world answers status 0 and echoes it, and the client logs "Character Select Reply FAILED!". That is harmless and matches the original behaviour. | run2 #22–23 | none |

Status: O1-BUG-1 **fixed in world/** (A-W2-18); O1-BUG-2 fixed by W4; O1-BUG-3 **fixed**
(A-O1-05, position recorded, no reply); O1-BUG-4 and -5 still open (harmless).

**Adapter-side (legacy, OFF by default).** `--compat zonelist-solicited` stood in for O1-BUG-1 before the world fix:
an unsolicited ZoneListReply on the game link is not delivered and is logged as `NOT delivered`.
ZoneListReplies that answer a ZoneListReq pass. Remove the rule once W2 is fixed.

### Other facts the original confirmed

- LoginReq is 15 bytes of zeros (empty id/pw, A-W2-03). The CheckInReq u32 is garbage. GSLoginReq
  carries an empty login name + the gs_key.
- Clicking a Map Select tile connects the game socket at once. No Ready click is needed.
- Clicking "1 Channel" on character select sends CharSelectReq, and the CharSelectReply handler
  sends ZoneJoinReq `{channel_id, 0}` with channel_id = map*100+1 (1, 601), as A-W2-07 expects.
- The original reads ZoneJoinReply spawn (x, z) and adds the terrain height. Both maps spawned
  on land at the A-W2-05 points.
- GameTimeNotify hour 12 is displayed as "AM 12:00" on the HUD (client display rule, G6u).
- With the W2-only world (no items) a chair click shows "Need to equip a fishing rod before
  sitting." (client pre-check). With W3's starter kit it gets past that check.

## 5. Captures (`..\oracle\`)

| File | What |
|---|---|
| `oracle_charcreate_filled.png` | Character Creation, Cory selected, name "Oracle" typed |
| `oracle_charselect_with_character.png` | Character select with our character listed and selected (The Sanctuary) |
| `oracle_sanctuary_enter.png` | State 7 on The Sanctuary right after entry (W2 world: no rod) |
| `oracle_sanctuary_enter_with_rod.png` | The same with the W3 starter kit (rod in hand, guide NPC popup) |
| `oracle_forest_enter.png` | State 7 on Bamboo Forest after entry (guide NPC popup) |
| `oracle_sanctuary_chair_no_reply.png` | Chair clicked, TakeChairReq sent, no reply (O1-BUG-2), so not seated |
| `oracle_bots.png` | L6: NPC fishers of our world in the ORIGINAL client: Minnow and OldSalt seated on the Sanctuary dock chairs 0/1, a line and cork out (run `runs/l6_bots3`) |
| `runs/run1..4/` | per run: `frames.log`, `fc_worldd.log`, `profile.json`, step screenshots, client `Log.txt`/`nb.log` copies |
| `prev_client_logs/` | the client's VirtualStore logs as they were before each launch |
| `user_profile/` | the save of the human-play launcher (§3) |

| `oracle_aquarium_enter.png` | L1b: the real client in state 5 (AquaSelect screen) on our world: keep-net "Net 02/20", "Aquarium 01/10" with the exhibited fish, the aquarium list (Basic aquarium, Reef) |
| `oracle_aquarium_exhibit_too_long.png` | L1b: the client's own length check "Fish greater than 10 Cm can not be put in this aquarium" (tank ITEM v54, A-L1B-12) |
| `oracle_aquarium_shop.png` | L1b: AquaShop.mpd, "Seaweed theme", "Reef 1/11", the UPgrade machine (A-L1B-03) |
| `oracle_aquarium_exhibit.png` | L1b: "Put them all into aquarium": ItemMoveReq {10, 1, 3, 0} accepted, Net 01/20, Aquarium 02/10; the 40 cm fish refused by the client (30 cm Basic Tank) |
| `oracle_aquarium_tank.png`, `oracle_aquarium_feeding_panel.png` | L1b: the tank view (AquaMain.mpd, AQ_ST01) with the two fish swimming after AquaStatusReq; the feeding panel |
| `runs/l1b_run1`, `runs/l1b_run2` | L1b runs: 35 + 40 frame-log lines, **0 flagged**; profile seeded from `world.aquarium_session` |

Fishing-loop captures (§6): `oracle_pangaea_seated.png`, `oracle_pangaea_cast.png` (cork
floating), `oracle_pangaea_bite.png`, `oracle_pangaea_fight.png` (tension HUD right after the
strike), `oracle_pangaea_fight_reeling.png` (mid-fight), `oracle_pangaea_result.png` (catch
celebration + chat line), `oracle_pangaea_lost.png` (lost fight: knocked down, HP 0),
`oracle_pangaea_enter.png`, `oracle_sanctuary_night.png` / `_seated_night` / `_risen_night`
(22:00), `oracle_shop.png` (buy tab), `oracle_shop_sell_fish.png` (sell tab with the client's
prices), `oracle_inventory_cloth.png`, `oracle_inventory_equip.png` (starter kit: float, hook,
bait x16, rod). Run folder: `runs/run5/` (frames.log .. frames4.log, fc_worldd.log, client logs).

Camera note for R3/G3 comparisons: the follow camera's yaw at entry is not fixed between runs (the
two Sanctuary entry shots face different ways from the same spawn), so compare with a loose
threshold or align the yaw first.

## 6. Fishing-loop pass (2026-11-16, world = main through W4 + the fixes below)

Run `runs/run5`: one profile, four server starts, `--time 12:00`, `15:00` and `22:00`, and **no
`--compat`**. It produced 113 client→server and 184 server→client frames, with **0 flagged**, and
nb.log has no errors. The original client reached state 7 on **Pangaea** and **The Sanctuary**
without any workaround, then ran the whole loop on our server:

1. walk → chair (TakeChairReq/Reply) → FishingReady
2. cast (ThrowCorkReq/Reply, UsedItemNotify bait -1) → BiteFishNotify
3. strike (StrikeFishTrade 1 → StrikeFishReply) → FightingStartTrade → FightingFinishReq →
   FightingFinishReply (catch: keep-net, chat line, Fish viewer; loss: status 2, avatar knocked down)
4. UpdateGold / UpdateExp / LevelUpNotify / ChangeDurability
5. STAND UP (RiseChairReq/RiseChairNotify)
6. shop (ItemBuy refused with status 6 "Level too low", SellAllFish) → inventory

### Incompatibilities found in this pass

| ID | Opcode / field | What the real client did | Fix |
|---|---|---|---|
| O1-BUG-6 | 0x73 UpdateExpNotify `progress_f32` and 0x33 MyCharList rec b | The world sent 0.25 for 25/100 exp, and the HUD showed **000%** (prints the value as a percent). | **Fixed** in world: the wire carries a percent (A-O1-04). Oracle: 078% at 78/100. |
| O1-BUG-7 | 0xDA FightingFinishReply value / 0x12E FishList value / 0x13F SellAllFishReply | The sell panel showed 1,030/2,654/2,195/735 Ping, but SellAllFish paid the exp-sized value (+78 for four fish). | **Fixed** in world: stored value = `fish_sell_price()` (A-O1-06). Oracle: shown 5,584, paid 5,584. |
| O1-BUG-8 (adapter) | bite timer | fc_worldd ticked the world with dt = 0: ThrowCorkReply arrived, but no BiteFishNotify ever followed. | **Fixed** in tcp_bridge (A-O1-07). |
| note | 0x0134 ItemBuyReply status 6 | A level-1 character buying Turtle Ballon (0x0101D3) got "Level too low to purchase item." | World rule working as designed (ITEM level). |
| note | 0x0235 FriendListReq | Still unanswered (one per zone entry), with no visible effect. | Open (L10). |
| note | 0x00D8 FightingMotionTrade | Sent after every cast (`objid, 8/9`). It is unhandled by design: it is a trade notification for other players. | None. |
| note | client auto-play | After the first fight of a session, the client went on by itself for three more rounds (walk back to the chair, sit, cast, strike, fight) while no input process of ours was running. It happened in two sessions, with the same seed and the same fish. The origin is not traced: possibly a DirectInput backlog from the scripted mouse circles, or a client feature. The server answered every request correctly. | None (observation). |

After the fixes, exp, level and gold agreed between client and world: LV.2 at 100 exp, and
"Perch 28.63cm is added to net. You earned 25 experience points" matched the world's +25 exp.

## 7. L6: other players and NPC fishers in the original client (2026-11-16)

`fc_worldd` now loads the chairs (W4 seats) and the bot map data (L6) from the game folder; the
world clock runs on real time (O1-BUG-8, §6). Three runs (`runs/l6_bots`, `l6_bots2`, `l6_bots3`, rules files next to
the frame logs: shorter prewarm/arrival; `l6_bots3` lets bots use the chairs next to the spawn so
they are in view): the original client rendered the bots from AddPCNotify (name tag, level, avatar,
rod), walked them on MoveNotify, seated them on TakeChairNotify/PCStateNotify facing the water,
showed their lines and corks on ThrowCorkNotify + motion 8/9, bent rods in the fight, and printed
our FishUpNotify as the zone notice ("Hooky caught a 34.68Cm Striped Shinner"). `l6_bots3`: 169
frames, 0 flagged (no unknown opcode, no decode or layout problem); the client's Log.txt and nb.log
have no error line and exception.log was not written (copies `client_Log.txt`, `client_nb.log`).
Step pictures: `runs/l6_bots2/s02_walk.png` (Bobber walking off), `runs/l6_bots3/s02_dock.png`
(two bots fishing, one walking), `s04_later2.png` (a bent rod mid-fight).


## 8. L4: a tournament in the original client (2026-11-16)

Run `runs/l4_tmt1` (`fc_worldd --rules rules_tmt.json`: 12 s per tournament minute, `--time 12:00`,
`--no-level-gate`): 391 frames, **0 flagged**; exception.log was not written, nb.log has no error.
The original client picked the TOURNAMENT MAP tile, created "Champ" and entered map 10. On our
TMTCreateNotify it printed "Marlin created a new tournament room right now." and showed the bots
Marlin, Sculpin and Gudgeon fishing. The T key opened the room list ("1 ready Let's get fishin'!");
a row click sent TMTReviewReq, Participate sent TMTJoinReq {1, ""}; the room frame showed our
TMTJoinReply values (Rank All, 5Num, 5Min, Goal "Biggest fish caught", Fee 100) and the participant
list from TMTUsersNotify with the PlayClass names of the grades (Pupae Marlin, Larvae Sculpin,
Shrimp Gudgeon, Larvae Champ, 04/05). Ready -> TMTReadyNotify; the bot master started
(UpdateGoldNotify 900, TMTStartNotify): "The tournament has started.", the live ranking with
TIME 04:56 and our TMTRankNotify values (Marlin 30.76Cm). TMTFinishNotify brought the TOURNAMENT
RANKING panel: 1 Sculpin 87.68Cm 200 Ping, 2 Marlin 61.39Cm 120 Ping, 3 Gudgeon 28.89Cm 80 Ping,
4 Champ 0.00Cm, and the RANKING LIST. Closing the room frame sent TMTExitReq + TMTListReq; a second
round (join, ready, start, finish) ran the same way. The player did not fish in this run (the
tournament chairs were not found on screen in the time); player catches are covered headless by
`world.tournament_real`. The client's clock showed 04:07 when our 1-minute round ended (A-L4-05).

| File | What |
|---|---|
| `oracle_tournament_list.png` | the room list (T key) with the hosted room |
| `oracle_tournament_room.png` | joined: room info + participants with grades |
| `oracle_tournament_ranking.png` | running: TIME, live ranking, MY INFORMATION |
| `oracle_tournament_result.png` | finished: TOURNAMENT RANKING with prizes + RANKING LIST |
| `oracle_tournament_review.png` | (L4c) a row clicked: the review block INFORMATION (a copy of `runs/l4_tmt1/s05_row.png`) |

**L4c: our windows against these.** `tests/scenarios/l4c_oracle_check.py` crops each window of our
`l4c_tournament_ui` shots at its position and compares it with the same crop of these
captures, where the frame picture is opaque plus every pixel in the text colour of either image.
Masked: only boxes whose content legitimately differs (the ranking clock and rows, the result rows
and list: other catches; the member frame's centred Rank, A-L4C-04). Results (2026-11-16): room
list RMSE 0.060, review 0.007, room 0.013, participants 0.000, ranking 0.000, result 0.005, ranking
list 0.011; max channel difference 1 everywhere (alpha-blend rounding).

## 9. LUI: the quest and cash shop windows in the original client (2026-11-16)

Run `runs/lui2` (`fc_worldd --no-level-gate --time 12:00 --rules rules_lui_quest.json`, the copy of
`lui_rules.py`'s `lui_quest.json`: the Sanctuary spawn below the quest NPC). The client created
avatar 1 "Oracle", talked to the quest NPC (a click walks there, the next one talks: the offered
list and the portrait), opened the offer, accepted it (StartQuestReq 01 / Reply 1), opened the
progress with the HUD Quest button ("Go catch 3 Pale Chubs!", "Pale Chub 0/3", Give up), then the
Cash Shop button (CashRefreshReq / Reply 50,000) with its four tabs and ExpPower's buy dialog.
Every frame decoded cleanly. The captures are `runs/lui2/*.png` (listed in `docs/lui.md` §3);
`tests/scenarios/lui_oracle_check.py` compares our run of the same steps with them.
