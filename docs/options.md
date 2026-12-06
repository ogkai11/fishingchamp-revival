# Options (phase L9): the OPTION page, options.json, the window icon

What the original's options are, where it kept them, what the rewrite ports, and how it is tested.
Assumptions: `docs/assumptions.md` A-L9-01..06.

## 1. The original's options

| Setting | Where the original keeps it | Read / write | Used by |
|---|---|---|---|
| StreamVolum (BGM volume, centibels) | `Models\Sounds\SoundLog.ini` `[Sound Option]` | | FLSoundMgr (applies it) |
| EffectVolum (every other sound) | same | same | FLSoundMgr |
| MapOption (texture details: 1 High, 0 Low) | registry `HKLM\Software\BETO\FishingOn` DWORD | | FLApp -> LeNewMap (only 0 is ported, A-R3-01) |
| bUsePoll (fight reel input) | registry BYTE | | when set (the USB fishing pole), else 0 |
| FishingPoll (2 bytes, default 1, 2) | registry | | the pole device (DBPoll.dll) |
| bMotor (default 1) | registry DWORD | same | the pole's vibration motor |

The page is **FLCSoundOption** (common.mpd frame 0x2088100, "OPTION"), opened from
the in-game MENU (FlCGameSystemMenu id 14), the Map Select MENU (FlCMapSystemMenu id 4) and the
aquarium MENU (id 8). The common manager shows it centred and modal.

| Part | What it does |
|---|---|
| OnInit | caches the children; the two sliders get 10 positions at 0 |
| Open | the sliders from the volumes: < -4499 cB -> 0, < -3999 -> 1, ... < -499 -> 8, else 9 |
| OnShow | tab 0 Sound (sliders, gauges, ON/OFF), 1 Video (High / Low from MapOption), 2 Controls; the back picture's frame = the tab; the Controls tab disabled at the end |
| Tick | Sound tab: slider 0 -> ON/OFF off and gauge 0, else ON and gauge 11 x position |
| Click | ON/OFF switched off -> its slider to 0; the control checks pick the pending choice; X / Cancel close and drop the pending choice; then close |
| OK | positions -> centibels (-10000, -4000, -3500, -3000, -2500, -2000, -1500, -1000, -500, 0), (save + apply), MapOption = High checked |

The sliders are MScrollBars: count / position (thumb offset =
track x position / (count - 1), clamped to track - 1, track = bar - thumb length), Start/End step
by 1, a press on the bar pages by 2, the thumb drags.

## 2. The rewrite

| File | What |
|---|---|
| `fl_main/game_options.*` | `options.json` in the profile folder: the six values under their original names, load / save (temp file + rename), defaults |
| `fl_2dui/panels/options_panel.*` | `OptionsPanel` (FLCSoundOption), `MapSystemMenuPanel`, `open_options` |
| `fl_2dui/widgets/control.*` | `ScrollBar::set_count / set_pos`, paging and the thumb drag (A-L9-05) |
| `fl_2dui/managers/managers.cpp` | case 0x2088100: show centred + modal / hide |
| `fl_main/main.cpp` | `UiRoot::options` hooks: volumes = `SoundMgr` (applied at once, saved to options.json), MapOption, (the running fight core takes it at once: `MainGameHost::set_reel_scheme`); `expect world /options/...`; the window icon |
| `fl_main/sound_mgr.*` | `Config::load_volumes / save_volumes`: options.json instead of SoundLog.ini |
| `engine/platform/window.*` | `Window::set_icon_file`: the game folder's FishingChamp.ico for the class and WM_SETICON |

Start-up: options.json is read before the sound manager; = `--reel` if given, else
bUsePoll (the soak bot always reels with circles). The Controls tab is enabled and its second
choice is the mouse-circle reel, drawn with the file's "Mouse" picture (A-L9-02, a deliberate
offline extension). The pole's own settings page (FlCFishingPoll_Option) is not ported: the shipped
menu has no button for it (A-L9-04).

Log lines: `Options: options.json (bUsePoll 0, MapOption 0, new)`, `Options: OK (stream -2500 cB,
effect -10000 cB, MapOption 1, bUsePoll 1)`, `Options: reel input mouse circles (bUsePoll 1)`,
`Options: closed`, `Options: --reel keyboard overrides bUsePoll for this run`, `Window icon: FishingChamp.ico`.

Scenario probe `expect world /options/<field>`: the options.json fields, `reel_scheme` the live
`live/stream_volume` / `live/effect_volume` (the sound manager), `page/...` (visible,
tab, pending, keys_checked, mouse_checked, bgm_on, effect_on, high_checked, low_checked, slider0,
slider1).

## 3. Tests and results

| Test | What |
|---|---|
| `scenario.l9_options` (+ `.log`, `.shots`) | empty profile, real inputs: Map Select -> create -> channel 1 -> MENU -> OPTION; BGM thumb dragged 9 -> 4, Effect ON/OFF off, Video High, Controls Mouse, OK (options.json: -2500 / -10000 / 1 / 1); walk, sit, cast, bite, Space, reel with mouse circles **without `--reel`**: distance 397 -> 229 after 2 s of circles, the fish is landed |
| `scenario.l9_options_persist` | same profile: options.json read at start-up (the sound manager at -2500 / -10000), the page shows sliders 4 / 0, Mouse checked, High checked; Cancel keeps all |
| `scenario.l9_options_override` | same profile with `--reel keyboard`: bUsePoll stays 1 |
| `scenario.l9_options_mapselect` (+ `.imgdiff`, `.video`) | the page over Map Select vs the original client (oracle run `RE\oracle\runs\l9_options`, captures `RE\oracle\oracle_options_sound.png` / `_video.png`; the original then had both volumes at -10000 and MapOption 1, seeded from `tests/data/l9_oracle_options.json`): **RMSE 0.0108 / 0.0107, max 1** with the mask `tests/masks/l9_options_mapselect.json` (the Controls tab of A-L9-02 and the MENU button's hover picture); 13.1 without it |
| `scenario.l9_icon` | a hidden run: the window class has a big and a small icon and WM_GETICON returns them; the icon is drawn to `test_out/shots/l9_icon/icon.png` |
| `assets.l9_*` / `unit.l9_*` | the ladders, options.json round trip and fallbacks, the real page: centred at (371, 277), slider thumb at 0 / 49 / 111 for positions 0 / 4 / 9, drag 56 px -> position 4, paging |

The original client confirmed (oracle run l9_options): the page opens at the same place, has only
the Sound and Video tabs, a click where the Controls tab would be does nothing, and the Low radio
sits on the word "Low" exactly as ours (both come from the file).
