# The aquarium in our client (phase L1c, state 5)

L1a ported the aquarium's client logic (fish behaviour, tank geometry, the twelve Aqua* handlers);
L1b gave the world its aquarium rules. L1c puts the aquarium on the screen: FLAquaControl and its
FLCAqua_* panels over AquaSelect / AquaMain / AquaShop / AquaExhibit.mpd, the 3D room of the tank
view with the swimming fish, and the way in and out. Assumptions: `docs/assumptions.md` A-L1C-xx.

## 1. Results (real WARP runs against the original client)

`tests/scenarios/l1c_aquarium.fcs` runs on the world save of the oracle run
`oracle/runs/l1b_run2` at its start (`tests/scenarios/l1c_aquarium_profile.json`: "Aquarist", the
Basic aquarium with a 15.57 cm Pale Chub, "Reef" = Waterweed 1, keep-net Pale Chub 18.50 cm +
Snakehead 40.00 cm) with aquarium ageing frozen (`scripts/verify.sh`):

character select -> Aquarium -> state 5 -> **aquarium_main** -> "Put them all into aquarium" (the
Pale Chub moves, ItemMoveReq {10, 1, 3, 0}; the Snakehead is refused by the client: box 0x4D) ->
**exhibit** -> Purchase -> **shop** -> back -> Observe -> **tank** -> feeding (2 x carnivore prey)
-> **feed** -> OK -> box 0x3E9 -> AquaFeedReq -> AquaFeedReply -> EXIT -> EXIT -> character select.

| shot | original capture | RMSE | gate |
|---|---|---|---|
| aquarium_main | `oracle/runs/l1b_run2/01_aquarium.png` | **0.0040** (38 px off by 1) | 0.05 |
| aquarium_main | `oracle/oracle_aquarium_enter.png` (run 1: Reef is the tank, "10Cm") | 0.7774 | – |
| exhibit | `oracle/oracle_aquarium_exhibit.png` | **4.6383** (the box's 2nd text line 1 px apart) | 5.5 |
| shop | `oracle/oracle_aquarium_shop.png` | **0.0047** (43 px off by 1) | 0.05 |
| tank | `oracle/oracle_aquarium_tank.png` | **4.9670** (fish placement is random, water phase) | 6.5 |
| feed | `oracle/oracle_aquarium_feeding_panel.png` | **5.4490** (same) | 7 |

`tests/scenarios/l1c_aquarium_more.fcs` covers the rest: "My aquarium" (box 1000 -> AquaSelectReq
for Reef), the shop's upgrade machine (AquaUpgradeReq: Reef 1/11 -> 2/11, 6000 ping), Reef's room
(AQ_A01_02.AQU), the water change (box 0x67 -> AquaReplaceWaterReq), the public room
(AquaRankingListReq, week / total / latest lists), a visit (AquaViewReq -> the visited aquarium's
tank view with its address) and the way back.

Tests: `unit.aqua_status_*` (the eight fish status checks on a fake game), `render.aqua_room_st01`
(AQ_ST01 from the real archive on WARP: 50 objects, walls, water, caustics, two fish models),
`scenario.l1c_aquarium[_more]` (+ log checks).

## 2. Structure

| Part | File | Original |
|---|---|---|
| game interface | `fl_2dui/aqua_game.h` | the player info, Send* |
| manager | `fl_2dui/managers/aqua_control.*` | FLAquaControl: ctor, Init, Release, Render, Input, Message, GoPage, back, status checks |
| select panels | `fl_2dui/panels/aqua_select_panels.cpp` | |
| tank-view panels | `fl_2dui/panels/aqua_main_panels.cpp` | |
| shop, public room, system menu | `fl_2dui/panels/aqua_shop_panels.cpp` | |
| proc + host | `fl_main/procs/aquarium_proc*.{h,cpp}` | FLAquariumProc (Init, Update, Render, LoadAquarium), the box follow-ups / texts |
| room renderer | `fl_objects/aqua/aqua_render.*` | FLAquaForm walls/water |

Class / table of every panel: the header of `fl_2dui/panels/aqua_panels.h`.

### 2.1 Pages and proc modes

FLAquaControl keeps the page drawn now (+4), the page underneath (+8) and the select page while the
public room is open. AquaSelect.mpd loads into page slot 3 at Init; GoPage(1 / 2 / 3)
loads AquaMain / AquaShop / AquaExhibit into slot 1 (a tank view opened from the public room uses
slot 4, A-L1C-03); back swaps the two pages. Every "show the panels" function hides and re-inits
all panels of its page first (root). The proc's sub-state
follows: 1 select, 2 shop (the picked tank draws in the window 0x243, 0xDE, 0x15C x 0xB4),
4 public room, 6 tank view (loads the room and the fish of the aquarium bag).

### 2.2 Messages and boxes

Panels are shown at the positions. The aquarium's
two-button boxes reach their follow-ups through `UiRoot::box_ok_hook` (99 favourite,
0x65 recommend, 0x66 throw a dead fish away, 0x67 water, 1000 select an aquarium, 0x3E9 feed);
their formatted texts through `UiRoot::box_text_hook` (0x4D, 1000, 0x3E9). The handlers'
refresh requests (`net::AquaGlobals::events`) are drained once per frame by the host.

### 2.3 The room

Camera = AQU view n (up, direction, eye), FOV pi/4, near 0.01, far 100. Ambient from the AQU, one
white directional light along the AQU direction. Order: the walls facing away (alpha blended,
their AQU texture), the objects and the fish with the caustics stage (the AQU reflect ITF on stage
1, camera-space position through a top-down projection, COLOROP ADD), the walls facing the camera,
the water polygon (unlit, the AQU water ITF animated at the AQU's delay). Fish: world =
scale(length / 100) * the headless pose, the model's clip 0 at dt * 30.

## 3. Shared-file changes

- `fl_2dui/mpd_binder.cpp`: a registered control factory may decline (nullptr); the control the
  cursor left also receives the mouse move (a clicked button no longer stays "Over").
- `fl_2dui/text_renderer.cpp`: MEditBox wraps at the character that no longer fits (A-L1C-01).
- `fl_2dui/panels/common_panels.cpp`: box 0x2089000 closes on 0x4C..0x4F; the two hooks.
- `fl_2dui/ui_root.*`: UI state 5 = FLAquaControl through `aqua_factory`; the box hooks.
- `fl_main/client_session.*`: `item_moved` (tail: counts the replies down).
- `fl_main/front_screens.*`, `fl_main/main.cpp`: the state-5 factory and the host.
