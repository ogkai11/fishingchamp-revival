# The fight, finish and result in the zone (phase G4b)

GCORE (`docs/fishing.md`) ports the fishing logic headless. G4b draws and plays it from S6 on:
the tension dial, the fight panels, the reel input of both schemes, the effects and sounds, the
finish request, the result handling and the return to seated/ready, and (joined with G4a, section
4) the cork mini window, the minimap close, the hooked fish's line end and the S7 rise step.
Addresses are VAs in FishingChamp.exe. Assumptions: `docs/assumptions.md` section G4b
(A-G4B-01..10).

| Code | What | Original |
|---|---|---|
| `fl_2dui/fight/tension_view.*` | the screen quads and draws of FLTensionSystem: Status (TB_BASE_000 + its mirror), Bar (TB_CONTROL_LINE x5), Round (TB_ROUND_000, turned with the reel), Arrow (TB_ARR_000/001), FishFace (TB_FISH_000..007), Combo (TB_COMBO_000 ring, sparks TB_COMBO_001, bursts 002..004) | |
| `fl_2dui/fight/fight_panels.*` | FlCFightingContol (top bar: line HP, fish distance, gees, line tension game, zone marks, danger, key hints) and FlCFightingCombo (Space timing COOL/GOOD/BAD) | |
| `fl_2dui/fight/sprite_effects.*` | screen-space I2E effects (FIGHTING, WIN, LOSE, M_GREAT/GOOD/BAD, COMBO ...) | |
| `fl_main/procs/main_game_fight.*` | the glue: the W key, the Generate snapshot, sounds, effects, the panel hooks (cases), the panels looked up by address (`panel_message`), give-up, `/avatar/fight/...` probes | fight block |
| `fl_objects/cork_window.*` | FLCorkWindow (avatar): the cork mini window's 3D view (own viewport, camera, water backdrop, CORKMINIWINDOW.TGA) | |
| `CorkWindowFramePanel` (`fl_2dui/fight/fight_panels.*`) | FlCCorkWindowFrame (UI 0x2082130, panel): the frame and its hint box | |
| `FishingVisuals::fish_position`, `MyAvatar::rise_step` | FLFish position (the line end in modes 3/4); S7's step back | |
| small additive changes | `FishingCore::give_up / debug_force_hook / control scheme / reel_proc_mut / space hint` accessors, `SoundHook::effect_playing / fighting_playing`, `ClientSession::on_chat_line / on_fish_debug`, `[net]` lines for the fishing messages, the G3 UI-message filter fix (A-G4B-08), world: lost fight = 0 unless the rod breaks (A-G4B-01) | |

## 1. What the original does from S6 on

1. **S5**: hook clip by size grade, FightingStartTrade. **S6 begin**: tension
   system enabled + visible, UI 0x2082134 (FlCFightingContol at (11, 20); the player box is hidden
   meanwhile) and 0x2082151 (FlCFightingCombo at (0, 0)), cork window off, the fight
   music on the second stream, the fight sound bank.
2. **Every frame**: the per-frame input turns the reel (keyboard scheme: A/D/arrows/mouse
   buttons rotate the reel vector by Reply_Kebord, the round knob turns with it), W/UP = the fish
   pulls faster but the line heals (panel), S/DOWN = pull the line, 1 =
   critical, Space = the combo timing; the avatar update runs the FSM and the tension
   system (Generate, then Animate), the UI ticks the two panels; MainGame render draws the world,
   the tension HUD, then the effect list.
3. **The line tension game** (FlCFightingContol): pulling raises the tension (0..450) and moves the
   marker on the line gauge to the left; the zone (low / middle / high, borders from focus rate)
   raises the reel power (extra gain strength + strength x 2-PP / 3-PP, faster/slower reel); 450 for
   5 s breaks the line (level > 10); above 380 the danger sign blinks.
4. **Combo**: the yellow ring shrinks onto the arrow over each pull pattern; Space while it is at
   80..100 % gives GOOD / COOL, combo + 1, a spark flies to the user gee gauge (+2..5 gee), COMBO
   effects; otherwise BAD and the combo resets; a pattern without Space adds 3.334 fish gee.
5. **Finish**: distance 0 -> FightingFinishReq 1; line HP 0 / line break / STAND UP -> 0 (lost clip
   0x1A, LOSE effect 0x0D, back to S2 with FishingReadyReq). The panels close (the player box
   returns).
6. **FightingFinishReply**: 1 -> WIN effect, keep-net entry and the chat line "%s %.2fcm%s
   You earned %d %s", S8 lift clips until a click -> S2; 0 -> the fish got
   away: reset, stay seated (A-G4B-01); 2 -> the rod broke: stand up (S7), FG count frame hidden.
7. **HP (FIX5, A-FIX5-01..03)**: the line HP is the player's HP (StrikeFishReply p4 = the
   character's HP, maximum 300). Every danger tick lowers both, so the HUD bar and the user gauge
   drop; a snapped line leaves HP 0, which the world keeps. Outside a fight both sides regenerate
   1 HP per 0.4 s (FLMyAvatar). Scenario `fix5_fail_state`: a fight without reeling is
   lost, the HP is 0 and grows again, then a fight that holds the side's key is won.

## 2. Running it

```bash
./build/win64/bin/Release/FishingChamp.exe --warp --fixed-dt 0.0166667 --seed 1 --no-bots --profile-dir out/profiles/g4b_catch \
    --rules build/win64/test_out/g4a/rules_12h.json --scenario tests/scenarios/g4b_catch.fcs --shot-dir out/shots/g4b_catch
python -I tests/scenarios/g4b_oracle_check.py --shots out/shots/g4b_catch --log out/profiles/g4b_catch/Log.txt \
    --pair fight_hud.png=oracle_pangaea_fight.png:hud:20 --pair cork_window.png=oracle_pangaea_cast.png:corkwin:50 \
    --seq catch --work out/g4b_cmp
ctest --preset win64-release -R g4b
```

`g4b_catch` and `g4b_lose` run the real path (seat, aim, click = cast, bite, `key DIK_SPACE tap`
inside the cork's strike window) with G4a's rules copy (bite at 12 s, A-G4A-08). The debug entry
(A-G4B-06) is the extra test `g4b_debug_fight`: `front fish core cast`, `front fish core hook`.
`front fish core scheme <0|1|2>` stands in for the options page (A-G4B-07). Probes:
`expect world /avatar/fight/<key>` with `visible running line_hp distance distance0 side score scheme
patterns combos sparks sparks_arrived effects last_effect panel tension zone user_gee fish_gee
combo_count minimap_closes cork_frame cork_cue cork_hint guide_strike_hint guide_strength_hint
strike_grade fish_state`, and `/avatar/cork_view/{visible,drawn,sprite,colour,viewport,eye,target}`,
`/avatar/fish_pos`.

## 3. Results (WARP, against `RE\oracle`)

Printed by `scenario.g4b_catch.oracle` / `scenario.g4b_lose.oracle` (limits: fight HUD 20 / 25,
world 32, cork window 50). After the join with G4a (the real cast, aim +87 px like frames2.log):

| Our shot | Original | RMSE whole | RMSE region | Notes |
|---|---|---|---|---|
| g4b_catch `cork_window` (S3, float) | oracle_pangaea_cast.png | 14.61 | cork window 45.66 | frame, hint box, cork and water as in the capture; the lower 45 % of the 3D view is black in ours (A-G4B-09); the capture's cast went elsewhere (frames.log) |
| g4b_catch `fight_hud` (S6 begin) | oracle_pangaea_fight.png | 14.13 | fight HUD 17.91 | same fish (Perch 28.63 cm), seat 0, 12:00; minimap closed in both now; the arrow / combo ring and the face wobble depend on the pattern clock |
| g4b_catch `fight_reeling` (2 s of circles) | oracle_pangaea_fight_reeling.png | 16.58 | fight HUD 22.55 | arrow position and the fish gee fill depend on the pattern |
| g4b_catch `result` (S8) | oracle_pangaea_result.png | 16.58 (main: 16.82) | world 18.02 (main: 18.09) | the same chat line and camera; since FIX3 the arm is raised with the fish (the rod hidden) and the Fish viewer shows the Perch (viewer RMSE 2.89, its entry 0.02) |
| g4b_lose `fight_start` | oracle_pangaea_fight.png | 14.15 | fight HUD 17.92 | |

Before the join (debug entry, no cast turn, minimap open): fight_hud 16.72 / 14.79, reeling
18.26 / 19.13, result 28.20 / 28.62.

Message order (from the first BiteFishNotify, `[net]` lines vs run 5's frames): the catch matches
frames2.log exactly (11 messages: Bite, Strike, StrikeReply, FightingStart, FinishReq, FinishReply,
Gold, Exp, Durability, FishingReadyReq, FishingReadyNotify). The loss matches frames4.log for every
client message; the world's answer differs by A-G4B-01 (0 + ChangeDurability instead of 2).

`oracle_pangaea_lost.png` shows the original's status-2 reaction (knocked down); with A-G4B-01 that
is the rod-break case, so g4b_lose shows the seated LOSE effect instead (no comparison).

## 4. Joined with G4a

**One reader each.** MainGameProc reads the "pressed" keys (Space, W/UP, S/DOWN, 1; the key-up
latch is consumed by the first read) and copies the player's stats into the core
(`Impl::sync_core_inputs`, HP only outside the fight); MainGameFight only sets the W key on
FlCFightingContol and builds the Generate snapshot. The fight sound bank is loaded once, when the
avatar enters S6. G4b's event pre-check (sounds without restarting playing buffers,
effects, fight keys, hints, FLFish state) runs before G4a's event switch.

**Panels looked up by address** (the GCORE names were
guesses and are corrected): is **FlCGameInMiniMap** (UI 0x2082101 shows it at (0x347,
0x95)); the fishing code (exe) at
ThrowCorkReply and StrikeFishReply, which is why the original's fight and
result captures show the minimap folded. is **FlCCorkWindowFrame** (returns
it); is its hint. (boss gauges) is logged for the boss
lane.

**The cork mini window.** (GCORE's `kUiLineHud` events: on when the cast clip ends,
off at a strike, reel-in or stand-up) sets FLCorkWindow and broadcasts UI 0x2082130 (2 / 1);
shows FlCCorkWindowFrame (80 x 173, image "CorkMiniWindow" with the move cross) at
64 = (0x2E0, 0x70). Its OnInit caches the MStatic child (the hint box at
(-6, 178), MResource2DList "ddd" of 3 images) and hides it; shows "There are different
float movements based on the fish, bait, and size." while the float waits (levels <= 20); with the
beginner flag shows image 2 / 3 when the cork frame is outside / inside its strike
window. The 3D view (FLCorkWindow, `fl_objects/cork_window.h` has the full description) is drawn by
MainGame render after the tension HUD and the effects, into a 77 x 161 viewport at
(X+2, Y+10): cleared black, the cork model seen from 1 unit behind and 40 degrees above the cork
(camera fov pi/4, near 0.1, far 10), the water body's current frame on a 1 x 1.4 backdrop 0.9 beyond
the cork (white by day, the SUN.INF ambient at night), then CORKMINIWINDOW.TGA (a thin frame) over it.
G4c: after the backdrop, on the window draws the water plane (0.54 x 0.4 at the
water line around the cork, depth-tested: it hides the submerged cork); this was the black bottom
of A-G4B-09 (A-G4C-01). The frame is movable (MPD flags 5): MFrame's drag moves it, every draw
stores its clamped position /64, the button-up moves the 3D
view there and snaps the frame onto it; the next show uses it (A-G4C-04).

**The hooked fish.** FLFish follows the cork while line modes 0..2 run; in modes
3/4 it rises to the water line -0.4 at 0.26 per second and the line ends there (p1 = p2).
The original draws no fish model while it fights (A-FIX3-07); FIX3 draws it in the hand at S8. G4c ports its swim (the hooked state
`docs/fishing.md` "G4c"): x / z sway around the cast point, FGTWAVE rings and the
FIGHTPTC burst (drawn by X1) when the pull level changes; the line end follows it. Other
avatars (L6c) use the same FishingVisuals, so their line ends at their FLFish position too.

**Events G4a left.** kHint: are one-line setters the linker folded; the fishing
code calls them on the guide object (ctor, the new players' guide popup of
kTip) - recorded and logged, nothing drawn (like kTip, A-G4A-05); is the strike grade
(avatar). kFishState: the FLFish anim list (recorded). kAvatarStep: S7's arc moves the avatar
back along its world row 2 unless the ground is blocked, the camera follows.

## 5. FIX6: the gee bars, the critical hit, the fish skill

User issue 5 ("my superpower bar never fills; the fish's bar does nothing"). Assumptions A-FIX6-01..06.

| Code | What |
|---|---|
| `fl_objects/tension/fight_skills.*` | FLTensionSystem's two timed lists: the critical hit and the fish skill, run by Animate after the round triggers; avatar |
| `FishFaceHud::set_mood / unlock` | the face moods 4..7 (TB_FISH_008..015) |
| `FightingControlPanel::skill_key` -> `FightPanelContext::critical` | the '1' key: tier by user gee, the gee spent |
| `FishingCore::critical / fish_skill` | the calls from the panels (focus power, the fish category) |
| `SpriteEffects::stop`, `digit_cell` | (stop an effect / the skill rows), the digit atlas cells |

**The user gee** grows only from the combo: Space while the yellow ring is in the last 20 % of its
shrink (pattern progress 0.8..1.0) gives GOOD / COOL, combo + 1, and a spark that reaches the gauge
1 s later with 2 / 3 / 4 / 5 gee (combo 1..5 / 6..10 / 11..15 / 16+). A Space earlier is BAD (combo
lost); a pattern without Space adds 3.334 fish gee and loses the combo. This path worked before FIX6
(proved with injected keys in `fix6_superpower`); the user had not hit the ring. The game teaches
it with the random system-chat tips below level 11 (GAMEINMESSAGE 0xA8..0xAA, 0xA3, 0xA4).

**'1' (critical hit)**: below 25 gee nothing; else tier 0 (25..50), 1 (50..75), 2 (75..99),
3 (100, sound 0xD); the gee goes to 0 and the fish loses focus power * (3 tier + 2) of its distance
(tier 0: x2, tier 3: x11), the score grows by it, the damage digits fly, the fish face shows its
hurt mood (tier 3: USKILL_001_01, the face hidden).

**The fish gee** grows 2.857 per second (and 3.334 per pattern without Space); at 100 the fish uses
a skill and the per-second growth stops until it ends: flee (5..10 s: the arrow and the face
vanish, FISH_SKILL_001), recover (5 s: the fish swims 2..4 % of its start distance away each
second, four times), resist (4..10 s: FISH_SKILL_002, the side cues, the reel turn flags cleared).

Probes: `/avatar/fight/{progress,space_hint,space_done,judged,cool,good,bad,criticals,
critical_tier,critical_damage,critical_active,critical_on,fish_skills,fish_skill,fish_skill_active,
fish_skill_used,input_on,arrow_visible,face_visible,face_mood}`. Tests: `unit.fix6_*`,
`assets.fix6_gee_flow_panels`, `scenario.fix6_superpower` (14 timed Space presses, '1', the fish
skill to its end, with the shipped fight rules).
