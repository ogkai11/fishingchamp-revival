# App loop, state machine, input and scenarios (phase G1)

What `fl_main/fl_app.*`, `engine/platform/{dik,input}.*` and `fl_main/scenario_runner.*` port,
where the evidence is, and what later phases plug in. Addresses are VAs in FishingChamp.exe.

## 1. Main loop (`FLApp::Run`)

Per frame, in this order (`fl_main/main.cpp`):

1. Window messages (SDL event pump). Key-down messages go to `FLApp::handle_key_message`
   (the original's message branch, see §3).
2. Frame time: QPC delta (`FrameTimer`), or the fixed step from `--fixed-dt`.
3. Scenario step (inputs injected, debug `state <n>` requests, waits and expects).
4. `FLApp::frame(dt)`:
   1. world tick hook (W2; PLAN §1.2 decision 5: before the state update),
   2. connection watchdog
   3. state manager tick
   4. game clock (object; `ServerClock`).
5. Render (P0: clear), screenshots, present.
6. Quit when state 8 posted the quit message (like `GetMessage` returning 0).

The original stores `dt` and `1/dt`; procs read it through.

## 2. State machine (R02 §2.3)

- `StateManager` (ctor), (request), (tick)
  (is-current). A request only marks the state pending. The next tick runs
  **end(old) → begin(new) → update(new)**; afterwards only update. Requesting the current
  state does nothing.
- `FLApp::set_state`: if the id differs, previous = current, current = id
  (change at once), then the manager request. `state()` is that id;
  `active_state()` is the state whose begin ran (what scenario `waitstate`/`expect state` use).
- Per-state callbacks are ported one by one (`FLApp::begin_state/update_state/end_state`):

| State | begin | update | end | log lines |
|---|---|---|---|---|
| 1 GameStart | acquire input, world scene, proc init, log | poll input, proc update | release proc, scene, Sleep(100), log | Begin/End StateGameStart OK! |
| 2 ServerChoice | log, acquire, proc init | poll, PrintScreen check, proc update | release, Sleep, log | Begin/End StateServerChoice OK! |
| 3 MapChoice | | | | Begin/End StateMapChoice OK! |
| 4 CharChoice | (like 1) | | | Begin/End StateCharChoice OK! |
| 5 Aquarium | | (per-frame) | | none |
| 6 Tutorial | | | | none |
| 7 MainGame | (loading screen around init) | (per-frame) | | Begin/End StateMainGame OK! |
| 8 Quit | unacquire input, PostQuitMessage | nop | nop | none |

  The state table (begin/update/end per slot) was read from the FLApp ctor
  (writes). The proc objects are in `fl_main/procs/` (empty in G1).
  Their give Init = +4, Update(dt).
- The extra `State begin/end <n> (<name>) at frame F, t=T` lines are ours (not in the
  original log), for tests and the determinism check.

## 3. Alt+F4 exit prompt (message branch)

`wParam == VK_F4` while keyboard `IsDown(DIK_LMENU 0x38)` → unless swallows it,
broadcast: states 1–4 `0x2089901`, state 5 `0x2089903`, state 7 `0x2089902`
(or, while the avatar is fishing, the system chat line). Type 2 with a
fixed box position when, else type 1. Without a UI (until U1) the app logs
`UI message 0x2089901 (2, 0x0, 0) - no UI yet`.
Deviation: the original reacts to *any* message with wParam 0x73 (that includes WM_SYSCHAR
's' with Alt held); we react to the F4 key-down only.

## 4. Input (LeInputDI8)

- **DIK codes**: `engine/platform/dik.h`. SDL scancodes map to the DirectInput code of the
  same physical key (`sdl_scancode_to_dik`). `unit.dik_map` checks Space 0x39, Left 0xCB,
  Right 0xCD, F4 0x3E and every name against `<dinput.h>`.
- **Keyboard**: `update()` snapshots the device once per frame (called
  from the state update). `is_down` also latches the key; `pressed`
  fires once on the first poll **after a release** of a latched key (it is a key-up
  edge); `any_down`, `any_pressed`. `wait_release` busy-waits in
  the original; here it reports the held key and latches it (deviation, a frame loop cannot
  block).
- **Mouse**: X/Y/Z are the accumulated *relative* DirectInput motion,
  clamped to the bounds FLApp sets (0,0)-(1024,768), z 0..1000 — not the
  Windows cursor. dX/dY/dZ are the motion since the last poll. Buttons are bytes (0x80).
  Click fires on the first poll after a release; double click
  needs the next press within GetDoubleClickTime() (500 ms under `--fixed-dt`). Click
  timestamps use timeGetTime(), or the game time under `--fixed-dt`.
- `Input::cursor_x/y` is the window cursor (for UI hit tests, U1); `take_text()` is typed
  text (edit boxes, U1); `take_key_messages()` feeds the message branch.
- Device events are ignored while a scenario runs: input comes only from the script.

## 5. Scenario language

Full reference in `fl_main/scenario_runner.h`. Timing rule: a command that takes D frames
occupies frames k..k+D-1 and the next command runs on frame k+D; D = 0 commands run back to
back. `key X` taps (down one frame, up the next); `click` is down then up; `move` takes one
frame; `type` one character per frame; `circle`/`flick` spread over their frame count.
`waitmsg` waits for a message nobody consumed yet (a reply that arrived during the preceding
click still counts). `waitworld <timeout-frames> <json-pointer> <op> <value>` (G4a) waits until an
`expect world` comparison holds, e.g. `waitworld 900 /avatar/cork_window == true`. If the app quits by itself (state 8) while the script waits in
`waitstate 8`, the run ends OK; any later `expect state|world|fsm` lines are checked against
the final state.

## 6. Determinism (`--fixed-dt`)

With `--fixed-dt` every frame has the same dt, so frame numbers, game time, click timestamps
and the double-click window are reproducible. The only wall-clock data left in Log.txt is the
original LeCLogger header and footer: the date line (`Sunday, November 15, 2026`) and the
`H:M:S` time lines. `tools/log_diff.py A B` turns those into `<DATE>`/`<TIME>` and requires
every other line to match. Paths in the log are file names only, so different profile/shot
folders do not matter. CTest `scenario.g1_determinism.compare` and `scripts/verify.sh` run
`g1_input.fcs` twice and compare. Without `--fixed-dt` the same comparison reports the
`t=` values of the state lines as different (checked by hand).

## 7. Interfaces later phases implement

| Interface | File | Who | Used for |
|---|---|---|---|
| `WorldTickHook::tick(dt)` | `fl_main/app_hooks.h` | W2 (done: `ClientSession`) | world service tick, then the client receive loop, before the state update |
| `ConnectionStatus::login_alive/game_alive` + `FLApp::set_login_expected/set_game_expected` | app_hooks.h / fl_app.h | W1/W2 | watchdog → box 0x2089000 text 0x3a |
| `UiBus::broadcast(msg,a,b,c)` | app_hooks.h | U1 (done: `UiBusAdapter` -> `fl_2dui::UiRoot`) | FL2DUI::Broadcast (exit prompts, disconnect box) |
| `FLApp::exit_prompt_globals()` | fl_app.h | U1 | box positions |
| `MainGameQueries` | app_hooks.h | G3 (done: `MainGameHost`, fl_main/main_game.*) | F4 in state 7: avatar busy, chat line |
| `FLApp::set_proc_factory` or edit `fl_main/procs/*.h` | fl_app.h | G2 (done: `fl_main/front_screens`), G3, L1, L7 | real procs (Init/Update/Release) |
| `Proc::render` (8) | procs/proc.h | G2 (done) | the proc's drawing between the background page and the UI (order) |
| `MainGameProc::per_frame`, `AquariumProc::per_frame` | procs | G3 (done) / L1 | |
| `Proc::mouse_message` | procs/proc.h | G3 (done: MainGame; `MouseMessages` in ui_hooks) | the mouse messages the UI did not take |
| `FLApp::clock().start(hour, min)` | server_clock.h | W2 | ServerListNotify starts the clock |
| `FLApp::set_return_state` | fl_app.h | W2/G2 | ZoneExitReply |
| `FLApp::create_world_scene/release_world_scene` | fl_app.cpp | R1/R3 | world object |
| `scenario::UiProbe` | `fl_main/scenario_probes.h` | U1 (done: `fl_main/ui_hooks.*`) | `ui click`, `ui show`, `ui msg`, `expect ui` |
| `scenario::WorldProbe` | scenario_probes.h | W2 (done: `ClientSession`, world state + `/client`) | `expect world <ptr> <op> <value>` |
| `scenario::MessageProbe` | scenario_probes.h | W2 (done: `ClientSession`, both links, both directions) | `waitmsg <Name>` |
| `scenario::FrontProbe` | scenario_probes.h | W2 (done: `ClientSession`) | `front` (slot, create, select): headless runs (`--no-ui`); G2's scenarios use the real screens |
| `FLApp::state_tick`, `FLApp::ui_broadcast` | fl_app.h | W2 | inside ZoneJoinReply; handler message boxes |
| `scenario::FsmProbe` | scenario_probes.h | G3 (done: `MainGameHost`) | `expect fsm <n>` |
| `scenario::ChairProbe` | scenario_probes.h | G3 (done: `MainGameHost`) | `chair <n>` |
| `Input::take_text`, `cursor_x/y` | engine/platform/input.h | U1 (done) | edit boxes, hit tests (`feed_ui_input` in `fl_main/ui_hooks.cpp`) |

Wire probes with `runner.set_probes(...)` in `main.cpp`; hooks with `app.set_*`.
