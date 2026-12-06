# Fishing logic (GCORE)

The client half of fishing, ported from FLMyAvatar / FLTensionSystem as headless C++: no
rendering, no sockets. Each frame it takes input and returns messages and events; G4a/G4b draw,
play and send them. Library `fl_fishing` (`fl_objects/fishing/`, `fl_objects/tension/`), linked
into `fl_objects`. Assumptions: `docs/assumptions.md` (A-GC-01..12). Server feedback:
`docs/server_rules.md` §8.

## Files

| File | What | Original |
|---|---|---|
| `fishing/fishing_core.*` | `FishingCore`: FSM S2..S13, click handler, reply hooks, fight input, finish | table; states listed in the header |
| `fishing/strike_detector.*` | `strike_step()`: the hook-set detector, pure | |
| `fishing/aim.*` | `aim_step()`, `cast_style()`, `cast_power()`, `cast_precheck()` | |
| `fishing/cork_bite.*` | `pick_cork_clip()`: which "Cork_ABC" clip (and strike window) follows a bite | (CORK.FOB) |
| `fishing/fish_on_hook.*` | fish block at avatar: id, size classes, fight distance | |
| `fishing/reel_input.*` | reel vector, quadrant flags, turns for keyboard and mouse schemes | |
| `fishing/fight_params.*` | `FightParamSource` + `FishColumnStandIn` (A-GC-10; the game uses W4's `world::fight_params`) | StrikeFishReply fields |
| `fishing/anim_port.*` | `AnimationPort` (what the FSM asks of the models) + `HeadlessAnimator` | |
| `fishing/fishing_tables.h` | every constant and table, with its VA (checked against the exe) | |
| `fishing/fishing_events.h` | `OutMsg` (7 C->S messages + CollectBaitFinishReq), `Event` list | Send* |
| `fishing/net_adapter.h` | `to_net_message()`, `send_all()` -> fl_network senders | generated senders |
| `tension/tension_arrow.*` | the fight: pull patterns, hits, danger zone, line HP | |
| `tension/tension_system.*` | enable/visible/animate/reset, round triggers | |
| `tension/tension_hud.*` | Status, Bar, FishFace, Round state (Combo: flags only, A-GC-08) | |
| `tension/fight_table.h` | 50 slots x p0..p4, stored `v*100>>2` | |

## How a catch flows (messages in **bold**)

1. G3's sit flow ends -> `enter_seated()` -> S2 begin: **FishingReadyReq**. Sit clip 6 ends -> ready 7.
2. Mouse x aims (0.00305 rad/px, clamp +-0.61). Left button **up** -> cast checks -> **ThrowCorkReq**(x, z, power table).
3. `on_throw_cork_reply(1)` -> S3: cast clip 8/9 (style by |angle| <= 0.35) + **FightingMotionTrade**(8/9), cork lands (frame table), float clip 0xC, impatience clip 0xD (+ motion) every ~13-17 s at 30 %.
4. `on_bite(objid, a, fish, size)` -> fight distance = size x f5106 -> S4: clips 0xE, 0xF; the cork plays "Cork_0xx" (nibble, no window) and/or "Cork_ABC" (window row ((A*3+B)*7+C)).
5. Strike: flick the mouse (> 700 px/s arms; >= 1000 px/s within 0.1 s strikes) or Space, while the **cork frame** is inside the window (A-GC-01) -> **StrikeFishTrade**(objid, 1), grade bonus (40/80/100 %, 0/1/2 % of the distance). Too slow / outside / clips run out -> **StrikeFishTrade**(objid, 0), fail clip 0x13, back to S2.
6. S5: hook clip 0x14/0x16/0x18 by size grade, **FightingStartTrade**(objid, fish). `on_strike_reply()` builds the fight table and starts the tension system.
7. S6 fight: reel turns in the direction of the fish's side remove `p0` from the distance; the danger zone drains 10 line HP/s. Distance <= 0 -> **FightingFinishReq**(1, ...). Line HP 0 -> **FightingFinishReq**(0, ...), lost clip 0x1A, back to S2 (+ **FightingMotionTrade**(6)).
8. `on_fighting_finish_reply(1)` -> S8 lift clips 0x1E..0x25 (by size group) until the player clicks -> S2 (A-GC-09). Status 0: stay seated; status 2: rise (S7: 0x1C, 0x1D) -> S0.

Reel input: scheme 0 holds A/LEFT/left button (direction 0) or D/RIGHT/right
button (direction 1), the vector turns at Reply_Kebord rad/s (43.96: about 7 turns/s); scheme 1
draws circles with the mouse (30 px dead zone; clockwise on screen = direction 0). Direction 0
hits a fish on side 1, direction 1 a fish on side 0 (`hud().side`).

## API for G4a / G4b

```cpp
fc::fishing::FishingConfig cfg;          // FISH/CORK tables, FIGHTINGDATA, object id, char type,
cfg.fish = &items.fish;                  // cork row of the equipped float, control scheme
cfg.cork = &items.cork;
cfg.fighting = game_data.fighting;
MyAnimationPort anim(avatar_model, cork_model);   // implements fishing::AnimationPort
fc::fishing::FishingCore core(cfg, anim, seed);
core.player() = {level, s0, s1, s2, s3, hp, max_hp};   // from the player info / CharHPNotify
core.equipment() = {...}; // equip slots 10/11/12, rod, keep-net free, area
core.set_cast_point(x, z);               // picked water point (optional; stand-in otherwise)

// every frame (MainGame update):
fishing::FrameInput in;                  // dt, cursor, button up/down events, DIK down/pressed,
...                                      // time(), game hour, aim sign (camera)
fishing::Events ev;
core.update(in, ev);
fishing::send_all(net, ev.messages);     // net_adapter.h
for (auto& e : ev.events) ...            // play anims/sounds, UI broadcasts, cork clip, visibility
draw_hud(core.hud(), core.tension());    // arrow x/y, danger, side, line HP, face sprite, ...

// network handlers (replace the fl_network stubs):
ThrowCorkReply   -> core.on_throw_cork_reply(status, hour, has_chemilight, ev)
BiteFishNotify   -> core.on_bite(objid, a, fish_id, size, ev)
StrikeFishReply  -> core.on_strike_reply({fish_id, size, gauge_a, gauge_b, p0..p4, flag}, ev)
FightingFinishReply -> core.on_fighting_finish_reply(status, {fish, length, time, value, ...}, ev)
```

Event kinds map to original calls: `kAvatarAnim`, `kSound`
`kSoundStop`, `kSoundLoop`, `kFightSound(Stop)`
`kUi` (message id, argument 2 = show / 1 = hide; ids > are the panel
addresses the original looks up: cork window, bite cue, boss),
`kText`, `kTip`, `kAnnounce`, `kVisibility`
(bit0, bit1 cork, bit2, bit3 line), `kCastCursor`
`kCorkClip`, `kCorkWave` CKWAVE, `kCamera`, `kHint`
`kFishState` FLFish 0x5C4/0x5D8/0x5EC, `kCursorMode`, `kAvatarYaw` aim turn,
`kAvatarStep` S7 arc, `kTurnToCork`.

The fishing line (FLFishLine) is a 3-point line strip (rod tip, middle,
cork; colour 0xFFFFFFFF, FVF 0x42) shown by `kVisibility` bit 3; its points come from the rod and
cork geometry per `line_mode` (0..2 rod->cork, 3..4 rod->fish) - geometry
work for G4a.

## Tests (real execution)

| Test | Label | What |
|---|---|---|
| `unit.strike_detector` | unit | thresholds 700/1000, level gate 11, Space, window rows from the exe, fixed-seed `MsvcRand` cork frames vs rows (15,29) and (19,79) |
| `unit.aim` | unit | 0.00305 rad/px, clamp +-0.61, style 2 at <= 0.35, power table, pre-check order |
| `unit.fishing_fsm_walk_catch` | unit | full walk S2 -> ... -> S8 -> S2 for both schemes; exact message sequence; every message encodes to its fl_network frame |
| `unit.fishing_fsm_walk_lose` | unit | no input after the strike: line HP drained, FinishReq result 0, back to S2 |
| `unit.fishing_fsm_reel_in_and_stand` | unit | click while waiting reels in; bite ignored during 0x11; status 2 -> S7 -> S0; night tip |
| `unit.fishing_fsm_activities` | unit | S10 bait collecting (4 loops -> CollectBaitFinishReq), S12 emote -> S0, S9 |
| `assets.fishing_tables_match_exe` | assets | 644 checks of every embedded constant/table against FishingChamp.exe |
| `unit.fight_sim` | assets | 85 species x levels 1/10/11/30, W4's shipped fight rules, full FSM per run: keyboard player (0.25 s reaction) 2040/2040 per level, species means 13-31 s, max 46 s; mouse circles 2040/2040; no input loses (server_rules.md §8, A-FIX4-01) |
| `unit.fight_fps`, `unit.strike_window_fps` | assets | the same fights at 60/155/240 fps: mean length within 2 %; the strike window is the clip frames / 30 at every rate (A-FIX4-03) |
| `unit.fight_turn_chance_*` | unit | the fish-turn chance p1/2 % from the raw stored slot 1 (A-FIX4-02) |

## Open points

- Boss fish 94 and the event fish 0x2B7: special branches reduced to state changes (A-GC-07).
- Tutorial branches are not ported (phase L7).
- S9..S13 (bait collecting, emotes, reactions) are ported (`start_activity()`); what triggers
  them in the game (UI, CollectBaitStart/FinishReply, emote keys) belongs to later phases.
- Which UI panels are (looked up by address): answered by G4b, see the
  G4b line below.

## G4a: the fishing in the real game (ready, aim, cast, cork, line, wait, bite, strike)

The core above runs in MainGame (`fl_main/procs/main_game_proc.cpp`) on the real avatar; G4a adds
the 3D side and the inputs. Seam: G4a ends with the StrikeFishReply that enters S6; the fight HUD,
reel input, finish and the HUD panels the core only broadcasts (cork mini window UI 0x2082130 /
panel, bite cue, boss) are G4b's.

| Code | What | Original |
|---|---|---|
| `fl_objects/fishing_visuals.*` | cork (`Cork_00x.i3d` + the `Cork_Ani_00x` clips), bait, cast cursor `CastingPt.i3d`, FLFishLine, CKWAVE ring, aim frame | |
| `MyAvatarAnimPort` (`fl_objects/my_avatar.h`) | the AnimationPort on the real body clips and the real cork model (replaces the A-GC-02 stand-ins in the game) | |
| `MyAvatar::turn_to_cast_point`, `restore_cast_world`, the turn back | the cast frame | |
| `BaseAvatar::set_cast_world` | bag and rod matrices while | |
| `MainGameProc::Impl::handle_event` | every fishing event: visibility, cursor, cork wave, aim, turn to cork, sounds (S1), tips/effects (logged), UI | see the event list above |
| `ClientSession::set_frame_log` | `<profile>/frames.log`: every message sent/received, in order | - |
| scenario `waitworld` | wait until a world/avatar value holds (e.g. the cork window) | - |

How a cast looks (all verified in `g4a_cast_bite` / `g4a_cast_left`):

1. Seated, ready clip PB000: the cast cursor 8 units ahead, the line rod tip ->
   cork (rod node `Dum_cork` x bag matrix) -> bait (`Dum_bait` x bag matrix).
2. Mouse x turns the aim frame (x RotY(dx * 0.00305), clamp 0.61); the
   cursor follows; the cast point = the cursor's position, y = -0.2.
3. S3: the body turns to the cast point and that matrix becomes the cast world
   the cast clip PC001/PC002 plays (FightingMotionTrade 8/9); at the landing frame
   is set: from then on the rod and bag ride (the clips PB001/PA00x are authored in that
   frame: the cork sits 8.08 units ahead, `g4a.cast_frame`), while the body turns back to the chair
   direction at 0.26 rad/s. The bait passing below y -0.2 plays the CKWAVE splash
   (10 frames at 10 fps at the cast point). At night without a chemilight the cork is hidden.
4. The bite copies back into the avatar world and the core plays the cork's
   `Cork_ABC` clips on the real cork model; Space (LeInputDI8 "pressed") inside the
   window hooks; StrikeFishTrade 1 -> PA006 (1.13 s) -> FightingStartTrade -> S6.

Rod in the hands (PLAN addendum 6): the "rod above the head" of R2 does not reproduce on this base
(`fc_viewer --avatar 1 --fishing` holds the rod in the hand; `out/g4a_proof/rod_clips_viewer.png`
shows clips 0x6..0x19). The clips after the landing put the FL rod down in front of the seated
avatar by design (rod root x Dum_Rod constant, `g4a.cast_frame`), and the in-game shots of every
step match the original (`out/g4a_proof/rod_in_game.png`, the oracle RMSE below).

### Results (WARP, against RE/oracle, world-only mask `tests/masks/g4a_world_only.json`)

| Our shot | Original | RMSE whole | RMSE world only |
|---|---|---|---|
| g4a_cast_bite `seated` | oracle_pangaea_seated.png | 11.67 | 12.17 (G3 without the cursor/line: 12.30) |
| g4a_cast_bite `bite` | oracle_pangaea_bite.png (frames2 cast, same aim and fish) | 16.09 | 13.32 |
| g4a_cast_left `cork_floating` | oracle_pangaea_cast.png (frames.log cast, aim clamped left) | 18.58 | 12.12 |
| g4a_cast_bite `cork_floating` | oracle_pangaea_cast.png (different aim: loose limit 25) | 18.74 | 12.48 |

Local RMSE of the seated view: cursor area 24.69 (27.35 without it), line + rod area 17.14 (18.72).
Messages (`tests/scenarios/g4a_msg_check.py`): TakeChairReq .. FightingStartTrade equal to O1 run 5
frames2.log #34..#45 byte for byte, except ThrowCorkReq's floats (ours 77.829, 90.566 vs 77.813,
90.584) and StrikeFishReply's p4 (our world's line-HP floor 400, A-GC-13); the left cast's
ThrowCorkReq equals frames.log #41 to 2 ulp (84.066, 87.902), FightingMotionTrade 8 like the original.

- G4b (`docs/fight.md`) draws the tension system and ports the fight panels; 0x2082150 is the
  fish-god count frame, not a lost panel (A-G4B-02). Joined with G4a (`docs/fight.md` section 4):
  the panels looked up by address are
  (hint) and boss gauges (boss lane); UI
  0x2082130 / is the cork mini window (frame + FLCorkWindow's 3D view).

## G4c: the hooked fish swims (FLFish hooked state)

From the hook (S5, `kFishState`) to the end of the fight, FLFish (avatar)
runs its hooked state; its position is the line end of modes 3/4, so the line follows it.
Code: `fl_objects/fish_swim.*` (pure, unit-tested), driven by `FishingVisuals`
(`set_fish_frame` at the bite, `fish_state`, `update`). Assumptions A-G4C-01..05.

| Step | What |
|---|---|
| bite | swim frame (+Z -> the avatar's forward) at the cast point (x, -0.2, z) |
| enter | t = 0, level roll, target = start = the frame origin, alarm period 1.0, level 0 |
| per frame | t += dt; LeCAlarm fires (one shot) -> level roll; transition (1 s lerp to the frame origin) or sway: TransformCoord((sin(fx t) ax, 0, sin(fz t) az), frame), y kept |
| level roll | srand(time); level = size rank - (rand() & 1 ? 2 : 0), 0..10; ax / az / frequency base from the table (0.3/0.15/0.78 .. 2.1/1.6/3.38), frequencies + (rand() % 40 - 20) * 0.01 |
| period / burst | without a running burst: period = rand-based 5 / 6 / 7 / 7.1 / 7.2 +- 1 by size group; a level != 0 that changed starts the burst: FIGHTPTC (type = level - 1 or the special fish), FGTWAVE rings |
| splash | while the burst runs: an FGTWAVE ring (CkWave, 0.62 / 0.75 / 1.0 by group) at the fish (y -0.18) now and every 0.3 s; the particles follow the fish |
| exit | burst stopped, rings ended |

The FIGHTPTC burst is simulated only: `FishingVisuals::fight_particles()` returns the live
`sfx::ParticleSystem` (positions in world space, null when none runs). **Seam for X1:** draw it
in FishingVisuals' late pass after the FGTWAVE rings rings, then
The rings are drawn by `FishingVisuals::draw_late` with the CKWAVE states.
Probes: `/avatar/swim/{active,level,last_level,period,t,transition,amp,freq,burst,bursts,rolls,
rings,rings_started,particles,frame_pos,offset,line_at_fish}`. Tests: `unit.g4c_swim_*`,
`scenario.g4c_swim` (fish 89, rank 10: level 0 -> 8, FIGHTPTC007 burst, the fish > 1 unit from
the cast point, shots `swim_1..3`).


## FIX3: the catch display (the Fish viewer, the fish in the hand, the WIN effect)

What the player sees after a catch, ported from the original (assumptions A-FIX3-01..09). The user
reported that nothing showed the fish; the pieces had been left to a lane that never ran
(A-G4B-04).

| Piece | Original | Port |
|---|---|---|
| catch effect | status 1: `push 0Ch` -> (EFFECT row 0x0C = WIN.I2E, screen space) | `FishingCore::on_fighting_finish_reply` pushes 0x0C (was 0) |
| catch list | FLItemManager add {fish, keep-net slot} on a normal catch; remove by slot (sell, sell-all 0, cooking, album, quests); clear (sell-all 1, ZoneExitReply, Map Select "Go") | `fl_network/handlers/catch_list.h`, `GameGlobals::catch_list`, every call site |
| Fish viewer | FlCRecentFishPannel 0x2082102: OnInit, OnShow, draw, events | `fl_2dui/panels/fish_viewer_panels.*` `RecentFishPanel` |
| fish card | FlCFishInfoPannel 0x2082109 at (0x2F3, 0x205): picture (FISH, 128 x 64), name, "%0.2fCm", place (TXTDATA ;MapName), date; X; album (box 0x3EA); cook (box 0xC7) | `FishInfoPanel` (draw, events, tick) |
| fish manual | FlCFishMenuPannel 0x2082126: the FISHMENU.TXT row, over the card's picture | `FishMenuPanel` |
| fish in the hand | FLFish state 2 (S8): load ("Models\Fishes\" + FISH, scale cm x 0.01, clip "001"/"002"/"003" by size group), per frame (hold matrix by group; groups 1-3 follow the bag dummy), drawn in the seated late pass | `fl_objects/fish_model.*`, `FishingVisuals::fish_lift` |
| rod at S8 | the shown rod; S8 exit: 1 | `Ev::kRodVisible` |

The viewer's cells, newest first: cell i (0..2) shows entry `scroll - i + count` (1-based). Its
picture is the FISH image (64 x 32) of the fish now in that entry's keep-net slot. Up (5)
scrolls to older entries while one is below the window; down (6) back to the newest. A click on a cell
picks that keep-net fish (the FishBG highlight under its cell) and opens the card.

Not drawn while the fish fights: FLFish's hooked state loads no model (A-FIX3-07). Other avatars
(bots) lift their catches the same way at their state 8 (A-FIX3-10). A fish of
size group 4/5 (100 cm and more) is not held: it lies on the deck 0.9 (group 5: 3) units in front of
the seat while the avatar plays the "too big" clip 0x24 (checked with G4c's 272 cm Alligator Gar).

Tests: `scenario.fix3_catch_display` (bots ON, keyboard reel, probes `/client/catch_list`,
`/hud/fish_viewer`, `/hud/fish_info`, `/hud/fish_menu`, `/avatar/fish_model`, `/avatar/rod_visible`;
EQUIP and NET clicked in S2, S3, S6, S8 and after standing up), `scenario.fix3_catch_display.oracle`
and `scenario.g4b_catch.fix3_viewer` (the viewer vs `oracle_pangaea_result.png`: entry RMSE 0.02, main
had 54.96), `world.fix3_catch_list` (catches, sell, sell-all, zone exit through the real handlers),
`unit.fix3_*` (list semantics, scale and clip table, hold matrix), and q1_full_loop's first catch.

Hardware run (`tests/scenarios/fix3_hw_catch.py`, not in ctest: it takes the real mouse and
keyboard): the rewrite in a normal window on the GPU, bots ON, The Sanctuary seat 1 (the user's
seat), real OS clicks and keys only (SendInput), the keyboard reel (D held). EQUIP and NET opened and
closed by real clicks in S2 (seated idle), S3 (the cork floating), S6 (the fight), S8 (the catch
pose) and after STAND UP; the strike on the first bite (the cork watched in the cork mini window);
a Hoppfish 10.34 cm: WIN effect, the rod hidden and the fish lifted, the Fish viewer's entry, the
card (picture, name, size, "(null)" place, date), the fish manual over the picture, NET listing the
fish; 0 "unhandled" / "not drawn" lines. No state swallows a real click on EQUIP / NET. The user's
session log (`user_session_1634_Log.txt`) has no click on either button, so the most likely
explanation is that they were not clicked (the log records every click that reaches a button).
