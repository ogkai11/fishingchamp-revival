# FishingChamp rewrite

A native Windows rewrite of the client of Fishing Champ (2007), with the game's server rules built
in, so the whole game runs offline on your PC: fishing, shops, inventory, the aquarium, quests,
cooking, tournaments against computer players, and more. It uses the files of your own Fishing
Champ installation (read only). No game files are included here.

## Setup

**You need**

- Windows 10 or 11 (64-bit) with a graphics card that supports Direct3D 11.
- **Fishing Champ installed.** The default place is `C:\Program Files (x86)\Gamescampus\FishingChamp`;
  another folder works too (see "Game folder" under How to play).
- These free build tools:
  - **Visual Studio 2022** or **Build Tools for Visual Studio 2022**, with the workload
    **"Desktop development with C++"** (https://visualstudio.microsoft.com/downloads/)
  - **CMake 3.25 or newer** (https://cmake.org/download/; choose "Add CMake to the system PATH")
  - **Python 3.10 or newer** (https://www.python.org/downloads/; tick "Add python.exe to PATH")
  - **Git** (https://git-scm.com/download/win), or download this repository as a ZIP instead
- An internet connection for the first build: it downloads SDL3 and a few small libraries.

**Build** (in PowerShell or Git Bash):

```
git clone https://github.com/ogkai11/fishingchamp-revival
cd fishingchamp-revival
cmake --preset win64
cmake --build --preset win64-release --target FishingChamp --parallel
```

The first build takes a few minutes. It builds only the game; leave out `--target FishingChamp` to
build the tests and tools too.

**Play**: double-click `play.bat`.

**Update** later: `git pull`, then run the `cmake --build` line again.

## How to play

1. **Run**: double-click `play.bat` (or start `build\win64\bin\Release\FishingChamp.exe`). It opens
   the 1024x768 game window (with the game's own icon) - no console, no test mode. Extra arguments
   are passed on, e.g. `play.bat --reel mouse` (mouse-circle reeling for this run only).
2. **Game folder**: the default is `C:\Program Files (x86)\Gamescampus\FishingChamp`. If the game is
   elsewhere, use one of (first hit wins): `--game-dir "D:\Games\FishingChamp"`, the environment
   variable `FC_GAME_DIR`, or a `fishingchamp.json` next to `FishingChamp.exe` containing
   `{ "game_dir": "D:/Games/FishingChamp" }`. Without the files the game says so in a message box.
3. **Saves**: your characters, items, keep-net, aquarium and quests are saved in
   `%LOCALAPPDATA%\FishingChampRewrite\save\profile.json` (written after every change; the game
   runs offline against its built-in world). `Log.txt` is in `%LOCALAPPDATA%\FishingChampRewrite`.
   The OPTION page's settings (volumes, texture details, reel input) are in `options.json` next to
   `Log.txt` (the original kept them in the registry key `Software\BETO\FishingOn`).
   `--profile-dir D` (or `FC_PROFILE_DIR`) keeps a separate profile, log and save in folder D.

**First steps**: watch the intro, click **The Sanctuary** (the beginner map), pick a character
(Cory or Cindy), **Create Character**, type a name, **OK**, **OK**, **EXIT**; then click your
character and **1 Channel** to enter the map.

**Controls in the zone**

| Do | How |
|---|---|
| Walk | left click the ground (Ctrl toggles walk / run) |
| Camera | right-drag turns it, the mouse wheel zooms |
| Sit down to fish | left click a chair (needs a rod: you start with rod, float, hook and 20 Earthworms) |
| Aim and cast | move the mouse left / right, left click |
| Strike | when the float dips (watch the small float window), press **Space** or flick the mouse (up to level 10 the float stays under until you strike; from level 11 you have to be quick) |
| Fight | turn the reel against the fish's pull: hold **A / Left / left mouse button** or **D / Right / right mouse button** as the dial's arrow shows (or draw circles with the mouse after choosing **Mouse** under MENU -> OPTION -> Controls, saved). **S / Down** pulls the line (watch the tension), **W / Up** lets it run, **Space** when the yellow ring meets the arrow (combo) |
| After a catch | left click to fish on; the fish goes to the keep-net and you earn experience |
| Stand up | **Ctrl** or the **STAND UP** button |
| Sell fish, buy tackle | **Ping Shop** (bottom right): SELL tab -> **Sell All** pays the fish's values; BUY tab for bait, floats, rods and clothes |
| Inventory / equip | **EQUIP**: right click an item to wear it (or drag it onto its slot); **NET** shows the keep-net |
| Chat | **Enter** types and sends |
| Help | hold **H** for the hot keys; **Tab** shows / hides the minimap; **F1 / F2** use the quick slots |
| Options | **MENU** -> **OPTION**: Sound (background / effect volume, ON/OFF), Video (texture details), Controls (Keyboard + Mouse, or Mouse circles for the fight); **OK** saves and applies at once |
| Quit | **MENU** (or **Esc** / **Alt+F4**) -> **GAME EXIT** -> **OK** |

A catch gives experience only; the gold (ping) comes when you sell the fish. More: quests (Quest
button), cooking and bait collection at the marked spots, the aquarium (Go to aquarium on the
character screen, or MENU), tournaments (MENU -> TOURNEY) and the free offline cash shop.

---

# For developers

## Development history

Status: **P0** (bootstrap + test harness), **G1** (app skeleton), **A1-A4**, **A6** (effect formats PTC/I2E/AQU/REF + the headless particle update), **W1/W2**, **R1/R2**, **U1** (UI
toolkit on the original MPD screens + the A5 MPD loader: Map Select, character creation and the
message box render pixel-exact against the original client's screenshots, `docs/ui.md`). **S1**: audio (BGM per screen and map, sound effects by id, `docs/audio.md`). **L2**: quests (accept, progress from catches, hand-in, REWARDATA rewards, give up, saved per character; the four client handlers and the FLQuestData logic headless; `front quest ...` in scenarios; `docs/quest_rules.md`).
**G2**: the playable front screens (intro, automatic local login, Map Select, character
creation with the rotating 3D preview, character select/delete, entering the world up to a
state-7 placeholder, `docs/front_screens.md`). **GCORE**: the headless
fishing logic (avatar fishing FSM S2..S13, strike detector, cork bite patterns, reel input, tension
system; `docs/fishing.md`). **HUD**: the in-game HUD of state 7 (player box, clock, minimap, chat with the
world's echo and the word filters, quick slots, hot-key help, notice line, exit prompt;
`docs/hud.md`). **L3**: bait collection at the maps' bait spots and cooking keep-net fish in cooking areas (server rules, timers, temporary inventory, client handlers; `docs/cooking_rules.md`). **G3**: the zone - the channel's map, the avatar at the spawn point, the follow
camera, sun and clock, click-to-walk (MoveReq), the chair highlight, sitting down (TakeChair ->
turn -> the fishing FSM's S2) and standing up, under the HUD; checked against the original client's
in-zone captures (`docs/main_game.md`). **G4a**: fishing part 1 in the real game - the cast cursor, aiming, the cast
with the real clips, the cork model flying, landing and floating, the fishing line, the CKWAVE splash,
the bite clips chosen by the core, the strike (Space / mouse flick in the cork window) and the strike
reply entering the fight; checked against the original client's captures and frame logs
(`docs/fishing.md` "G4a"). The exe opens the 1024x768
"FishingChamp" window, writes Log.txt, runs the original 8-state machine (empty screens for now)
with DirectInput-style keyboard/mouse, clears the frame with D3D11 (hardware or WARP) and is
driven by scenario scripts. Details: `docs/app_loop.md`.
**L1a** (aquarium client core): the aquarium fish behaviour runs headless on the real AQU tanks,
the Aqua* replies decode into the aquarium state, and `docs/aquarium_rules.md` specifies the
world-side aquarium rules (phase L1b).
**L1b** (aquarium world rules): the world answers every Aqua* request (`world/aquarium.*`,
rules in `docs/server_rules.md` §10): enter from character select or the game, exhibit keep-net
fish, feed, water and freshness over time, water change, the AQUASHOP purchase, upgrades,
rankings, visits, recommendations and favourites, all saved in `profile.json`.
`ctest --preset win64-release -R aquarium` runs the acceptance; the original client entered the
aquarium and exhibited a fish on it (`docs/oracle.md` §5).
**L4** (tournaments against bots): rooms on the Tournament map (a bot-hosted room announced on entry, or
the player's own room with bots joining), join/ready/start, timed rounds where the player's and the
bots' catches give live TMTRankNotify rankings, the result with ping prizes from the pot, saved per
character; the 19 TMT client handlers and the FLTournament data logic headless; `front tmt ...` in
scenarios; `docs/tournament_rules.md`. The original client joined and finished tournaments on it
(`docs/oracle.md` §8).

**L1c** (aquarium screens): state 5 in our client: FLAquaControl over AquaSelect / AquaMain /
AquaShop / AquaExhibit.mpd, the 3D room with the swimming fish, exhibit, feed, water, upgrade, shop,
rankings, favourites and visits (`docs/aquarium_ui.md`); `scenario.l1c_aquarium` and the oracle
comparisons in `scripts/verify.sh`.

**X1** (effects in the 3D world): the avatars' shadows on the terrain, the fight sparks and FGTWAVE
rings at the hooked fish, the cooker smoke, snow, the street-lamp moths and lamp light on the
avatars, the rod trail of the cast, and the world EFFECT.FOB sprites (level up, tournament ranks,
cooking and item buffs) driven by LevelUpNotify, WeatherNotify, TMTRankNotify and item use
(`fl_sfx/`, `docs/effects.md`); `scenario.x1_effects` / `x1_effects_events` screenshot each one
(`front fx ...` triggers), `scripts/x1_perf.sh` logs the hardware frame rate with all of them on.

## Full playthrough and soak (Q1)

`tests/scenarios/q1_full_loop.fcs` plays the whole loop from an empty profile with real inputs
only (no `front`/`state` jumps): intro, Map Select, create Cory, select, walk, sit, three catches
reeled with mouse circles, STAND UP, keep-net, Ping Shop (sell all: gold rises by the stored
values; buy bait), EQUIP the bait, a level-up catch (`tests/data/q1_rules.json`), Alt+F4 and
MENU -> GAME EXIT -> OK, exit 0; 29 screenshots in `out/shots/q1` (`scripts/verify.sh`) or
`build/win64/test_out/shots/q1_full_loop` (ctest). The soak bot loops fishing + selling on
hardware with memory and frame-time lines:

```bash
./build/win64/bin/Release/FishingChamp.exe --no-audio --profile-dir out/soak --rules tests/data/soak_rules.json     --autoplay-fishing --autoplay-minutes 30          # [perf] lines every 10 s in out/soak/Log.txt
```

New scenario commands: `repeat <n> ... end` (0 = forever), `if <json-pointer> <op> <value> ... end`,
`circle ... until <MessageName>`. A rules file with `"$extends": "builtin"` is a merge patch over
the built-in rules. Assumptions A-Q1-01..05 and the review of every entry: `docs/assumptions.md`.

## Character info and fish album (L11)

MENU -> CHARACTER INFO (and the C key) opens the original character window with its stat
balloons; MENU -> CATALOG (and L) opens the fish album: 11 pages of 8 entries, Previous / Next with
the wrap, the registered fish with picture, size, place and date, and the "Fish Data" panel of the
entry under the cursor. The fish records now carry the map of the catch (the album's "Location");
the sell price is computed when a fish is sold, and old saves are migrated (A-L11-01/02).
`docs/hud.md` §6, `scenario.l11_charinfo_album` (+ `.oracle`: RMSE 0.009-0.012 against the original
client's captures), hardware run `tests/scenarios/l11_hw_charinfo_album.py`.

## Options and window icon (L9)

The original OPTION page (MENU -> OPTION, also on Map Select and in the aquarium): Sound and
Video as shipped, plus the Controls tab the shipped client hid, whose second choice selects the
mouse-circle reel (A-L9-02). Settings are saved to `<profile-dir>/options.json` under the
original registry / SoundLog.ini names (StreamVolum, EffectVolum, MapOption, bUsePoll,
FishingPoll, bMotor), read at start-up and applied live; `--reel keyboard|mouse` overrides the
reel input for one run. The window and taskbar icon is the game folder's `FishingChamp.ico`.
Details, the comparison with the original client (RMSE 0.011) and the tests: `docs/options.md`.

```bash
ctest --preset win64-release -R l9    # page with real inputs, persistence, override, oracle compare, icon
```

## Requirements for development and tests

- Windows 10/11 x64, Visual Studio 2022 (MSVC, "Desktop development with C++"), CMake ≥ 3.25
- Python 3.10+ with Pillow and numpy (`python -m pip install --user pillow numpy`)
- Network access on the first configure (dependencies are downloaded, see below)
- The original game installed at `C:\Program Files (x86)\Gamescampus\FishingChamp`
  (or point to it, see "Game folder")

## Build and test (Git Bash, from this folder)

```bash
export PATH="/c/Program Files/CMake/bin:$PATH"     # if cmake is not on PATH yet
cmake --preset win64                               # configure: build/win64 (VS 2022 generator, x64)
cmake --build --preset win64-release               # or win64-debug
ctest --preset win64-release --output-on-failure   # all tests
ctest --preset win64-release -L assets             # one label: unit | assets | render | protocol | scenario | tools
./scripts/verify.sh                                # configure + build + ctest + scenario runs; exit 0 = pass
```

The presets use the **"Visual Studio 17 2022" generator**, which finds MSVC through vswhere, so
no developer prompt (`vcvars64.bat`) is needed in Git Bash. It is multi-config: the build
preset picks Debug or Release, and binaries land in `build/win64/bin/<Config>/`.
To pass MSBuild flags: `cmake --build --preset win64-release -- -m -verbosity:minimal`.

## Running

```bash
./build/win64/bin/Release/FishingChamp.exe                          # interactive window
./build/win64/bin/Release/FishingChamp.exe --warp --scenario tests/scenarios/p0_window.fcs \
    --shot-dir out/shots/p0 --profile-dir out/profiles/p0           # automated run, exit code 0
python -I tools/imgdiff.py --got out/shots/p0/p0_clear.png --ref-solid "#000000" --size 1024x768
```

Options (`--help` lists them all): `--warp` (software rasterizer, deterministic), `--rules FILE`,
`--hidden`, `--frames N`, `--scenario F.fcs`, `--shot-dir D`, `--game-dir D`, `--profile-dir D`,
`--fixed-dt S`, `--seed N`, `--clear-color #RRGGBB`, `--vsync 0|1`, `--d3d-debug`,
`--multi-instance`, `--no-ui` (no FL2DUI: UI messages are only logged), `--no-audio` (null sound device; plays are still logged as `PLAY BGM ...`/`PLAY SFX ...`), `--bots` / `--no-bots` (NPC fishers on/off; default from the rules). Exit codes: 0 ok, 1 startup error, 2 scenario failure.

Interactive runs quit silently when a window titled "FishingChamp" already exists, like the
original (WinMain). Automated runs (`--scenario`/`--frames`) skip that check.

### Game folder (assets, read-only)

First hit wins: `--game-dir`, env `FC_GAME_DIR`, `"game_dir"` in `fishingchamp.json` next to
the exe, then `C:\Program Files (x86)\Gamescampus\FishingChamp`.

### Profile folder (Log.txt, later saves)

First hit wins: `--profile-dir`, env `FC_PROFILE_DIR`, then `%LOCALAPPDATA%\FishingChampRewrite`.
Log.txt uses the original header, footer and line texts ("Application Start!", ...).

### Scenario files (`.fcs`)

One command per line, `#` comments: `wait`, `waitstate`, `waitmsg`, `move`, `click`, `key`,
`type`, `circle`, `flick`, `button`, `ui click|show|msg`, `chair`, `state <n>` (debug SetState), `front` (W2
headless front end; `front item give|fish|shop|cashshop|close|page` = G5UI item debug commands; `front fish ...` W4, `front quest ...` L2), `expect
state|ui|world|fsm`, `shot`, `quit` (PLAN §2.1; reference and timing rules in
`fl_main/scenario_runner.h`). Unknown commands are parse errors; a failed `expect` or a
timeout ends the run with exit 2 and a `Scenario FAILED` log line. Commands that need a later
phase (UI, world, messages, avatar FSM, chairs) fail with "not available yet (phase X)".
`wait N` lets N frames pass; `shot` captures the current frame before it is presented.

Reproducible runs: with `--fixed-dt` two runs of a scenario give the same Log.txt apart from the
header/footer date and time; `python -I tools/log_diff.py A/Log.txt B/Log.txt` checks that.

## Layout

| Folder | What |
|---|---|
| `engine/core` | log, config/paths, frame timer, cp949↔UTF-8, `MsvcRand` (MSVCRT rand port) |
| `engine/platform` | SDL3 window + event pump, DIK key codes, LeInputDI8-style keyboard/mouse |
| `engine/render` | D3D11 device (hardware/WARP), swap chain, clear, readback, PNG; R2: `model` (I3D models: global texture manager, CPU skinning, the draw; `docs/formats/i3d.md` §7) |
| `engine/assets` | A1: IGD archives (`igd`, `igd_stream`), VFS over archives + loose files (`vfs`), TGA/BMP → BGRA8 (`image`); format notes in `docs/formats/igd.md`. A5: MPD screens (`mpd`, `docs/formats/mpd.md`). A4: maps `flm` (terrain, water, objects, chairs, height meshes, lamps, fish paths, `terrain_height`), `itf`, `itc`; notes in `docs/formats/flm.md`. A3: I3D models (`i3d`) and the ported animation/skin math (`i3d_anim`); notes in `docs/formats/i3d.md`. A6: effect formats `ptc` (particle systems), `i2e` (sprite animations), `aqu` (aquarium rooms), `ref` (rod-trace points); notes in `docs/formats/ptc.md`, `i2e.md`, `aqu.md`, `ref.md` |
| `engine/audio` | S1: WAV reader, mixer (resampling 16/22.05/44.1 kHz, mono/stereo), SDL3 audio stream or null device (`--no-audio`); with `fl_main/sound_mgr` (FLSoundMgr port: BGM per screen/map, SFX by id, NPC ambient). See `docs/audio.md` |
| `fl_data` | A2: every FOB/TXT table the game reads, ported from the original loaders (`load_game_data`); notes in `docs/formats/fob.md` |
| `fl_network` | W1: message codec (225 generated structs), PacketManager, in-process links, Send* + 4000 ms limiter; see `docs/protocol.md`. L1a: `handlers/aqua_*` (the 12 Aqua* handlers + senders, state in `aqua_state.h`). L3: `handlers/cook_handlers` (bait collection and cooking handlers, senders, cooking gauge) |
| `world` | W2: the offline world service (server side of both links): session flow, characters, save file `profile.json`, world-entry pushes; W3: inventory, equipment, NPC shop (buy/sell/sell all fish), starter kit, rod durability (`inventory`, `shop`, `world_items.cpp`); L2: quests (`quests`, `quest_log`, `docs/quest_rules.md`); rules in `data/world_rules.json`; see `docs/server_rules.md` §5; L3: bait collection and cooking (`bait_collection`, `cooking`, `cooking_map`, `world_cooking.cpp`), see `docs/cooking_rules.md`. L5: offline cash shop (a free local balance - not real money), item use, lucky box, renames, the Kinyo/Sena unlock (`cash_*`, `item_use`, `world_cash.cpp`); see `docs/cash_shop_rules.md` |
| `fl_objects` | R2: `avatar_model_mng` (FLAvatarModelMng), `base_avatar` (body + clothes + hair/glasses/bag/rod on dummies, animation table); see `docs/avatars.md`. R3: the world scene: `camera` (FLCamera), `terrain` (LeHMap tiles, lamp light, water), `sky` (LeSkyBox, stars), `sun_light` (SUN.INF, clock), `map_objects` (placed models, render queue), `world_scene`; see `docs/world_scene.md`. L1a: `aqua/` headless aquarium fish behaviour (FLAquaFish, FLAquaFishMng, FLAquaForm tank); server contract in `docs/aquarium_rules.md`; GCORE: `fishing/` + `tension/` = library `fl_fishing` (headless fishing logic, `docs/fishing.md`); G3: `my_avatar` (FLMyAvatar S0/S1 + the sit flow), `picking` (screen ray, chair / height-mesh / terrain picks), see `docs/main_game.md` |
| `fl_2dui` | U1: the M UI library on the MPD screens (controls, page binder, panels, managers, FL2DUI message bus, GDI text); see `docs/ui.md` |
| `fl_objects` | R2: `avatar_model_mng` (FLAvatarModelMng), `base_avatar` (body + clothes + hair/glasses/bag/rod on dummies, animation table); see `docs/avatars.md`. R3: the world scene: `camera` (FLCamera), `terrain` (LeHMap tiles, lamp light, water), `sky` (LeSkyBox, stars), `sun_light` (SUN.INF, clock), `map_objects` (placed models, render queue), `world_scene`; see `docs/world_scene.md` |
| `fl_sfx` | X1: the zone's effects (`world_effects` facade over `particle_draw`, `particle_data`, `fish_fight_fx`, `cooker_fx`, `snow`, `street_lamp_fx`, `shadow_texture`, `rod_trace`, `sprite_effect`; `docs/effects.md`). A6: `fl_sfx/core` (`fl_sfx_core`) = the LeParticle/LeParticleSys update math of the fight, cooker, monster-fish, aquarium and snow systems, headless and seeded (`docs/formats/ptc.md` §4) |
| `fl_2dui` | U1: the M UI library on the MPD screens (controls, page binder, panels, managers, FL2DUI message bus, GDI text); see `docs/ui.md`. G5UI: inventory, equipment, keep-net, NPC shop and cash-shop stub panels (`panels/item_ui`, `inventory_panels`, `shop_panels`, `game_in_items`); see `docs/ui_items.md`. HUD: the in-game manager (FLGameInControl, hosts the G5UI item UI), its panels, chat log, word filters, common popups (`managers/game_in_*`, `panels/game_in_panels.*`); see `docs/hud.md` |
| `fl_main` | options, `FLApp` 8-state machine + `procs/`, scenario runner, `load_map` (LoadMap.cpp port), `main.cpp` (WinMain order of R02 §2.1); G2: `front_screens` (the front screens' game side, proc factory) and the GameStart/ServerChoice/CharChoice procs; G3: `procs/main_game_proc` (the zone) + `main_game` (its wiring and probes) |
| `tests/` | Catch2 tests (`unit`, `assets`, `render`), scenarios (`scenarios/*.fcs`), masks |
| `tools/` | `fc_dump` (native: `igd list/images/extract`, `image`, `mpd`), `fc_viewer --mpd`, `imgdiff.py`, `check_log.py`, `log_diff.py` |
| `scripts/verify.sh` | the one command that proves a phase |

A placeholder module is an INTERFACE target made by `fc_add_module(<name> DEPS ...)` in
`cmake/modules.cmake`. A phase turns it into a real library by adding `SOURCES ...`; targets
that already link it keep working. Our code builds with `/W4 /WX`.

## Original-client oracle (O1)

`fc_worldd.exe` serves the world over TCP to the ORIGINAL client (`FishingChamp_local.exe`),
logging and decoding every frame both ways; `tools/fc_worldd/oracle_client.py` drives and captures
the client window; `play_original.bat` lets a human play the original on our server. Results,
world bugs found and captures: `docs/oracle.md`.

## Dependencies (`cmake/deps.cmake`)

Downloaded by FetchContent as source archives pinned by tag and SHA-256:
SDL 3.4.20 (static), DirectXMath jun2026, stb (commit 9600522), nlohmann/json 3.12.0,
Catch2 3.16.1, Dear ImGui 1.92.9b (target `fc::imgui`, debug overlay later).

## Inspecting game files (`fc_dump`)

```bash
D=build/win64/bin/Release/fc_dump.exe
$D igd list NGR                          # archive directory as JSON (name, offset, size, timestamp)
$D igd images Interface                  # decode every .tga/.bmp of an archive (exit 1 on a failure)
$D igd extract Interface FIGHTINGDATA.TXT "$TEMP/fd.txt"
$D image Interface.IGD/MMAP01.BMP --png "$TEMP/mmap01.png"   # or a loose path: Models/Map/TBase/B0101.tga
python -I tests/assets/igd_parity.py     # fc_dump vs SH/tools/igd.py on all 6 archives
$D fob FISH                              # FOB table as JSON: CHARACTER ITEM FISH EFFECT CORK,
                                         #   <ZONE>SHOP [--map N], <ZONE>CASHSHOP
$D txt GAMEINMESSAGE                     # TXT table as JSON: GUIDEMESSAGE FISHMENU TXTDATA ...
python -I tests/assets/fob_parity.py     # fc_dump fob vs SH/tools/fob.py + fish_table_decoded.csv
$D i3d Models/Fishes/F000100_H.i3d       # one model: textures, nodes, meshes, clips (--keys --verts)
$D i3d Aquarium.IGD/AQ_A01E_BASE_01.I3D  # models inside archives work too
$D i3d scan "C:/Program Files (x86)/Gamescampus/FishingChamp/Models"   # one line per model + totals
python -I tests/assets/i3d_parity.py     # fc_dump vs SH/tools/i3d.py + i3d_bulk.py on all 1276 models
$D flm 6                                 # Forest.flm as JSON (index 0..10, a name, or a path); --tiles adds tile records
$D itf Models/Map/TBase/B0101.itf        # texture pack (--water for TWater packs); $D itc Models/Map/TSet/B01.itc
python -I tests/assets/flm_parity.py     # fc_dump flm vs SH/tools/flm_full.py on all 11 maps
$D mpd MapSelect --json "$TEMP/ms.json" --png-dir "$TEMP/ms" --composite "$TEMP/ms.png"
python -I tests/assets/mpd_parity.py     # fc_dump mpd vs SH/tools/mpd_full.py on all 26 screens
./build/win64/bin/Release/fc_viewer.exe --mpd CharCreate    # any screen, interactive (--shot F.png)
$D ptc SNOW                              # particle system (Effect.IGD, then Aquarium.IGD); add `sim 600`
                                         #   to run the ported update (seed 1, 1/60 s) and print stats
$D i2e B0001                             # sprite animation; $D aqu AQ_A03_01  aquarium room
$D ref C01_FL001                         # rod trace (Models/Item/FishingRod)
$D ptc scan                              # every file of a kind (ptc|i2e|aqu|ref): one line each + totals
python -I tests/assets/effects_parity.py --fc-dump "$D"   # vs an offset-table decoder, 151 files
```

`--game-dir` overrides the game folder (same resolution order as the game). Write outputs
outside the repository: game content is never committed.


## Model viewer (R2)

```bash
V=build/win64/bin/Release/fc_viewer.exe
$V --warp --model Fishes/F000100_H.i3d --shot out/r2/fish.png        # one model, clip 0, PNG
$V --warp --avatar 1 --clip 0 --shot out/r2/c01.png                   # C01 with its 6 parts, FB000
$V --avatar 1 --equip 080101,070101,060101 --clip 54 --shop-body      # window: drag/wheel/arrows
$V --warp --avatar 1 --equip 080101 --fishing --clip PC001 --time 1.5 --shot out/r2/fight.png
$V --avatar 2 --list-clips                                            # the animation table
```

`--clip` is a clip index/name of the file (`--model`) or an index/name of the game's animation
table (`--avatar`, 0 = FB000 ... 54 = SM000). `--equip` takes ITEM keys (6 hex digits).
`--shot` renders offscreen and exits (exit 1 on a missing texture); without it a window opens.

## World viewer (R3)

```bash
V=build/win64/bin/Release/fc_viewer.exe
$V --warp --map Forest.flm --time 12:00 --shot out/r3/forest_noon.png   # map centre, FLCamera mode 0
$V --warp --map 6 --time 22:00 --shot out/r3/forest_night.png          # index 0..10 or a name
$V --warp --map 0 --overview --shot out/r3/map00_overview.png          # top-down: x right, z up
$V --warp --map 0 --cam 40,0,40,45,15 --mode 0 --shot out/r3/view.png   # target x,y,z, yaw, pitch (deg)
$V --map 0 --time 22:00 --bench 300                                     # hardware ms per frame
$V --map 0                                                              # window: WASD, drag, wheel, T (+30 min), F (fog)
```

`--shot` exits 1 when a texture, model or file is missing. Details: `docs/world_scene.md`.

## Message codec (W1)

`fl_network` encodes and decodes the 225 original messages byte for byte. Their C++ structs are
generated at build time by `tools/gen_messages.py` from `data/protocol/messages.json` (snapshot of
report 03's catalog), `layout_overrides.json` (corrections, see `docs/assumptions.md`) and
`senders.json`. Details and the update procedure: `docs/protocol.md`.

```bash
ctest --preset win64-release -L protocol                 # codec, dispatch, limiter, layout checks
python -I tools/gen_messages.py --dump-layouts           # every message's wire layout
```

## Front screens (G2)

Launch the exe and play through the original screens: the intro, Map Select (click a map tile),
character creation (pick Cory or Cindy, "Create Character", type a name, OK), character select
(pick the slot, then a channel button to enter), which ends in the zone (G3, below). Automated:

```bash
./build/win64/bin/Release/FishingChamp.exe --warp --fixed-dt 0.0166667 --profile-dir out/profiles/g2     --scenario tests/scenarios/g2_new_profile.fcs --shot-dir out/shots/g2      # empty profile -> state 7
ctest --preset win64-release -R g2                                              # + existing profile, delete
```

`--no-ui` keeps the W2 headless procs (no screens; the `front` scenario command then stands in
for them, as in `w2_session.fcs`).

## World service (W2)

The game runs offline against an in-process server (`world/`). From launch the client plays the
intro timer, connects the login link, gets the Map Select servers, and moves on through the
original messages (`docs/server_rules.md` lists the order and every rule). Until the front
screens exist (G2), the scenario command `front slot|create|select` does what the screens do:

```bash
./build/win64/bin/Release/FishingChamp.exe --warp --fixed-dt 0.0166667 --profile-dir out/profiles/w2     --scenario tests/scenarios/w2_session.fcs        # states 1 -> 2 -> 4 -> 7, exit 0
ctest --preset win64-release -L world                 # session, persistence, bytes on the links
```

Saves: `<profile-dir>\profile.json` (with `--profile-dir`/`FC_PROFILE_DIR`), else
`%LOCALAPPDATA%\FishingChampRewrite\save\profile.json`. Server numbers we had to choose
(spawn points, starting stats, level gates ...) are in `data/world_rules.json` (built in;
`--rules FILE.json` replaces it) and explained in `docs/assumptions.md` (A-W2-xx).

## In-game HUD (HUD)

State 7 shows the original in-game HUD (GameInUI.mpd) through FLGameInControl's port; G3 adds the
3D zone underneath. The scenario reaches state 7 through the real message flow, chats with the
world's echo, trips the word filter, holds H for the hot-key help and leaves through MENU ->
GAME EXIT:

```bash
python -I -c "import json;d=json.load(open('data/world_rules.json'));d['time'].update(mode='fixed',hour=14,minute=0);json.dump(d,open('out/hud_rules.json','w'))"
./build/win64/bin/Release/FishingChamp.exe --warp --fixed-dt 0.0166667 --seed 1 --profile-dir out/profiles/hud     --scenario tests/scenarios/hud_basic.fcs --shot-dir out/shots/hud --rules out/hud_rules.json
ctest --preset win64-release -R hud                   # unit, assets, scenario, composite + oracle compare
```

In the game: Enter opens/sends chat, H (held) shows the keys, Tab toggles the minimap, Escape or
MENU opens the exit prompt, F1/F2 use the quick slots. `expect world /hud/...` reads the HUD state.

## The zone (G3)

After entering, the avatar stands at the map's spawn point. Left click on the ground: it turns and
walks there (MoveReq; MoveCompleteReq on arrival); left click on a chair: it walks to it and sits
(TakeChairReq, FishingReadyReq; the fishing FSM is in S2, docs/fishing.md takes over); Ctrl or
STAND UP: RiseChairReq. Right-drag turns the camera, the wheel zooms, Ctrl while standing toggles
walk/run. Automated (clock pinned with `--rules`, see `tests/CMakeLists.txt`):

```bash
ctest --preset win64-release -R g3                    # unit (picking, avatar FSM) + Pangaea and Sanctuary runs + oracle RMSE
./build/win64/bin/Release/FishingChamp.exe --warp --fixed-dt 0.0166667 --seed 1 --profile-dir out/profiles/g3     --rules build/win64/test_out/g3/rules_12h.json --scenario tests/scenarios/g3_walk_sit.fcs --shot-dir out/shots/g3
python -I tests/scenarios/g3_oracle_check.py --shots out/shots/g3 --log out/profiles/g3/Log.txt     --mask tests/masks/g3_world_only.json --pair seated.png=oracle_pangaea_seated.png:20 --work out/g3
```

Scenario helpers: `chair <n>` clicks chair n, `expect fsm <n>` reads the avatar FSM,
`expect world /avatar/...` the avatar (position, target, seat, camera mode ...), `button right down|up`
with `flick` drags. Details, results and the hook G4a wires: `docs/main_game.md`.

## The fight (G4b)

Seated, cast and strike (G4a; until it lands `front fish core cast` / `front fish core hook`): S6
shows the original fight HUD - the tension dial (FLTensionSystem: dial, line marks, the reel knob
arc, the fish's pull arrow, the fish face, the combo ring and sparks) and the fight panels
(FlCFightingContol: line HP, fish distance, gees, the line-tension game with S, W, the zone marks;
FlCFightingCombo: Space timing COOL / GOOD / BAD). Reel with A/D, the arrow keys or the mouse buttons
(scheme 0) or mouse circles (scheme 1, `front fish core scheme 1`). A catch shows WIN, the chat line
"... is added to net. You earned N experience points", the keep-net entry and the lift clips (click
to go on); a loss shows LOSE and stays seated (status 2 / stand up only when the rod breaks,
A-G4B-01). Details and results: `docs/fight.md`.

```bash
ctest --preset win64-release -R g4b    # tension HUD geometry unit tests, g4b_catch / g4b_lose + oracle RMSE + run 5 message order
```

## Fishing (W4)

The world decides seats, readiness, casts, **which fish bites, how long it is and when**, the
fight parameters and the rewards (`world/fishing*`, `world/progression.*`; rules
`docs/server_rules.md` §7, numbers in `data/world_rules.json` "fishing"/"progression",
assumptions A-W4-xx). Until the avatar FSM exists (G3/G4), scenarios drive it with
`front fish sit <seat> | ready | cast <x> <z> <power> | strike <0|1> | finish <0|1> [score] |
rise | catalog <slot>` (see `tests/scenarios/w4_fishing.fcs`). `ctest -L world` runs the
10,000-casts-per-map simulation and the golden hash (`--seed` seeds the world).

## Other players and NPC fishers (L6)

A zone is shared: the world keeps who is on each map (`world/presence.*`) and tells every
session what the others do, with the original notifies (AddPC, PCState, Move/MoveComplete,
TakeChair, ThrowCork, Bite, Strike, FightingStart/Motion, FightingFinish, FishUp, RiseChair,
DeleteObject). NPC fishers (`world/bots.*`, `data/world_rules.json` "bots") walk to free chairs,
sit, cast and land fish through the W4 rules, so an offline map looks lived in; they never take
the player's chair. The client side keeps every other avatar in `net::OtherAvatars`
(`fl_network/handlers/presence_handlers.*`, ports of FLOtherAvatar's packet handlers).
Rules and evidence: `docs/server_rules.md` §13, assumptions A-L6-xx. Scenarios run with
`--no-bots` unless they pass `--bots` (`tests/scenarios/l6_bots.fcs`).
L6c draws them in our client: models with their equipment, walking and sitting, the fishing clips,
rod, line and cork, the "Name [level]" tags (also over the player) and the FishUp notice
(`tests/scenarios/l6c_bots.fcs` against `RE/oracle/oracle_bots.png`; A-L6C-xx).

## Quests, cooking and the cash shop (LUI)

In the zone, click the quest NPC (The Sanctuary, Paradise Island, Piscis) to get the quest list
(Quest.mpd); the HUD's Quest button shows the current quest, its progress and Complete / Give up.
Click the bait spot to dig for bait; click a cooking tile beside a cooker, then right-click a fish
in the keep-net to cook it; rewards wait in the small pop-up (Transfer). The Cash Shop button
opens cashShop.mpd (offline free cash, "Buying Cash" adds more); right-click a consumable in the
bag (U) to use it, open a Lucky Box or use a Renamer. On the create screen Kinyo (slot 3) and
Sena (slot 4) are bought with that cash. Details: `docs/lui.md`; scenarios
`tests/scenarios/lui_{quest,cook,cash}.fcs` (new command `pick npc|repair|bait|cook <k>`).

## Rules

- Never commit game content (no extracted images, tables or dumps). Tests may assert small facts.
- Guessed rules are `ASSUMPTION A-xxx`, listed in `docs/assumptions.md` (append-only).
- Commits: plain titles, no co-author tags. Local repo only: no remotes, no pushes.
