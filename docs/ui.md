# The UI toolkit on the MPD screens (phase U1, FL_2DUI)

What `engine/assets/mpd.*` and `fl_2dui/` port, where the evidence is, how it is tested, and what
later phases (G2 first) build on. Addresses are VAs in FishingChamp.exe; `0x1000xxxx` are in
MRenderDX9.dll. The byte format is `docs/formats/mpd.md` (summary of `SH\reports\A5_mpd_format.md`).

## 1. Results

All numbers are real WARP runs against the original client's screenshots (`RE\*.png`), measured
with `tools/imgdiff.py` (RMSE and max channel difference over the unmasked pixels).

| Check | Reference | Mask | PLAN gate | Result | ctest gate |
|---|---|---|---|---|---|
| A5 CPU composite of MapSelect (`fc_dump mpd --composite`) | `screen_zone_list_full.png` | `mapselect_dynamic.json` (selected + hovered tile, notice) | RMSE ≤ 6 | **0.0000, max 0** | 0 / 0 |
| `u1_mapselect`: Map Select, Tournament hovered | `character_select.png` | `mapselect_text.json` | RMSE ≤ 4 | **0.0109, max 1** (258 px off by 1) | 0.05 / 1 |
| `u1_mapselect`: Sanctuary clicked (radio Push), Bamboo hovered | `screen_zone_list_full.png` | none | – | **0.0119, max 1** | 0.05 / 1 |
| `u1_charcreate`: character creation, empty state | `flow_start.png` | `charcreate_empty.json` (NVIDIA overlay only) | RMSE ≤ 5 | **0.0030, max 1** (20 px off by 1) | 0.05 / 1 |
| `u1_msgbox`: box 0x2089000, text 0x3a, dialog rectangle | `step4_fresh.png` | `msgbox_dialog_only.json` | RMSE ≤ 6 | **0.0000, max 0** (text included) | 0 / 0 |
| `u1_msgbox`: same, whole frame | `step4_fresh.png` | none | – | **0.0106, max 1** | 0.05 / 1 |

The off-by-one pixels are alpha-blend rounding (D3D11 float blend on WARP vs the D3D9 driver; the
MapSelect composite with Pillow's integer blend is exact). The notice text "Select Character"
of the character-create screen and the message box text are drawn by the GDI text renderer and
match pixel for pixel, so the plan's "title bar text" mask is not needed.

Other checks: `assets.mpd_parity` (all 26 files: every node, property, DIB header and resource
reference identical to `mpd_full.py`, every byte known, 1,532 images pixel-identical),
`assets.mpd_*` (facts: 45 MapSelect images, 11 tiles with ids 1..11, Ready + Menu (id 32), the
panels the game looks up, 184 of the 185 registered game classes present - all but
FlCLoginList), `unit.ui_events*` (click → 0x10000 with the ControlID, disabled buttons ignore
clicks, Limit in cp949 bytes, digits-only, hover/capture, radio groups, auto-repeat, panel lookup
by class + ControlID, FLCFrameRoot positions), `render.ui_text_aliased`, `scenario.u1_exit_prompt`.

## 2. Structure

| Part | File | Original |
|---|---|---|
| MPD loader | `engine/assets/mpd.*` (+ generated `mpd_classes.inc`) | MObject::Load -class readers (A5 report) |
| Controls | `fl_2dui/widgets/control.h`, `control.cpp`, `button.cpp`, `edit_box.cpp` | MStatic … MListBox (exe) |
| Page (binder) | `fl_2dui/mpd_binder.*` | MPage, loader |
| Panels | `fl_2dui/panels/panel.h`, `common_panels.*` | FLCFrameCommon, FLCFrameRoot |
| Managers | `fl_2dui/managers/managers.*` | FLCommonControl, FLServerControl, FLBGControl, FLCharacterControl |
| Root | `fl_2dui/ui_root.*` | FL2DUI: create, Broadcast, render, input |
| Text | `fl_2dui/text_renderer.*` (strings from `fl_data`: GAMEINMESSAGE, STRINGDATA) | MFontDx / ID3DXFont |
| Drawing | `fl_2dui/ui_renderer.*` | the D3DX sprite of MRender, colour fill |
| App glue | `fl_main/ui_hooks.*`, `fl_main/main.cpp` | FLApp::Create; WndProc |
| Viewer | `tools/fc_viewer --mpd <Screen>` | – |

### 2.1 Controls (behaviour that was read from the code)

- **Lookup.** Panels are found by class tag among the page root's children (FLCFrameRoot);
  their children by ControlID caches the character-create
  children by id, caches the message box's OK button (id 2) and text (id 1).
  `Control::find_by_id`, `Page::find_panel(tag)`. Names are optional (scenarios use them).
- **Positions** are parent-relative; images draw at native size, children after parents in file
  order (A5 report §6).
- **Buttons** (draw; mouse down / up; state; enable;
  repeat): states 0 Normal, 1 Disable, 2 Push, 3 Over, 4 PushOver; exactly one state
  child draws. Down: Push + capture. Up inside: Over and the click event 0x10000 if the button
  held the capture; up outside: Normal. A button in state Normal under the cursor while nothing
  holds the capture draws Over (hover without a mouse-move message). Disabled: always state 1.
  Auto-repeat (`0x02020030`, scrollbar arrows 500 ms) re-fires the click while pushed.
- **Check / radio**: checked → state Push,
  hover while checked → PushOver; the release toggles the check and fires the click.
- **Edit box** (draw; WM_CHAR; insert; alignment): flag 0x2
  paints the Fill colour; one line per row, row height = the font height (MFontDx), each
  line clipped to the box; 0x200000 centres, 0x100000 right-aligns; password draws '*';
  ReadOnly ignores input; backspace (8), Enter (13: newline in multi-line boxes, and the click
  event in every box); digits-only (0x8000000); Limit counts cp949 bytes and never splits a
  double-byte character; a single-line box without AutoHScroll takes only what fits its width.
- **Progress bar**: the image cropped to value/max (ftol) in the direction of flags
  0x300000; nothing when value > max or max = 0.

### 2.2 Root, managers, message bus

- **Page slots** (FL2DUI, load, release): 0 backgrounds, 1
  CharCreate/popups/Shop, 2 common, 3 the state's main screen, 4 GameInUISub/Quest.
- **Broadcast(msg, a, b, c)**: the common manager, the state manager
  the sub UI (not built yet). Each manager switches on `msg`; `a = 1`
  hides that panel, `a = 2` shows it. Every broadcast is logged as `UI message 0x… (a, 0x…, c)`.
- **Render**: the background manager first, then the sub UI (Quest.mpd,
  GameInUISub.mpd), then the state manager's pages, then the common manager on top (message boxes
  and system menus are above every screen). A frame's first show after a hide
  moves it to the end of its parent's list, so the last shown frame draws on
  top (A-LUI-19).
- **Input**: the common manager first; while a message box is up nothing else gets
  input (A-U1-02); then the state manager. `UiRoot::feed_frame_input` turns the window-level
  state of a frame (cursor, button edges) into the message-style calls; keys and typed text go
  to the focused edit box.
- **FLCFrameRoot** (hide all, init all, show at, show aligned,
  hide): every manager loads its page, hides all panels, runs their OnInit, then shows
  what the screen needs. Show runs the panel's OnShow; the position applies on the first show
  after a hide (+200 flag). Alignment 0 centres on the screen: the 281×194 message box lands at
  (372, 287), matching `step4_fresh.png`.
- **Managers ported**: Common (init, messages: boxes 0x2089000/0x2089100,
  system menus 0x2089901–03), Server/Map Select, BG
  Character (CharSelect, CharCreate, positions).
- **Panels ported**: message boxes (init, show, text,
  auto-close, OK; text 1/0x3a → SetState(8)), character-create notice
  (STRINGDATA 0x47), character-create choice (init, show,
  draw: default picture shown / Create hidden while nothing is selected; MENU → exit
  prompt). Every other game frame is a generic `Panel` (shows, hides, draws, bubbles events).

### 2.3 Text

GDI rasterizes each glyph once (aliased, NONANTIALIASED_QUALITY) into a 1024² atlas (white,
alpha = ink); glyphs draw through the UI sprite modulated by the text colour, clipped per
line. Font = the MFontDx desc: Height = abs(height) passed as the cell height, Weight, Italic,
CharSet 0 → DEFAULT_CHARSET. Strings are cp949 in the data and UTF-16 for GDI. A CR left at the
end of a GAMEINMESSAGE token counts for centring (its GDI advance) but draws nothing: this is what
places "server." exactly where the original drew it. Korean text renders through Windows font
linking (Tahoma has no Hangul; visible in `fc_viewer --mpd GameInUI`).

## 3. Assumptions (also in `docs/assumptions.md`)

- **A-U1-01 Radio state from the file.** The flag 0x10000 stored on the Sanctuary tile does not
  make it draw Push at load: `character_select.png` and `step4_fresh.png` show it Normal. Initial
  check state = unchecked.
- **A-U1-02 Modal message boxes.** While box 0x2089000/0x2089100 is up, only the common page gets
  mouse input (the panel's sub-object /(0); reads like it).
- **A-U1-03 Missing state children.** PushOver → Push → Normal, Over → Normal (shipped buttons
  have all of theirs).
- **A-U1-04 Radio groups.** A checked radio unchecks the radios with the same parent.
- **A-U1-05 Progress bar range** defaults to 100 (the value saved in the files).
- **A-U1-06 List columns.** MColumnInfo field 2 read as DT_ flags (1 centre, 2 right, 4 vertical
  centre); A5 marks it as a guess. No reference screenshot shows a list yet.
- **A-U1-07 Caret.** 1 pixel wide, line height tall, no blink (the blink timer was not traced);
  multi-line boxes put it after the text.
- **A-U1-08 Two-button box.** OK (2) and Cancel (3) close FlCErrMsgBoxTwo_Common; its per-text
  follow-ups are G2's.
- **A-U1-09 Escape on Map Select.** reacts to WM_KEYUP VK_ESCAPE; the app delivers key
  downs only, so the down edge opens the exit prompt.
- **A-U1-10 No mouse cursor sprite.** FLMouse (`CURSOR_%03d.BMP`) is G3's; the reference
  screenshots show none either.

## 4. Interfaces for G2 (front screens) and later phases

- `fc::ui::UiRoot` (owned by `main.cpp`; G2's procs get it through the proc factory,
  `FLApp::set_proc_factory([&ui](int state) { ... })`): `broadcast(msg, a, b, c)`; `set_state_ui(std::unique_ptr<UiManager>)`
  (the per-state manager, G2 calls it from the procs like do);
  `bg().load(0x208000N)` + `bg().message(id, 2, 0, 0)`; `load_page/release_page(slot)`;
  `find_control(name)`; `request_state` (wired to `FLApp::set_state`); `log`; `events()`;
  `gamein_raw(id)` / `string_text(id)` (FL_DATA tables, `Config::data`).
- Managers: subclass `UiManager` (`init`, `release`, `message`, `input`, `pages`). Ready to extend:
  `ServerControl` (Map Select), `CharacterControl` (`init` CharSelect, `init_create`), `BgControl`,
  `CommonControl`.
- Panels: subclass `Panel` (`on_init`, `on_show`, `tick`, `handle(src, event)`),
  register with `register_panel(tag, factory)` (before the page loads; built-ins in
  `register_builtin_panels`). Inside a panel: `find_by_id_as<Button>(id)`, `set_frame`,
  `set_visible`, `set_enabled`, `EditBox::set_text_cp949`, `ProgressBar::set_value/set_range_max`,
  `ListBox::add_row`, `ui()->broadcast(...)`.
- Scenario: `ui show MapSelect|CharCreate|CharSelect|<file>`, `ui click <Name|Class|Class/id>`,
  `expect ui <…> visible|hidden`, **`ui msg <id> <a> <b> [c]`** (new: FL2DUI::Broadcast).
- App: `--no-ui` runs without FL2DUI (used by the G1 skeleton scenarios, whose expectations are
  "no UI": with the UI the first Alt+F4 box stays up and the next Alt+F4 hides it, see
  `u1_exit_prompt.fcs`).
- **G2 (done, `docs/front_screens.md`)**: the Map Select and character select/create panels, the
  UI state machine (`UiRoot::request_ui_state`), the background/foreground render split
  (`render_background` draws with Z off like), `ui::FrontGame` for the panels' game calls.
- **Follow-ups**: (1) done at the main merge: the box texts and the notice read FL_DATA's
  GAMEINMESSAGE (raw tokens, CR kept) and STRINGDATA tables; the temporary U1 loader is gone.
  (2) G2: Map Select tile/Ready logic (FlCServerFrame handler), the CharSelect panels, the
  char-create slot/preview/create handlers (cases 1..0x19, 0x36), per-character stat
  digits, the player level for. (3) Formatted message texts.
  (4) Sounds of button state changes (MWave; no shipped file has MWave).
