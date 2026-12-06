# Front screens: intro, Map Select, character create and select (phase G2)

What `fl_main/front_screens.*`, the front procs (`fl_main/procs/`), the G2 panels
(`fl_2dui/panels/front_panels.*`, the create-choice panel in `common_panels.*`) and the UI state
machine in `fl_2dui/ui_root.*` port. Addresses are VAs in FishingChamp.exe.

## 1. Results (real WARP runs, `--fixed-dt 0.0166667`)

`tests/scenarios/g2_new_profile.fcs` goes from an empty profile to state 7 through the real
screens only (no debug `state`, no headless `front` command). Screens against the original
client's screenshots (`RE\*.png`, `tools/imgdiff.py`, RMSE over the unmasked pixels):

| Shot | Reference | Mask | PLAN gate | RMSE / max diff |
|---|---|---|---|---|
| `mapselect` (The Sanctuary picked, Bamboo Forest hovered) | `screen_zone_list_full.png` | `mapselect_text.json` | <= 4 | **0.0119 / 1** |
| `charcreate_empty` (no character yet) | `flow_start.png` | `g2_charcreate.json` (NVIDIA toast) | <= 5 | **0.0030 / 1** |
| `charcreate_cory` (Cory picked, 3D preview) | `delayed_mychar.png` | `g2_charcreate.json` | report | **6.54 / 254** (the preview avatar's pose/turn) |
| same | same | `g2_charcreate_preview.json` (+ the avatar box) | ctest 0.05 | **0.0046 / 1** |
| `charcreate_name` (name window, "as" typed) | `empty_mychar_create_state.png` | `g2_charcreate.json` | report | **10.63 / 253** (avatar head and feet around the window) |
| same | same | `g2_charcreate_preview.json` | ctest 0.05 | **0.0060 / 1** |

Everything but the preview avatar is pixel-identical up to the D3D11/D3D9 alpha-blend rounding
(max channel difference 1): the stat digits and bars (001 / 000 / 100 / 020 for Cory), the
intro picture, the Create hint box and arrow, the name window with its typed text and caret. The
avatar itself has the original's size and place (CharChoice camera, create position
(1.4, -0.5, 0.4)); its turn angle and animation frame at the moment of the original capture are
unknown (it turns by itself, rotation mode 2), so the gate masks its box and the unmasked number
is reported. The shot is taken two frames after the pick, when the avatar still faces the
camera like in the original screenshot (RMSE grows from 6.5 to 13.2 when the shot is taken 30
frames later).

There is no original screenshot of a filled character-select screen; `charselect_tester.png`
(g2_new_profile), `charselect_existing.png` (g2_existing_profile), `delete_confirm.png` and
`delete_done.png` (g2_delete) are for review.

Log: the original lines appear in the original order (`scenario.g2_new_profile.order`, from
`%LOCALAPPDATA%\VirtualStore\...\Log.txt` of the original client): Begin StateGameStart OK! ->
Connect To LogIn Server OK! -> Set BackGround Color OK! -> End StateGameStart OK! -> Begin
StateServerChoice OK! -> MapSelect.mpd Load Success -> Receive GS Key -> End StateServerChoice
OK! -> Begin StateCharChoice OK! -> MapSelect.mpd Release -> CharSelect.mpd가 로드되었습니다. ->
CharSelBG.mpd Load OK!! -> CharCreate.mpd Load OK!! -> CharSelBG.mpd Release!! -> CharCreBG.mpd
Load OK!! -> CharCreBG.mpd Release!! -> CharSelBG.mpd Load OK!! -> CharSelBG.mpd Release!! ->
End StateCharChoice OK! (then our Begin StateMainGame OK!). Two runs give the same Log.txt
(`scenario.g2_determinism.compare`).

## 2. The flow

| State | What runs | Original |
|---|---|---|
| 1 | `GameStartProc`: INTROPARAN.BMP, INTROBETO.BMP, INTROFISHINGON.BMP (Interface.IGD, IGD slot 2) fade in/out on white (2.7 + 1.7 + 1.7 s), then the login connect, state 2 and the clear colour 0 | ctor (Paran picture), Init, Render (XYZRHW quad, alpha in the vertex colour; 512x256 at (256,256), the last one 1024x256 at (0,256)), Update |
| 2 | `ServerChoiceProc` Init -> UI state 2 = Map Select (`ServerControl`) | |
| 2 | tile click -> `FrontScreens::map_select_click` = W2's `ClientSession::click_server_slot` (the rest): ignored until CheckInReply, else connect + wait box | FlCServerFrame handler, wait box FLCServerWait |
| 4 | `CharChoiceProc` Init: avatar model manager, one preview avatar per playable CHARACTER row, select mode, UI state 4 | |
| 4 | UI state 4: CharSelect.mpd + CharSelBG; with no character the create screen (CharCreate.mpd, CharCreBG, proc create mode) | |
| 4 | create: pick Cory/Cindy (preview), Create -> name window, OK -> name check -> CharCreateReq; Reply 1 hides the window and dresses the preview; EXIT -> select screen | |
| 4 | select: slot -> selection + ZoneListReq, info frame; channel button -> CharSelectReq -> (handler) ZoneJoinReq -> state 7 | |
| 4 | Delete -> box 0x2089100 text 4 -> text 5 -> CharDeleteReq -> CharDeleteReply | case 2 |
| 7 | UI state 7: the character UI is released; G5UI then installs its in-game item panels (GameInUI.mpd); a placeholder line shows only while no state UI is installed, until G3 | |

### 2.1 Render order

Clear with FLApp -> the background page (drawn with
ZENABLE/ZWRITEENABLE off) -> the proc's drawing (proc +8: intro pictures,
the CharChoice preview avatar with the camera, ambient 0.7 + light (0,-1,1)) -> the UI
(state manager pages, common page). `UiRoot::render_background` /
`render_foreground` split U1's render for that.

### 2.2 The UI state machine

`UiRoot::request_ui_state(n)` is deferred like and applied in the next UI update (so
"MapSelect.mpd Release" follows "Begin StateCharChoice OK!" as in the original log). 2 = Map
Select, 4 = character manager +, 7 = clear (G3 fills it in).

### 2.3 Panels (tag, handler, what was ported)

| Panel | Tag | Ported |
|---|---|---|
| FlCServerFrame | 0x2082201 | OnInit, click (tiles 1..11, MENU 0x20), reconnect timer (20 s) |
| FLCServerWait | 0x2082203 | OnInit, progress animation |
| FlCCharacter_SysChat_Frame | 0x2082301 | OnShow (text emptied) |
| FlCZoneSelectFrame | 0x2082302 | OnInit, OnShow, click (+ enter), load buckets |
| FlCCharacterChoice | 0x2082303 | OnInit, OnShow, click, select |
| FlCCharacter_Main_Menu | 0x2082305 | OnInit, OnShow, click |
| FlCCharacter_Info_Frame | 0x2082306 | OnInit, OnShow, draw, click (preview rotation) |
| FlCCharacterCreateChoice | 0x2082602 | U1's OnInit/OnShow + click and draw (stat tables of the ctor) |
| FlCCharCreateFrame | 0x2082603 | OnInit, OnShow, click |
| FlCErrMsgBoxTwo_Common | 0x2089100 | click for the delete texts 4 and 5 (the rest stays A-U1-08) |

Handlers are found through the panel's sub-object, draws through
interface; the class come from the factories listed in `SH\a5\classes_exe.json`.
`SetFrame` clamps to the frame count (MRender MResource2DInfo), so the select screen's
"no character" frame 0xC shows the last "Ready" picture.

### 2.4 Game side (`fl_main/front_screens.*`, `ui::FrontGame`)

The panels call the game through `fl_2dui/front_game.h`; `FrontScreens` implements it over the
W2 client session: GameGlobals (character slots, zones, channels
selections), the Send* functions (CharCreateReq, CharSelectReq,
CharDeleteReq, ZoneListReq, CheckOutReq) and the CharChoice proc. New client handler:
CharDeleteReply (`fl_network/handlers/front_handlers.*`). New ClientApp hook:
`zone_list_refreshed` (tail refreshes the zone frame).

## 3. Assumptions and deviations (also in `docs/assumptions.md`)

- **A-G2-01** Only Cory and Cindy can be created (the shipped create screen: sets slots
  3..5 to "Ready", has no case for them). Kinyo/Sena were a cash unlock; offline unlock
  is a follow-up for L5. The world still accepts avatars 1..4.
- **A-G2-02** Map Select "Ready" (ControlID 0) does nothing; a tile click connects.
- **A-G2-03** The Map Select "slot full" flags (slot*4 -> box 0x38) are never set offline.
- **A-G2-04** The intro picture of publisher 1 (Paran = GamesCampus art) is used
  the default writes.
- **A-G2-05** The clear colour is white until GameStart's (the initial FLApp was
  not traced; the white-background intro pictures fade in from white).
- **A-G2-06** The preview turns about its up axis by +/-0.03 or 0.06 rad per frame unit (frames =
  dt * 30); the sign convention (quaternion with -angle) was not checked visually.
- **A-G2-07** The word filter (ABUSE/CHATWORD) is not ported yet: names pass it.
- **A-G2-08** "Back" sends CheckOutReq. Resolved by FIX2: CheckOutReply
  reconnects the login server and CheckInReply brings the client back to Map Select (§5).
- **A-G2-09** State 7 shows one placeholder line (only while no state UI is installed; G5UI installs its in-game panels there) until G3 builds the in-game view.
- **A-G2-10** The skeleton scenarios (p0_window*, g1_states, r1_debug_ui) run with `--no-ui`; the
  U1 screen scenarios switch to state 2 with the debug `state 2` before `ui show` (the intro
  now draws in state 1).

## 4. For later phases

- G3: replace UI state 7 (`UiRoot::switch_ui_state`) with GameInUI and drop
  `UiRoot::placeholder_text`; `FrontScreens::make_proc(7)` then returns the real MainGameProc.
- L1 (aquarium): "Go to aquarium" already sets the return state 5 and sends CharSelectReq.
- L5: Kinyo/Sena unlock (A-G2-01), FlCCharKinyoFrame 0x2082604 /.
- S1 (merged): `FrontScreens::ui_sound(id)` plays the button sounds through
  `FLApp::sound()`; the procs' BGM runs through S1's proc-init hook.

## 5. The system menu and the ways back (FIX2)

The MENU / system buttons of the front screens (Map Select 0x20, CharCreate 0x35, CharSelect 5,
Escape) toggle **FlCMapSystemMenu** (common.mpd 0x2089901, shown = (45, 469)).
`fl_2dui/panels/system_menu.*` ports it:

| Part | What |
|---|---|
| OnShow | buttons 1..6 enabled, then by FLApp: state 2 -> 1 MAP-SELECT, 2 AQUARIUM, 3 CHARACTER disabled; states 3 and 4 -> 3 disabled. A disabled button draws its blank "Disable" picture and takes no click. |
| handler | ids 1..6: the menu closes (0x2089901, 1) with sound 1; 1, 2, 3, 4, 5, 6 (X) closes only |
| MAP-SELECT | not in state 2: the background page goes, (state 7: club resets), CheckOutReq, every common.mpd panel hidden (0, 0xFE) |
| AQUARIUM | states 4 and 7 only. 4: return state 5 + CharSelectReq (-> state 5). 7: return state 5, AquaSelectReq(0) when the slot has no aquarium, ZoneExitReq, state 5 at once |
| CHARACTER | not in state 4. 7: return state 4 + ZoneExitReq (-> ZoneExitReply -> state 4); 3 / 5: state 4 at once |
| OPTION | the options page FLCSoundOption (L9's `open_options`, A-FIX2-03) |
| GAME EXIT | box 0x2089100 text 0x37 "Do you wish to end Fishing Champ?"; OK -> LogoutReq, state 8 |

The in-game menu FlCGameSystemMenu (0x2089902, ids 0xB / 0xC / 0xD / 0xE / 0xF) and the aquarium
menu FlCAquaSystemMenu (0x2089903, ids 5 / 7 / 8 / 9) call the same five functions.

**The way back to Map Select.** CheckOutReq -> the world ends the map-server session and answers
CheckOutReply {1}: limiter slot 2 freed, Sleep(1500), both "expected" flags off, a new
login connection -> LoginConnectedNotify (clears the once flag) -> LoginReq ->
LoginReply + ServerListNotify -> CheckInReq -> CheckInReply: state 2, tiles clickable
again. The original client does exactly this on our world (oracle run `RE/oracle/runs/fix2_sysmenu`).

**The way back from the zone.** ZoneExitReq -> ZoneExitReply {1}: with return state 4 or
5 the selected slot gets the player info back and its equipment preview from the worn
items 1..13, then that state, return state 0, the exp / ping bonuses cleared.

`tests/scenarios/front_sysmenu.fcs` clicks through all of it with real mouse clicks (states 2, 4,
5, 7 and back, then GAME EXIT); the sweep of every other clickable control is in
`docs/assumptions.md` (FIX2).
