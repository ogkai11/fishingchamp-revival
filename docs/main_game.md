# The zone: map, avatar, camera, walking, chairs (phase G3)

State 7 (MainGame) as the original plays it up to "seated": the map of the channel, the local
avatar at the ZoneJoinReply spawn point, the follow camera, the sun and clock, click-to-walk with
MoveReq, the chair highlight, TakeChair -> turn -> seated (the fishing state machine's S2), and
standing up.

| Code | What | Original |
|---|---|---|
| `fl_main/procs/main_game_proc.*` | MainGameProc: Init, per-frame keys, mouse messages, Update, Render, the handlers' avatar side, probes | FLMainGameProc.cpp: ctor (Init, Render, Update, mouse), per-frame |
| `fl_main/main_game.*` | MainGameHost: builds the proc, routes ClientApp callbacks (fishing events, clock, wear) to it, scenario probes, FLApp's MainGameQueries | - |
| `fl_objects/my_avatar.*` | MyAvatar: FLMyAvatar's S0/S1 (stand, walk, turn, emote), click-to-move, chair reply, rise; hands S2.. to GCORE's FishingCore | FLMyAvatar.cpp |
| `fl_objects/picking.*` | screen ray, sphere-list pick, height-mesh pick, terrain pick | |
| `fl_main/ui_hooks.*` `MouseMessages` | the window procedure's mouse branch: UI first, the rest to the proc | |
| small additive changes | `FLCamera::follow`, `WorldScene::draw_avatars` (avatar pass), `BaseAvatar::set_idle_fallback`, `Proc::mouse_message`, ClientSession hooks, `FishingEvent::kTakeChairReply`, raw bite/strike values in `FishingClient`, scenario `button` | |

## 1. Running it

```bash
./build/win64/bin/Release/FishingChamp.exe        # launch, pick a map, create/select, enter: walk with
                                                  # left clicks, click a chair to sit, Ctrl or STAND UP
ctest --preset win64-release -R g3                # unit + both scenarios + the oracle comparison
./build/win64/bin/Release/FishingChamp.exe --warp --fixed-dt 0.0166667 --seed 1 --profile-dir out/profiles/g3 \
    --rules build/win64/test_out/g3/rules_12h.json --scenario tests/scenarios/g3_walk_sit.fcs --shot-dir out/shots/g3
```

Mouse: left click on the ground walks there (the avatar turns first, 9.42 rad/s, then walks
3.191 units/s); a left click on a chair walks to it and sits; right-drag turns the camera
(0.00437 rad per pixel); the wheel zooms. Keys: Ctrl toggles walk/run while standing (run =
5.176 units/s, MoveReq mode 2) and stands up while seated. The HUD (phase HUD) runs on top: its
STAND UP button calls the same stand-up.

## 2. Entering (MainGame Init, player object)

In ZoneJoinReply the client switches to state 7 at once (`state_tick` inside the
handler), so Init runs before the GameTimeNotify that follows:

1. FLCamera, mode 0.
2. LoadMap(ChannelList row 0 map index) (A4 port) and the R3 world scene; a failure logs
   the original line and requests state 8.
3. The player object: FLMyAvatar with the character's look (body + parts, A-G3-01),
   the equipment slots 1..13 worn, the PickedChair marker
   (`Models\Item\Etc\Pickedchair_01.i3d`, clip "Pickedchair_01", loop, hidden). Position
   = (spawn x, terrain height, spawn z), rotation identity (the avatar looks along -Z);
4. GCORE's FishingCore (the tension init), with FISH/CORK/FIGHTINGDATA and the object id.
5. UI state 7 (the HUD's FLGameInControl) and `MainGameHud::begin`.
6. The sky and sun for the clock; GameTimeNotify (in state 7) updates it
   (`ClientSession::on_game_time` -> `game_time_changed`).

The log gets `MainGame: map <i> (<file>), <n> objects, <n> chairs, spawn (x, y, z)`.

## 3. The local avatar (FLMyAvatar, FSM)

| State | begin | update | G3 |
|---|---|---|---|
| S0 stand | FB000 loop, visibility 1/0/0/0, cursor mode 1 | a sit request, S1 (the collection branch is the L-lanes') | ported |
| S1 move | FM001 (walk) or FM002 (run) loop | switch (below) | ported |
| S2..S13 | GCORE `FishingCore` (docs/fishing.md) | | handed over |

S1's sub-states
- **0 stop**: MoveCompleteReq(position, 0); a pending sit request turns, else S0.
- **1 walk**: arrived when `dx^2 + dz^2 < 0.09`. Arrived at a picked chair: the avatar
  is put on the chair /0 (clicks wait for the reply) and
  TakeChairReq(seat) - only with a rod (4). Otherwise step
  `dt * 3.191` (walk) or `dt * 5.176` (run, written) along
  -Z; a height mesh gives the height, else the terrain and its tile
  attribute (1 or 400 stops; 4xx = cooking area); the camera follows. While
  running, every `7 + rand*4/32767 - 2` s a 47 % chance
  (0x2F) stops it: MoveCompleteReq(position, 3), animation 3 (FM003).
- **2 turn**: 9.42 rad/s about the avatar's up axis in the direction
  chose; when done with a sit request: **seated** -, the animated rod
  matrix, camera mode 1 looking along -Z, S2 =
  `FishingCore::enter_seated()` (S2 begin sends **FishingReadyReq**; clip 6 CA001, then
  7 PB000).
- **3 emote**: animation 3 until it stops, then S0.

Click to move (message 3 -> the MainGame target search):
not while seated or busy. The search clears the pick, then: a chair
below needs a rod (else GAMEIN 0x14 "Need to equip a fishing rod before sitting.") and, for seat
0x33 of map slot 0, level 100 (else 0xC5); a height mesh; the terrain (tile
attribute 1 refuses and stops, 4xx marks a cooking click). then takes the chair's
position or the picked point as the target; closer than 0.3: a chair sends TakeChairReq at once, a
point does nothing; otherwise MoveCompleteReq if a walk to another point was running
the turn, **MoveReq**(position, target, run + 1) (refused when an x or z is
negative) and S1.

TakeChairReply (every status: `FishingEvent::kTakeChairReply`): clicks free
again; status 1: turn so that -Z points along the chair's +Z (the avatar matrix ends as
the chair's turned by 180 degrees, as A4b found for the other avatars'), sit request;
status 0: S0. RiseChairNotify (local avatar)
notify's seat byte, chair's matrix turned 180
(panels off, S0) and. Standing up starts on the client:
Ctrl or the STAND UP button: refused in S5, the fight's give-up in S6 (G4b),
else camera mode 0 and **RiseChairReq**.

## 4. Picking (fl_objects/picking.*)

- **Screen ray**: viewport fixed at 1024x768; origin = row 3 of the
  inverse view; direction (not normalised) = `((2x/W - 1)/P11) row0 + (-(2y/H - 1)/P22) row1 + row2`.
- **Chairs**: the first chair of LeHMap's per-frame list (chairs drawn last frame, in
  object order) whose test passes. compares the squared distance from the centre
  to the ray's LINE (behind the eye too) with the radius itself: a generous, order-dependent pick.
- **Height meshes**: per height-mesh object whose sphere passes, its quads' triangles
  (0,1,2) / (0,2,3) with; the first hit.
- **Terrain**: the ray's point on y = 0; the tile there; height within
  +-0.001 of 0 -> that point (even if the ray crossed a hill before it); else searches
  rings of listed tiles around it (top row, right column, bottom row, left column) for a tile whose
  triangles (0,1,2) / (1,3,2) the ray crosses.
- **Hover** (every mouse message, the head): a chair under the cursor shows the
  PickedChair marker at the chair's matrix (keeps the hovered seat) and cursor 1; nothing:
  marker hidden, cursor 0. Not while seated or while a modal box is up (20/24,
  A-U1-02).

## 5. Input, update, render

- **Mouse**: a move goes to the proc first (message 1), then to the UI; a button goes to
  the UI, and only when no control takes it to the proc (3 left down, 4 left up, 6 / 7 right).
  Message 1 turns the camera during a right-drag (`(x) * 0.00437`), 2 zooms
  4 is the fishing core's click.
- **Per frame** (G3 part): the HUD's hot keys (`MainGameHud::per_frame`), then Ctrl
  (DIK 0x1D, "pressed" = on release): stand up while seated, walk/run otherwise.
- **Update**: world (NPC idle clips, sky), the avatar (FSM tick,
  then animate dt * 30 frames). FishingCore's output is drained every frame: messages via
  GCORE's `net_adapter.h`, camera modes, UI broadcasts, chat texts; cork/line/cursor/sound events
  are G4a's.
- **Render**: only in the zone view - MainGame mode 4; the shops set
  mode 1 and leaving them 4, so with a shop page open only the
  shop background shows. The R3 frame with the avatar pass (body, head, attachments, the
  PickedChair marker) after the objects and before the water.

## 6. Scenarios and probes

- `chair <n>` clicks a pixel that picks chair n (searched around its projected sphere centre, not
  covered by a UI control); `expect fsm <n>` reads the avatar FSM (S2 = seated);
  `expect world /avatar/...`: `ready map fsm sub seated seat running pos target click
  dist_to_target dist_to_click moves hovered_seat cursor camera_mode chairs anim`;
  `/player/pos` is the world's record (MoveCompleteReq, A-O1-05).
- New command `button <left|right|middle> down|up` (D = 0): with `move` / `flick` it drags, e.g.
  the right-drag camera turn.
- `tests/scenarios/g3_walk_sit.fcs` (Pangaea, 12:00) and `g3_walk_sit_sanctuary.fcs` (The
  Sanctuary, 22:00, the O1 night run's seat 1): enter, `shot zone_enter`, click the ground,
  `waitmsg MoveReq`, arrival (`/avatar/dist_to_click < 0.3`, MoveCompleteReq, `/player/pos`
  moved), `chair <n>`, `waitmsg TakeChairReq/TakeChairReply/FishingReadyReq/FishingReadyNotify`,
  `expect fsm 2`, camera mode 1, the sit clip CA001 then (150 frames later) PB000, `shot seated`, Ctrl, `waitmsg RiseChairReq/RiseChairNotify`,
  `expect fsm 0`, `shot risen`. The world clock is pinned with `--rules` (`tests/CMakeLists.txt`
  writes `test_out/g3/rules_12h.json` / `rules_22h.json`).
- `tests/scenarios/g3_oracle_check.py`: no error lines in the log; RMSE against the ORIGINAL
  client's captures, over the whole frame and over the 3D world only (`tests/masks/g3_world_only.json`
  removes the HUD panels, the notice tip, the guide popup, the name tag and the G4a cast cursor).

## 7. Results (WARP, against `RE\oracle`)

| Our shot | Original (O1) | RMSE whole frame | RMSE world only | Alignment |
|---|---|---|---|---|
| g3_walk_sit `zone_enter` | oracle_pangaea_enter.png | 20.44 | 14.89 | none: same spawn, camera yaw 0 (the guide popup and the avatar's idle frame differ) |
| g3_walk_sit `seated` | oracle_pangaea_seated.png | 11.75 | 11.91 | none: same seat 0 (O1 run 5: `TakeChairReq 00`), camera mode 1 from the chair |
| g3_walk_sit_sanctuary `zone_enter` | oracle_sanctuary_night.png | 7.59 | 6.84 | none: same spawn and clock (22:00) |
| g3_walk_sit_sanctuary `seated` | oracle_sanctuary_seated_night.png | 10.16 | 5.90 | none: same seat 1 (O1 night run `TakeChairReq 01`) |
| g3_walk_sit_sanctuary `risen` | oracle_sanctuary_risen_night.png | 18.48 | 15.50 | camera turned 74 degrees (a 296 px right-drag), found by matching (see below) |

The limit in the tests is 20 (world only, PLAN R3's loose threshold). The remaining world-only
difference is texture-level (filtering of tiles and water, the water animation frame), the
avatar's idle frame, and the fishing line / cast cursor of the seated pose (G4a).

**Alignment of the risen view.** The O1 operator had turned the camera (right-drags send no
message, so the frames do not show it). Rendering The Sanctuary at the chair with yaw 0..180 in 30
and then 4 degree steps (`fc_viewer --map 0 --time 22:00 --cam 47.9,0.04,77.52,<yaw>`, world-only
RMSE 21.1 at 0, 16.0 at 90, **11.9 at 74**) gave 74 degrees = 296 px * 0.00437 rad. The rest of the
offset is the chair: in the original the avatar stands up at **seat 0**, not seat 1 where it sat,
because the world of that run sent RiseChairNotify with the byte 0 and uses that byte as
the seat. That is the evidence for A-G3-06; our world now sends the seat, so our avatar
stands at seat 1.

The HUD's own checks run on the zone now: `scenario.hud_basic.imgdiff` compares the fully opaque
pixels of the GameInUI.mpd composite (`tools/mpd_opaque.py`, `tools/imgdiff.py --keep-image`;
55,999 pixels, exact), and `g5ui_regions.py` the opaque pixels of its references (16/16 exact):
translucent UI pixels show the zone, as in the original.

## 8. The hook G4a wires (done in G4a: docs/fishing.md "G4a")

G4a filled every item listed here: the cork model and its clips in `MyAvatarAnimPort`,
`aim_facing_positive` (camera direction vs the seated forward), `wall_time` (the app clock),
the "pressed" keys the core reads, `set_cast_point()` (the cast cursor), `core->equipment()`
(slots 10/11/12, rod durability, keep-net room) and `core->player()` (level, s0..s3, HP), and
`drain_events` handles every event kind (visuals, sounds, UI; tips and EFFECT.FOB effects are
logged until their phases). Two G3 details changed: the PickedChair marker is drawn in the late
pass after the water and only while standing and hovering a chair (it stayed
visible on the chair after sitting), and the avatar models' texture cache gets LoadMap's colour-key
state before the player object is built (A-G4A-07). S7's arc (`kAvatarStep`) is
`MyAvatar::rise_step` since the G4b join; the cork mini window (avatar) is drawn after the
tension HUD and the effects (`docs/fight.md` section 4).

- The seated states belong to `fishing::FishingCore` (GCORE), created in MainGame Init
  (`Impl::create_avatar`) with `MyAvatarAnimPort` as its `AnimationPort`. **Avatar clips are real
  (BaseAvatar); the cork part returns "no clip" - G4a gives it the cork model (Cork_Ani_00x.i3d,
  avatar).**
- `MyAvatar::update` runs `core->update(in, ev)` while seated; `FrameInput` gets dt, the cursor,
  the mouse-message edges (3/4/6/7), the live keys and the game hour.
  **Not filled yet: `aim_facing_positive` (camera-dependent), `wall_time`,
  `set_cast_point()` (the picked water point; the core's stand-in is used), `core->equipment()`
  (equipment slots 10/11/12, rod, keep-net room) and `core->player()` stats s0..s3.**
- `MainGameProc::Impl::drain_events` handles `kCamera`, `kUi`, `kText`, `kLog` and sends the
  messages; **G4a adds `kVisibility` (bait/cork/line models), `kCastCursor` CastingPt.i3d at
  `kCorkClip`, `kCorkWave`, `kCursorMode`, `kAvatarYaw` (aim turn), `kTurnToCork`,
  `kSound*`, `kTip`, `kAnnounce`, `kFishState`, `kHint`, and `kAvatarStep` (S7's arc back from the
  chair after a lost fight).**
- `MainGameProc::fishing_event` already routes W4's handlers into the core: `kCorkLanded` ->
  `on_throw_cork_reply`, `kBite` -> `on_bite` (raw size in `FishingClient::bite_size_raw`),
  `kFightStart` -> `on_strike_reply` (raw p0..p4 in `strike_p_raw`), `kCaught` / `kLost` /
  `kFinishError` -> `on_fighting_finish_reply`; `kTakeChairReply` and `kRiseChair` drive the avatar.
- The fishing line (FLFishLine) and the rod: the R2 rod-attachment bug of
  `fc_viewer --fishing` (PLAN addendum 6: the FL rod above the head) is still open; in the seated
  shots of G3 the rod sits in the hand (the clip PB000 tracks Dum_Rod), so check it again with the
  cast clips 8..11.
- `MainGameProc::stand_up` gives the fight up in S6 (`MainGameFight::give_up`, G4b).
- G4b (`docs/fight.md`): `MainGameFight` handles the sounds, effects and fight keys of the core's
  events before this switch; UI messages are forwarded unless they are panel addresses 0xDBxxxx
  (A-G4B-08: the earlier `< ` test dropped every GameInUI tag).

## 9. Not in G3

The name tag over the avatar (drawn since L6c, `fl_main/name_tag.*`), the hardware cursor images
(FLMouse `CURSOR_%03d.BMP`, blinking ids 2..9; the id is tracked in `/avatar/cursor`), the avatar's
shadow / lamp projection (stage 1: done in X1, `docs/effects.md`), (the bait-spot / NPC / cooking-tile
picks, their cursor ids and the collection click of S0 came with LUI: `docs/lui.md`), other players' avatars (L6), the guide NPC popup of new players.
Assumptions: section "G3" of `docs/assumptions.md` (A-G3-01..12).
