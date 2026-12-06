#!/usr/bin/env bash
# Full verification: configure + build + every CTest test + the finished phases' scenario runs.
# Exit code 0 = everything passed. Run from Git Bash (any folder):  ./scripts/verify.sh
#
# The build uses the "Visual Studio 17 2022" generator through CMake presets, so no
# VS developer prompt (vcvars) is needed: CMake finds MSVC through vswhere.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

# --- tools -------------------------------------------------------------------
if ! command -v cmake >/dev/null 2>&1; then
  export PATH="/c/Program Files/CMake/bin:$PATH"
fi
command -v cmake >/dev/null || { echo "verify: cmake not found" >&2; exit 1; }
command -v ctest >/dev/null || { echo "verify: ctest not found" >&2; exit 1; }
PY="$(command -v python || command -v py || true)"
[[ -n "$PY" ]] || { echo "verify: python not found" >&2; exit 1; }
"$PY" -I -c "import PIL, numpy" || { echo "verify: needs Pillow + numpy (python -m pip install --user pillow numpy)" >&2; exit 1; }

CONFIG="${FC_CONFIG:-Release}"
BUILD_PRESET="win64-$(echo "$CONFIG" | tr '[:upper:]' '[:lower:]')"
EXE="$ROOT/build/win64/bin/$CONFIG/FishingChamp.exe"

step() { printf '\n==== %s\n' "$*"; }

# A check that exits 77 has no reference data on this machine (the original client's captures, the
# reference parsers - private data, not in the repo): reported as SKIPPED, and verify goes on. Any
# other non-zero exit fails verify.
skippable() {
  local what="$1" rc=0
  shift
  "$@" || rc=$?
  if [[ $rc -eq 77 ]]; then
    echo "verify: SKIPPED ($what: its reference data is missing, see the line above)"
  elif [[ $rc -ne 0 ]]; then
    echo "verify: $what failed (exit $rc)"
    exit 1
  fi
}

# --- configure, build, test --------------------------------------------------
step "configure (cmake --preset win64)"
cmake --preset win64

step "build (cmake --build --preset $BUILD_PRESET)"
cmake --build --preset "$BUILD_PRESET" -- -nologo -verbosity:minimal

step "tests (ctest --preset $BUILD_PRESET)"
# Parallel by default (FC_CTEST_JOBS, default 6 on the 12-core dev box; every test runs hidden).
# FC_SKIP_CTEST=1 skips this step, e.g. after `ctest --rerun-failed` already covered it.
if [[ "${FC_SKIP_CTEST:-0}" == "1" ]]; then
  echo "verify: ctest skipped (FC_SKIP_CTEST=1)"
else
  ctest --preset "$BUILD_PRESET" --output-on-failure --parallel "${FC_CTEST_JOBS:-6}"
fi

# --- scenario runs (the PLAN §2.1 command lines, outputs under out/) ----------
# Each phase appends its scenarios here. A private profile folder keeps the log out of
# %LOCALAPPDATA%.
run_scenario() {  # name, then extra exe args
  local name="$1"; shift
  local profile="out/profiles/$name" shots="out/shots/$name"
  rm -rf "$profile" "$shots"
  step "scenario $name"
  "$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --profile-dir "$profile" \
    --scenario "tests/scenarios/$name.fcs" --shot-dir "$shots" --no-audio "$@"
  echo "exit code: 0"
}

# P0: window, clear, screenshot, log.
run_scenario p0_window --no-ui
"$PY" -I tools/imgdiff.py --got out/shots/p0_window/p0_clear.png --ref-solid "#000000" \
  --size 1024x768 --max-rmse 0 --max-diff 0
"$PY" -I tools/check_log.py out/profiles/p0_window/Log.txt "Application Start!"

# A1: archives and images, against the reference parser and Pillow (also part of ctest -L assets).
step "A1 parity (igd.py, Pillow)"
FC_DUMP="$ROOT/build/win64/bin/$CONFIG/fc_dump.exe"
skippable "igd parity" "$PY" -I tests/assets/igd_parity.py --fc-dump "$FC_DUMP"
"$PY" -I tests/assets/image_parity.py --fc-dump "$FC_DUMP"

# A2: FOB tables against SH/tools/fob.py and the decoded FISH table (also in ctest -L assets).
step "A2 parity (fob.py, fish_table_decoded.csv)"
skippable "fob parity" "$PY" -I tests/assets/fob_parity.py --fc-dump "$FC_DUMP"

# A4: the FLM loader against the reference decoder (also part of ctest -L assets).
step "A4 parity (flm_full.py)"
skippable "flm parity" "$PY" -I tests/assets/flm_parity.py --fc-dump "$FC_DUMP"
# A6: effect formats (PTC, I2E, AQU, REF) against the offset-table decoder (also in ctest -L assets).
step "A6 parity (effects_parity.py)"
"$PY" -I tests/assets/effects_parity.py --fc-dump "$FC_DUMP"
# G1: state machine 1 -> 2 -> 4 -> 7 -> 8 (state 8 quits the app by itself), original log order.
run_scenario g1_states --no-ui
"$PY" -I tools/check_log.py --in-order out/profiles/g1_states/Log.txt   "Begin StateGameStart OK!" "End StateGameStart OK!" "Begin StateServerChoice OK!"   "End StateServerChoice OK!" "Begin StateCharChoice OK!" "End StateCharChoice OK!"   "Begin StateMainGame OK!" "End StateMainGame OK!" "State begin 8 (Quit)"

# G1: input commands end to end, then determinism: a second run of the same scenario with
# --fixed-dt must give the same Log.txt (dates/times normalised by tools/log_diff.py).
run_scenario g1_input --no-ui
"$PY" -I tools/check_log.py out/profiles/g1_input/Log.txt "UI message 0x2089901 (2, 0x0, 0)"   "UI message 0x2089903 (2, 0x0, 0)" "UI message 0x2089902 (2, 0x0, 0)" "Screenshot: ScreenShot000.png"
rm -rf out/profiles/g1_input_rerun out/shots/g1_input_rerun
step "scenario g1_input (rerun for determinism)"
"$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --profile-dir out/profiles/g1_input_rerun   --scenario tests/scenarios/g1_input.fcs --shot-dir out/shots/g1_input_rerun --no-ui --no-audio
"$PY" -I tools/log_diff.py out/profiles/g1_input/Log.txt out/profiles/g1_input_rerun/Log.txt

# R1: developer overlay (--debug-ui) on WARP; the rest of the frame stays the black clear.
run_scenario r1_debug_ui --debug-ui --no-ui
"$PY" -I tools/imgdiff.py --got out/shots/r1_debug_ui/r1_debug_ui.png --ref-solid "#000000" \
  --size 1024x768 --max-rmse 0 --max-diff 0 --mask tests/masks/r1_debug_ui.json
"$PY" -I tools/check_log.py out/profiles/r1_debug_ui/Log.txt "Debug overlay: on"

# A3: I3D models, against SH/tools/i3d.py + i3d_bulk.py (also part of ctest -L assets).
step "A3 parity (i3d.py, i3d_bulk.py)"
skippable "i3d parity" "$PY" -I tests/assets/i3d_parity.py --fc-dump "$FC_DUMP"

# R2: the viewer's screenshots (also ctest render.viewer_*; images for review under out/r2).
step "R2 viewer shots"
VIEWER="$ROOT/build/win64/bin/$CONFIG/fc_viewer.exe"
"$VIEWER" --warp --avatar 1 --clip 0 --shot out/r2/c01.png
"$VIEWER" --warp --model Fishes/F000100_H.i3d --shot out/r2/fish.png

# W2: states 1 -> 2 -> 4 -> 7 through the real message flow (no debug `state`), then the same
# profile again (the character is listed and enters the world). Determinism: a second fresh run
# gives the same Log.txt. ZoneListReply answers the select click's ZoneListReq (A-W2-18), so it
# comes after the character creation.
run_scenario w2_session
"$PY" -I tools/check_log.py --in-order out/profiles/w2_session/Log.txt "Begin StateGameStart OK!" \
  "Connect To LogIn Server OK!" "Begin StateServerChoice OK!" "Receive GS Key: 20070601" \
  "Begin StateCharChoice OK!" "[world] character created: 'Tester' slot 1 id 1" \
  "Zone List Reply Success!" "Character Selected OK!" "Begin StateMainGame OK!" "Scenario quit after"
rm -rf out/profiles/w2_existing_profile out/shots/w2_existing_profile
mkdir -p out/profiles/w2_existing_profile
cp out/profiles/w2_session/profile.json out/profiles/w2_existing_profile/profile.json
step "scenario w2_existing_profile"
"$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --no-audio --profile-dir out/profiles/w2_existing_profile \
  --scenario tests/scenarios/w2_existing_profile.fcs --shot-dir out/shots/w2_existing_profile
"$PY" -I tools/check_log.py out/profiles/w2_existing_profile/Log.txt "[world] profile loaded: 1 character(s)" \
  "Begin StateMainGame OK!"
rm -rf out/profiles/w2_session_rerun out/shots/w2_session_rerun
step "scenario w2_session (rerun for determinism)"
"$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --no-audio --profile-dir out/profiles/w2_session_rerun \
  --scenario tests/scenarios/w2_session.fcs --shot-dir out/shots/w2_session_rerun
"$PY" -I tools/log_diff.py out/profiles/w2_session/Log.txt out/profiles/w2_session_rerun/Log.txt

# W3: the starter kit through the real app (also in ctest -L scenario); the item rules are
# ctest -L world (world.items_*).
run_scenario w3_items
"$PY" -I tools/check_log.py out/profiles/w3_items/Log.txt "[world] starter kit for 'Tester': 4 item(s)"

# A5: the MPD decoder against the reference decoder (tree, coverage, pixels of all 26 files) and
# the CPU composite of Map Select against the original client's screenshot.
# Default: the first folder above the repo (at most 3 levels, so lane worktrees find it too) that
# holds oracle/; without one, the folder above the repo (the reference checks then skip).
default_ref_dir() {
  local d="$ROOT" i
  for i in 1 2 3; do
    d="$(cd "$d/.." && pwd)"
    [[ -d "$d/oracle" ]] && { echo "$d"; return; }
  done
  (cd "$ROOT/.." && pwd)
}
REF="${FC_REF_DIR:-$(default_ref_dir)}"
step "A5 parity (mpd_full.py) and composite"
skippable "mpd parity" "$PY" -I tests/assets/mpd_parity.py --fc-dump "$FC_DUMP"
mkdir -p out/a5
"$FC_DUMP" mpd MapSelect.mpd --composite out/a5/mapselect.png > /dev/null
skippable "imgdiff screen_zone_list_full.png" "$PY" -I tools/imgdiff.py --ref "$REF/screen_zone_list_full.png" --skip-missing-ref --got out/a5/mapselect.png   --mask tests/masks/mapselect_dynamic.json --max-rmse 6

# U1: screens through the UI toolkit against the original client's screenshots (PLAN gates:
# 4 / 5 / 6; the ctest scenario tests hold the tightened gates).
run_scenario u1_mapselect
skippable "imgdiff character_select.png" "$PY" -I tools/imgdiff.py --ref "$REF/character_select.png" --skip-missing-ref --got out/shots/u1_mapselect/mapselect_hover.png   --mask tests/masks/mapselect_text.json --max-rmse 4
skippable "imgdiff screen_zone_list_full.png" "$PY" -I tools/imgdiff.py --ref "$REF/screen_zone_list_full.png" --skip-missing-ref --got out/shots/u1_mapselect/mapselect_selected.png   --max-rmse 4
run_scenario u1_charcreate
skippable "imgdiff flow_start.png" "$PY" -I tools/imgdiff.py --ref "$REF/flow_start.png" --skip-missing-ref --got out/shots/u1_charcreate/charcreate_empty.png   --mask tests/masks/charcreate_empty.json --max-rmse 5
run_scenario u1_msgbox
skippable "imgdiff step4_fresh.png" "$PY" -I tools/imgdiff.py --ref "$REF/step4_fresh.png" --skip-missing-ref --got out/shots/u1_msgbox/msgbox.png   --mask tests/masks/msgbox_dialog_only.json --max-rmse 6
run_scenario u1_exit_prompt
"$PY" -I tools/check_log.py out/profiles/u1_exit_prompt/Log.txt "UI message 0x2089901 (2, 0x0, 0)"   "UI message 0x2089901 (1, 0x0, 0)"
# L3: bait collection and cooking are checked by ctest -L world above (world.cooking_*: the
# acceptance session on the real Sanctuary map, refusals, persistence, the cooking gauge).

# W4: fishing in the real app: seat 51 refused (level gate), sit, ready, cast, bite, strike,
# catch (keep-net + exp line), a lost fight, rise. (Determinism of the rules: ctest
# world.fishing_golden; the 10,000-cast simulation: world.fishing_sim.)
run_scenario w4_fishing
"$PY" -I tools/check_log.py --in-order out/profiles/w4_fishing/Log.txt "[world] map 0: 53 fishing seats" \
  "Begin StateMainGame OK!" "[world] TakeChair 51 refused: level 1 below 100" \
  "[world] object 1001 sits on seat 0 of map 0" "[world] caught fish" "[chat] " \
  "[world] object 1001 rises from seat 0" "Scenario quit after"
# L2: quests in the real app: QuestList, accept quest 1, progress check, a refused hand-in,
# give up, accept again. (The full playthrough with W4 fishing, rewards and the restart:
# ctest world.quest_playthrough_real.)
run_scenario l2_quest
"$PY" -I tools/check_log.py --in-order out/profiles/l2_quest/Log.txt "Begin StateMainGame OK!"   "[world] quest 1 'Getting Started!' accepted" "FinishQuestReply::INVALID_FISH_COUNT"   "[world] FailQuest 1: status 1" "[world] quest 1 'Getting Started!' accepted" "Scenario quit after"

# L5: offline cash shop (free local cash), item use incl. the +20% exp of a W4 catch, lucky box,
# rename, the Kinyo unlock of the create screen, persistence - real handlers + world on the real
# tables (already in the ctest run above; repeated by name so this phase's gate is visible).
step "L5 cash shop (ctest -L world -R cash|item_use|kinyo|lucky)"
ctest --preset "$BUILD_PRESET" -L world -R "world\\.(cash|item_use|kinyo|lucky)" --output-on-failure

# R3: every shipped map at 12:00 and 22:00 from the map centre, FLCamera mode 0 (images for
# review under out/r3; also ctest render.world_*). A warning (missing texture/model) fails.
step "R3 map shots"
mkdir -p out/r3
for i in 0 1 2 3 4 5 6 7 8 9 10; do
  for t in 12:00 22:00; do
    out="out/r3/map$(printf %02d "$i")_${t/:/}.png"
    "$VIEWER" --warp --map "$i" --time "$t" --shot "$out" | tee out/r3/last.txt | grep -E "^(map|shot) "
    if grep -q "warning:" out/r3/last.txt; then echo "verify: R3 viewer warning ($out)" >&2; exit 1; fi
  done
done

# S1: BGM per screen/map and SFX by id on the null device (--no-audio, added by run_scenario),
# names from the ported FLSoundMgr tables; then the same run on the real audio device (smoke).
S1_RULES="build/win64/test_out/s1/rules_no_level_gate.json"
run_scenario s1_audio --rules "$S1_RULES"
"$PY" -I tools/check_log.py --in-order out/profiles/s1_audio/Log.txt "Sound device: null" \
  "PLAY BGM FLBG01.WAV (loop)" "Sound zone: map 6, FOREST.TXT (10 NPC sounds, 6 ambient entries)" \
  "PLAY BGM FLBG09.WAV (loop)" "PLAY SFX SFX07.WAV (sfx 6)" "PLAY SFX GAMEEFFECT02.WAV (effect 1)"
rm -rf out/profiles/s1_audio_hw
step "scenario s1_audio on the audio device"
"$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --profile-dir out/profiles/s1_audio_hw \
  --scenario tests/scenarios/s1_audio.fcs --rules "$S1_RULES"
"$PY" -I tools/check_log.py out/profiles/s1_audio_hw/Log.txt "Sound device: " "PLAY BGM FLBG09.WAV (loop)"
grep -h -e "Sound device: " -e "frames mixed" out/profiles/s1_audio_hw/Log.txt

# G2: the front screens from an empty profile to state 7 (PLAN gates: Map Select RMSE <= 4 with
# the text mask, character creation <= 5), the original log order, then the same profile again
# (character select with "Tester") and a character deletion. The pictures with a picked
# character are compared with the original client's (the rotating preview avatar masked for the
# gate; the unmasked RMSE is printed for the report).
run_scenario g2_new_profile
skippable "imgdiff screen_zone_list_full.png" "$PY" -I tools/imgdiff.py --ref "$REF/screen_zone_list_full.png" --skip-missing-ref --got out/shots/g2_new_profile/mapselect.png   --mask tests/masks/mapselect_text.json --max-rmse 4
skippable "imgdiff flow_start.png" "$PY" -I tools/imgdiff.py --ref "$REF/flow_start.png" --skip-missing-ref --got out/shots/g2_new_profile/charcreate_empty.png   --mask tests/masks/g2_charcreate.json --max-rmse 5
skippable "imgdiff delayed_mychar.png" "$PY" -I tools/imgdiff.py --ref "$REF/delayed_mychar.png" --skip-missing-ref --got out/shots/g2_new_profile/charcreate_cory.png   --mask tests/masks/g2_charcreate_preview.json --max-rmse 5
skippable "imgdiff empty_mychar_create_state.png" "$PY" -I tools/imgdiff.py --ref "$REF/empty_mychar_create_state.png" --skip-missing-ref --got out/shots/g2_new_profile/charcreate_name.png   --mask tests/masks/g2_charcreate_preview.json --max-rmse 5
echo "report only (preview avatar not masked; the rotating 3D preview differs by design, never gated):"
"$PY" -I tools/imgdiff.py --ref "$REF/delayed_mychar.png" --got out/shots/g2_new_profile/charcreate_cory.png   --mask tests/masks/g2_charcreate.json --max-rmse 255 || true
"$PY" -I tools/imgdiff.py --ref "$REF/empty_mychar_create_state.png" --got out/shots/g2_new_profile/charcreate_name.png   --mask tests/masks/g2_charcreate.json --max-rmse 255 || true
"$PY" -I tools/check_log.py --in-order out/profiles/g2_new_profile/Log.txt "Begin StateGameStart OK!"   "Connect To LogIn Server OK!" "Set BackGround Color OK!" "End StateGameStart OK!" "Begin StateServerChoice OK!"   "MapSelect.mpd Load Success" "Receive GS Key:" "End StateServerChoice OK!" "Begin StateCharChoice OK!"   "MapSelect.mpd Release" "CharSelect.mpd" "CharSelBG.mpd Load OK!!" "CharCreate.mpd Load OK!!"   "CharSelBG.mpd Release!!" "CharCreBG.mpd Load OK!!" "CharCreBG.mpd Release!!" "CharSelBG.mpd Load OK!!"   "CharSelBG.mpd Release!!" "End StateCharChoice OK!" "Begin StateMainGame OK!"
for g2 in g2_existing_profile g2_delete; do
  rm -rf "out/profiles/$g2" "out/shots/$g2"
  mkdir -p "out/profiles/$g2"
  cp out/profiles/g2_new_profile/profile.json "out/profiles/$g2/profile.json"
  step "scenario $g2"
  "$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --profile-dir "out/profiles/$g2"     --scenario "tests/scenarios/$g2.fcs" --shot-dir "out/shots/$g2"
done
"$PY" -I tools/check_log.py out/profiles/g2_delete/Log.txt "[world] character deleted: 'Tester' slot 1"
# G5UI: inventory, keep-net, shop and cash-shop panels through the W2 flow; the panel requests
# (waitmsg in the script), the log, and static regions against fc_dump composites of the .mpd.
run_scenario g5ui_panels
"$PY" -I tools/check_log.py --in-order out/profiles/g5ui_panels/Log.txt "GameInUI.mpd Load OK!" \
  "[world] ItemMove 7/0 <-> 5/11: status 1" "[world] ItemMove 2/0 <-> 7/0: status 1" \
  "[world] ItemMove 2/0 <-> 5/11: status 1" "Shop.mpd Load Success" "[world] ItemBuy 010101 x1: status 6" \
  "[world] ItemBuy 0a0003 x5: status 1" "[world] SellAllFish: 1 fish" "[world] ItemSell 2/0 uid" \
  "CashShop.mpd Load Success" "Scenario quit after"
"$PY" -I tests/scenarios/g5ui_regions.py --fc-dump "$FC_DUMP" --shots out/shots/g5ui_panels --work out/g5ui

# HUD: the in-game HUD of state 7 through the real W2 flow (clock pinned to 14:00), against the
# GameInUI.mpd composite (static regions, pixel exact) and the original client in the zone (O1
# capture, skipped when absent); a second run must give the same log.
mkdir -p out/hud
"$PY" -I -c "import json;d=json.load(open('data/world_rules.json',encoding='utf-8'));d['time'].update(mode='fixed',hour=14,minute=0);json.dump(d,open('out/hud/hud_rules.json','w',encoding='utf-8'))"
run_scenario hud_basic --rules out/hud/hud_rules.json
"$PY" -I tools/check_log.py out/profiles/hud_basic/Log.txt "GameInUI.mpd Load OK!!"   "[hud] chat line (type 0): Tester : hello" "[hud] word filter: line replaced by FILTERINGMESSAGE"   "HOTKEY.mpd Load OK!" "UI message 0x2089902 (2, 0x0, 0)" "UI message 0x2089100 (2, 0x37, 0)" "State begin 8 (Quit)"
"$FC_DUMP" mpd GameInUI --composite out/hud/gameinui_composite.png > /dev/null
# (G3: the zone is drawn under the HUD; only the composite's opaque pixels are compared)
"$PY" -I tools/mpd_opaque.py --fc-dump "$FC_DUMP" --mpd GameInUI.mpd --out out/hud/gameinui_opaque.png --work out/hud/opaque
"$PY" -I tools/imgdiff.py --ref out/hud/gameinui_composite.png --got out/shots/hud_basic/hud.png   --mask tests/masks/hud_static.json --keep-image out/hud/gameinui_opaque.png --max-rmse 0 --max-diff 0
skippable "HUD oracle check" "$PY" -I tests/scenarios/hud_oracle_check.py --got out/shots/hud_basic/hud.png   --oracle "$REF/oracle/oracle_sanctuary_enter.png"
rm -rf out/profiles/hud_basic_rerun out/shots/hud_basic_rerun
step "scenario hud_basic (rerun for determinism)"
"$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --profile-dir out/profiles/hud_basic_rerun   --scenario tests/scenarios/hud_basic.fcs --shot-dir out/shots/hud_basic_rerun --rules out/hud/hud_rules.json --no-audio
"$PY" -I tools/log_diff.py out/profiles/hud_basic/Log.txt out/profiles/hud_basic_rerun/Log.txt
# L1a: aquarium fish behaviour (10,000 seeded steps per tank) and the Aqua* handlers, listed on
# their own (they also ran in the ctest step above).
step "L1a aquarium acceptance"
"$ROOT/build/win64/bin/$CONFIG/fc_tests_aqua_unit.exe"
"$ROOT/build/win64/bin/$CONFIG/fc_tests_aqua_protocol.exe"
"$ROOT/build/win64/bin/$CONFIG/fc_tests_aqua_assets.exe" > out/l1a_aqua_assets.txt 2>&1 || { cat out/l1a_aqua_assets.txt; exit 1; }
tail -n 2 out/l1a_aqua_assets.txt

# GCORE: headless fishing logic (also in ctest: unit.strike_detector, unit.aim, the FSM walks,
# assets.fishing_tables_match_exe, unit.fight_sim). Re-run the fight simulation verbosely and
# check its per-species CSV exists.
step "GCORE fight simulation"
"$ROOT/build/win64/bin/$CONFIG/fc_tests_fishing_assets.exe" "unit.fight_sim" --success --reporter compact \
  | grep -E "fight_sim:|passed|failed" | tail -3
test -s build/win64/test_out/fishing/fight_sim.csv
# FIX4: the fight length and the strike window at 60 / 155 / 240 fps (docs/server_rules.md §8).
step "FIX4 fight balance across frame rates"
"$ROOT/build/win64/bin/$CONFIG/fc_tests_fishing_assets.exe" "unit.fight_fps,unit.strike_window_fps" \
  | grep -E "^fight_fps|^strike_window|passed|failed"
test -s build/win64/test_out/fishing/fight_fps.csv
# L1b: the aquarium's server rules (catch -> aquarium -> exhibit -> feed -> time -> shop ->
# rankings -> restart), then the real app entering state 5 from character select.
step "L1b aquarium world acceptance"
"$ROOT/build/win64/bin/$CONFIG/fc_tests_aquarium_world.exe" > out/l1b_aquarium_world.txt 2>&1 || { cat out/l1b_aquarium_world.txt; exit 1; }
grep -e "^aquarium_session:" -e "All tests passed" out/l1b_aquarium_world.txt
rm -rf out/profiles/l1b_aquarium out/shots/l1b_aquarium
mkdir -p out/profiles/l1b_aquarium
cp out/profiles/g2_new_profile/profile.json out/profiles/l1b_aquarium/profile.json
step "scenario l1b_aquarium"
"$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --profile-dir out/profiles/l1b_aquarium   --scenario tests/scenarios/l1b_aquarium.fcs --shot-dir out/shots/l1b_aquarium --no-audio
"$PY" -I tools/check_log.py --in-order out/profiles/l1b_aquarium/Log.txt "Character Selected OK!"   "State begin 5 (Aquarium)" "[world] AquaSelect 257 ('Tester', tank 0e0009): 0 fish" "Scenario quit after"
# L1c: the aquarium screens in our client on the world of the original-client oracle run
# (Q1: with no offline cash, as that run's world had none - its captures show "0 Cash"; since
# A-Q1-03 every UpdateGoldNotify carries the account's cash)
# l1b_run2 (tests/scenarios/l1c_aquarium_profile.json), aquarium ageing frozen so the fish look
# the same on any day; the screenshots against the ORIGINAL client's captures (RE/oracle,
# skipped when absent).
mkdir -p out/l1c
"$PY" -I -c "import json;d=json.load(open('data/world_rules.json',encoding='utf-8'));a=d['aquarium'];a['fish'].update(food_per_day=0.0,hunger_loss_per_day=0.0);a['water'].update(per_day=0.0);d['cash_shop']['start_balance']=0;json.dump(d,open('out/l1c/rules_frozen.json','w',encoding='utf-8'))"
for s in l1c_aquarium l1c_aquarium_more; do
  rm -rf "out/profiles/$s" "out/shots/$s"
  mkdir -p "out/profiles/$s"
  cp tests/scenarios/l1c_aquarium_profile.json "out/profiles/$s/profile.json"
  step "scenario $s"
  "$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --profile-dir "out/profiles/$s"     --scenario "tests/scenarios/$s.fcs" --shot-dir "out/shots/$s" --rules out/l1c/rules_frozen.json --no-audio
done
"$PY" -I tools/check_log.py --in-order out/profiles/l1c_aquarium/Log.txt "State begin 5 (Aquarium)"   "AquaSelect.mpd Load OK!!" "ItemMoveReq (10, 1) <- (3, 0)" "UI message 0x2089000 (2, 0x4D, 0)"   "AquaShop.mpd Load OK!!" "LoadAquarium AQ_ST01.AQU: 50 objects, 2 fish"   "[world] AquaFeed 513: 2/0/0 -> 2 fish fed, 10 ping" "State begin 4 (CharChoice)" "Scenario quit after"
"$PY" -I tools/check_log.py --in-order out/profiles/l1c_aquarium_more/Log.txt   "[world] AquaSelect 514 ('Reef', tank 0e000a): 0 fish" "[world] AquaUpgrade 514: status 1 -> tank 0e000b, 6000 ping"   "LoadAquarium AQ_A01_02.AQU" "[world] AquaReplaceWater 514: status 1" "Go GoAquaExhibit OK!!"   "[world] AquaView 257 '': status 1" "Scenario quit after"
if [[ -d "$REF/oracle/runs/l1b_run2" ]]; then
  L1C=out/shots/l1c_aquarium
  "$PY" -I tools/imgdiff.py --ref "$REF/oracle/runs/l1b_run2/01_aquarium.png" --got $L1C/aquarium_main.png --max-rmse 0.05
  "$PY" -I tools/imgdiff.py --ref "$REF/oracle/oracle_aquarium_exhibit.png" --got $L1C/exhibit.png --max-rmse 5.5
  "$PY" -I tools/imgdiff.py --ref "$REF/oracle/oracle_aquarium_shop.png" --got $L1C/shop.png --max-rmse 0.05
  "$PY" -I tools/imgdiff.py --ref "$REF/oracle/oracle_aquarium_tank.png" --got $L1C/tank.png --max-rmse 6.5
  "$PY" -I tools/imgdiff.py --ref "$REF/oracle/oracle_aquarium_feeding_panel.png" --got $L1C/feed.png --max-rmse 7
else
  echo "verify: L1c oracle captures not found under $REF/oracle (skipped)"
fi

# L6: NPC fishers in the real app (scenarios run with --no-bots unless they pass --bots).
run_scenario l6_bots --bots
"$PY" -I tools/check_log.py --in-order out/profiles/l6_bots/Log.txt "[bots] map 0: 5 bot(s), 53 chairs, prewarm 90 s" \
  "[presence] player 1001 'Watcher' enters map 0" "[bots] bot 50003 'Bobber'" "[bots] bot 50003 sits on seat" \
  "Scenario quit after"

# L4: a tournament against bots on the Tournament map (6 s per tournament minute): the hosted room
# announced, list, review, join, ready, the bot master starts, the result with prizes.
mkdir -p out/l4
"$PY" -I -c "import json;d=json.load(open('data/world_rules.json',encoding='utf-8'));d['tournament']['seconds_per_minute']=6.0;json.dump(d,open('out/l4/rules_short_tournament.json','w',encoding='utf-8'))"
run_scenario l4_tournament --rules out/l4/rules_short_tournament.json
"$PY" -I tools/check_log.py --in-order out/profiles/l4_tournament/Log.txt "[tmt] room 1 'Let's get fishin'!' created on map 10 by 'Marlin'"   "[tmt] 'Champ' joins room 1 (4 members)" "[tmt] room 1 starts: mode 1, 30 s, 4 participants, pot 400"   "[tmt] room 1 result: 4." "[tmt] 'Champ' finishes" "Scenario quit after"
# L4c: the tournament windows with real inputs (the hosted room with a catch, our own room through
# the create panel; the password box), every window vs the ORIGINAL client's captures.
run_scenario l4c_tournament_ui --rules tests/data/l4c_rules.json --reel mouse
"$PY" -I tools/check_log.py --in-order out/profiles/l4c_tournament_ui/Log.txt "UI message 0x2082401 (2, 0x0, 0)"   "[tmt] 'Champ' joins room 1 (4 members)" "[chat] The tournament has started." "[world] caught fish"   "[chat] The tournament has ended." "UI message 0x2089000 (2, 0x2E, 0)" "UI message 0x2089000 (2, 0x30, 0)"   "UI message 0x2089000 (2, 0x31, 0)" "[chat] Ruffe was kicked from the room by the room master." "Scenario quit after"
skippable "L4c windows vs the original" "$PY" -I tests/scenarios/l4c_oracle_check.py --fc-dump "$FC_DUMP" --shots out/shots/l4c_tournament_ui --ref-dir "$REF"   --work out/l4c_oracle --max-rmse 0.1 --max-diff 1
run_scenario l4c_tournament_password --rules tests/data/l4c_private_rules.json --reel mouse
"$PY" -I tools/check_log.py --in-order out/profiles/l4c_tournament_password/Log.txt "UI message 0x2082410 (2, 0x0, 0)"   "UI message 0x2082411 (2, 0x0, 0)" "UI message 0x2089100 (2, 0x7A, 0)" "[chat] A tournament is already in progress."   "Scenario quit after"

# G3: enter the zone, click the ground and walk (MoveReq / MoveCompleteReq), sit on a chair
# (TakeChairReq/Reply, FishingReadyReq: fishing FSM 2), stand up (RiseChairReq/Notify) on Pangaea
# at 12:00 and The Sanctuary at 22:00; no error lines; the world view against the ORIGINAL client
# (RE/oracle, skipped when absent); a second Pangaea run must give the same log.
mkdir -p out/g3
for h in 12 22; do
  "$PY" -I -c "import json,sys;d=json.load(open('data/world_rules.json',encoding='utf-8'));d['time'].update(mode='fixed',hour=int(sys.argv[1]),minute=0);json.dump(d,open('out/g3/rules_'+sys.argv[1]+'h.json','w',encoding='utf-8'))" "$h"
done
run_scenario g3_walk_sit --rules out/g3/rules_12h.json
run_scenario g3_walk_sit_sanctuary --rules out/g3/rules_22h.json
"$PY" -I tools/check_log.py --in-order out/profiles/g3_walk_sit/Log.txt "MainGame: map 4 (pangaia.flm)"   "Begin StateMainGame OK!" "[world] object 1001 sits on seat 0 of map 4" "[world] object 1001 rises from seat 0"
skippable "G3 Pangaea oracle check" "$PY" -I tests/scenarios/g3_oracle_check.py --shots out/shots/g3_walk_sit --log out/profiles/g3_walk_sit/Log.txt   --mask tests/masks/g3_world_only.json --work out/g3 --oracle-dir "$REF/oracle"   --pair zone_enter.png=oracle_pangaea_enter.png:20 --pair seated.png=oracle_pangaea_seated.png:20
skippable "G3 Sanctuary oracle check" "$PY" -I tests/scenarios/g3_oracle_check.py --shots out/shots/g3_walk_sit_sanctuary   --log out/profiles/g3_walk_sit_sanctuary/Log.txt --mask tests/masks/g3_world_only.json --work out/g3   --oracle-dir "$REF/oracle" --pair zone_enter.png=oracle_sanctuary_night.png:20   --pair seated.png=oracle_sanctuary_seated_night.png:20 --pair risen.png=oracle_sanctuary_risen_night.png:20
rm -rf out/profiles/g3_walk_sit_rerun out/shots/g3_walk_sit_rerun
step "scenario g3_walk_sit (rerun for determinism)"
"$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --profile-dir out/profiles/g3_walk_sit_rerun   --scenario tests/scenarios/g3_walk_sit.fcs --shot-dir out/shots/g3_walk_sit_rerun --rules out/g3/rules_12h.json --no-audio
"$PY" -I tools/log_diff.py out/profiles/g3_walk_sit/Log.txt out/profiles/g3_walk_sit_rerun/Log.txt

# LUI: the quest / cooking / cash windows through the real UI and the world (docs/lui.md): the
# quest NPC, list, offer, accept, progress, give up, hand-in; bait collection, the temporary
# inventory, cooking with its gauge; the Kinyo unlock, the cash shop, item use, lucky box, rename.
# Static regions of the shots against the source .mpd files.
"$PY" -I tests/scenarios/lui_rules.py data/world_rules.json out/lui
run_scenario lui_quest --rules out/lui/lui_quest.json
run_scenario lui_cook --rules out/lui/lui_cook.json
run_scenario lui_cash --rules out/lui/lui_cash.json
run_scenario lui_oracle --rules out/lui/lui_quest.json
"$PY" -I tools/check_log.py --in-order out/profiles/lui_quest/Log.txt "Quest.mpd Load OK!!" "MainGame: quest NPC talk -> 1"   "[world] quest 1 'Getting Started!' accepted" "[world] FailQuest 1: status 1" "Scenario quit after"
"$PY" -I tools/check_log.py --in-order out/profiles/lui_cook/Log.txt "MainGame: CollectBaitStartReq at"   "[world] bait collection after 12.75 s: result 1" "[lui] Start cooking: keep-net slot 0" "[lui] cooking gauge reached"   "[world] cooking after" "Scenario quit after"
"$PY" -I tools/check_log.py --in-order out/profiles/lui_cash/Log.txt "[world] CashItemBuyGameClient 140001 avatar 3 'Kinyo1': 1/1"   "[lui] cash buy 0x110014 column 0" "[lui] use bag-4 slot 1: item 0x110017, use kind 8" "Scenario quit after"
"$PY" -I tests/scenarios/lui_regions.py --fc-dump "$FC_DUMP" --shots-root out/shots --work out/lui_regions
# LUI: the windows against the ORIGINAL client's captures of the same steps (RE/oracle/runs/lui2;
# exit 77 = the captures are not there).
skippable "LUI oracle check" "$PY" -I tests/scenarios/lui_oracle_check.py --shots out/shots/lui_oracle --oracle-dir "$REF/oracle" --work out/lui_oracle
# L6c: the NPC fishers drawn in our client (models, walk/sit, fishing clips, rod line, name tags,
# the FishUp notice) on the O1 run's bot rules at 12:00; the bots shot against the ORIGINAL client
# (RE/oracle/oracle_bots.png, skipped when absent). The FSM itself: ctest -R "l6c" above.
mkdir -p out/l6c
"$PY" -I -c "import json;d=json.load(open('out/g3/rules_12h.json',encoding='utf-8'));d['bots'].update(prewarm_s=30,arrival_interval_s=12,keep_free_near_spawn=0,seat_choice=1,leave_chance=0.0,fishup_min_factor=0.7);json.dump(d,open('out/l6c/rules_l6c.json','w',encoding='utf-8'))"
run_scenario l6c_bots --bots --rules out/l6c/rules_l6c.json
"$PY" -I tools/check_log.py --in-order out/profiles/l6c_bots/Log.txt "[bots] bot 50000 'Minnow' (avatar 3, level 9) arrives on map 0"   "[bots] bot 50001 'OldSalt' (avatar 3, level 6) arrives on map 0" "Screenshot: bots.png" "[notice] " "Scenario quit after"
skippable "L6c bots oracle check" "$PY" -I tests/scenarios/g3_oracle_check.py --shots out/shots/l6c_bots --log out/profiles/l6c_bots/Log.txt   --mask tests/masks/l6c_bots.json --work out/l6c --oracle-dir "$REF/oracle" --pair bots.png=oracle_bots.png:24

# G4a: seated -> aim -> cast -> cork floating -> bite -> Space in the cork window -> StrikeFishReply
# -> S6, on Pangaea seat 0 at 12:00 with the bite at 12 s; the views and the message sequence
# against the ORIGINAL client (O1 run 5 frames2.log / frames.log; skipped when absent).
mkdir -p out/g4a
"$PY" -I -c "import json;d=json.load(open('out/g3/rules_12h.json',encoding='utf-8'));d['fishing']['bite_delay_s']=[12.0,12.0];json.dump(d,open('out/g4a/rules_12h.json','w',encoding='utf-8'))"
run_scenario g4a_cast_bite --rules out/g4a/rules_12h.json
run_scenario g4a_cast_left --rules out/g4a/rules_12h.json
"$PY" -I tools/check_log.py --in-order out/profiles/g4a_cast_bite/Log.txt "[world] object 1001 sits on seat 0 of map 4"   "Cork Ani: Cork_" "Scenario quit after"
for chk in "g4a_cast_bite frames2.log FightingStartTrade --world-body-ok StrikeFishReply" "g4a_cast_left frames.log FightingMotionTrade"; do
  set -- $chk
  skippable "G4a message sequence $1" "$PY" -I tests/scenarios/g4a_msg_check.py --ours "out/profiles/$1/frames.log" --oracle "$2" --end "$3" \
    --oracle-dir "$REF/oracle/runs/run5" "${@:4}"
done
skippable "G4a oracle check" "$PY" -I tests/scenarios/g3_oracle_check.py --shots out/shots/g4a_cast_bite --log out/profiles/g4a_cast_bite/Log.txt   --mask tests/masks/g4a_world_only.json --work out/g4a --oracle-dir "$REF/oracle"   --pair seated.png=oracle_pangaea_seated.png:20 --pair bite.png=oracle_pangaea_bite.png:20   --pair cork_floating.png=oracle_pangaea_cast.png:25
skippable "G4a cast-left oracle check" "$PY" -I tests/scenarios/g3_oracle_check.py --shots out/shots/g4a_cast_left --log out/profiles/g4a_cast_left/Log.txt   --mask tests/masks/g4a_world_only.json --work out/g4a --oracle-dir "$REF/oracle"   --pair cork_floating.png=oracle_pangaea_cast.png:20

# G4b (joined with G4a): a catch and a lost fight on Pangaea seat 0 from the seat through the REAL
# cast, cork mini window, bite and strike (G4a's rules copy) into the fight HUD, panels, effects,
# finish and result; the fight HUD, result and cork window vs the ORIGINAL client's captures and the
# message order vs O1 run 5 (docs/fight.md). Plus the debug entry into S6 as an extra run.
# FIX4 (A-FIX4-01): the G4b scenarios test the HUD, finish and result, not the fight length:
# short test fights (turns_per_factor 20) and GCORE's line HP 400.
mkdir -p out/g4b
for src in g3 g4a; do
  "$PY" -I -c "import json,sys;d=json.load(open(sys.argv[1],encoding='utf-8'));d['fishing']['fight'].update(turns_per_factor=20.0,hp_floor=400);json.dump(d,open(sys.argv[2],'w',encoding='utf-8'))" "out/$src/rules_12h.json" "out/g4b/rules_${src}_12h.json"
done
run_scenario g4b_catch --rules out/g4b/rules_g4a_12h.json
"$PY" -I tools/check_log.py --in-order out/profiles/g4b_catch/Log.txt "[net] C->S ThrowCorkReq"   "MainGame: minimap closed (0x4BF790)" "UI message 0x2082130 (2, 0x0, 0)" "[net] C->S StrikeFishTrade"   "UI message 0x2082130 (1, 0x0, 0)" "MainGame: effect 10 (0x404170)"   "[chat] Perch 28.63cm is added to net. You earned 25 experience points" "Scenario quit after"
skippable "G4b catch oracle check" "$PY" -I tests/scenarios/g4b_oracle_check.py --shots out/shots/g4b_catch --log out/profiles/g4b_catch/Log.txt   --oracle-dir "$REF/oracle" --work out/g4b --pair fight_hud.png=oracle_pangaea_fight.png:hud:20   --pair fight_reeling.png=oracle_pangaea_fight_reeling.png:hud:25 --pair result.png=oracle_pangaea_result.png:world:32   --pair cork_window.png=oracle_pangaea_cast.png:corkwin:50 --seq catch
run_scenario g4b_lose --rules out/g4b/rules_g4a_12h.json
"$PY" -I tools/check_log.py --in-order out/profiles/g4b_lose/Log.txt "[net] C->S ThrowCorkReq" "[net] C->S StrikeFishTrade"   "MainGame: effect 13 (0x404170)" "[world] fight lost (fish 4): the fish got away, status 0" "Scenario quit after"
skippable "G4b lose oracle check" "$PY" -I tests/scenarios/g4b_oracle_check.py --shots out/shots/g4b_lose --log out/profiles/g4b_lose/Log.txt   --oracle-dir "$REF/oracle" --work out/g4b --pair fight_start.png=oracle_pangaea_fight.png:hud:20 --seq lose
run_scenario g4b_debug_fight --rules out/g4b/rules_g3_12h.json
"$PY" -I tools/check_log.py out/profiles/g4b_debug_fight/Log.txt "MainGame: debug hook (front fish core hook): StrikeFishTrade 1"   "[chat] Perch 28.63cm is added to net. You earned 25 experience points"

# X1: every effect of the zone by its debug trigger (shots under out/shots/x1_effects) and through
# the real network events (WeatherNotify snow at entry, LevelUpNotify after a catch); the picture
# checks and the comparisons with the ORIGINAL client (x1_effects_check.py; docs/effects.md).
mkdir -p out/x1
"$PY" -I -c "import json;d=json.load(open('out/g4a/rules_12h.json',encoding='utf-8'));d['progression']['exp_curve']['base']=1.0;d['weather'].update(kind=3,value=1);json.dump(d,open('out/x1/rules_events.json','w',encoding='utf-8'))"
run_scenario x1_effects --rules out/g4a/rules_12h.json
run_scenario x1_effects_events --rules out/x1/rules_events.json
"$PY" -I tests/scenarios/x1_effects_check.py --shots out/shots/x1_effects --log out/profiles/x1_effects/Log.txt   --events-shots out/shots/x1_effects_events --events-log out/profiles/x1_effects_events/Log.txt   --mask tests/masks/g3_world_only.json --work out/x1 --oracle-dir "$REF/oracle" || { echo "verify: X1 effects check failed"; exit 1; }
# Q1: the full playthrough from an EMPTY profile with real inputs only (intro -> Map Select ->
# create -> select -> walk -> sit -> 3 catches reeled with mouse circles -> stand -> shop: sell all,
# buy bait -> equip -> a level-up catch -> Alt+F4 / MENU -> GAME EXIT -> exit 0). Screenshots for
# review in out/shots/q1 (29); the log order, no error lines, sale == stored values.
rm -rf out/profiles/q1 out/shots/q1
step "scenario q1_full_loop"
"$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --no-audio --profile-dir out/profiles/q1 \
  --scenario tests/scenarios/q1_full_loop.fcs --shot-dir out/shots/q1 --rules tests/data/q1_rules.json --reel mouse
"$PY" -I tools/check_log.py --in-order out/profiles/q1/Log.txt "Begin StateServerChoice OK!" \
  "[world] character created: 'Angler' slot 1 id 1" "Begin StateMainGame OK!" "[world] object 1001 sits on seat 1 of map 0" \
  "[world] caught fish" "[world] caught fish" "[world] caught fish" "[net] C->S RiseChairReq" \
  "[world] SellAllFish: 3 fish, +1679 ping" "[world] ItemBuy 0a0004 x10: status 1" "[world] ItemMove 2/0 <-> 5/10: status 1" \
  "[world] level up: 2" "UI message 0x2089100 (2, 0x37, 0)" "State begin 8 (Quit)"
"$PY" -I tests/scenarios/q1_check.py --shots out/shots/q1 --log out/profiles/q1/Log.txt --min-shots 20
# FIX3: the catch display, bots ON and the keyboard reel: EQUIP / NET by real clicks in S2, S3, S6,
# S8 and after standing up, the WIN effect, the fish in the raised hand (the rod hidden), the Fish
# viewer's entry, the fish card and manual; the viewer vs the ORIGINAL client's capture of the same
# catch, here and on G4b's catch (fix3_oracle_check.py; docs/fishing.md "FIX3").
rm -rf out/profiles/fix3_catch_display out/shots/fix3_catch_display
step "scenario fix3_catch_display"
"$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --bots --no-audio --profile-dir out/profiles/fix3_catch_display   --scenario tests/scenarios/fix3_catch_display.fcs --shot-dir out/shots/fix3_catch_display --rules out/g4a/rules_12h.json
"$PY" -I tools/check_log.py --in-order out/profiles/fix3_catch_display/Log.txt "MainGame: effect 12 (0x404170)"   "MainGame: rod model hidden" "FLFish lifted (0x437A50): Models\\Fishes\\F000700_H.i3d fish 4 group 2 scale 0.286 clip 002" "Fish viewer: entry 0 (fish 4, keep-net slot 0)"   "FLFish: model released (0x437270), state 0" "MainGame: rod model shown" "Scenario quit after"
skippable "FIX3 Fish viewer vs the original" "$PY" -I tests/scenarios/fix3_oracle_check.py --oracle-dir "$REF/oracle"   --shot out/shots/fix3_catch_display/catch_pose.png --shot out/shots/g4b_catch/result.png
# FIX2: the system menus with real clicks (FlCMapSystemMenu in states 2 and 4, CheckOut back to Map
# Select, the select screen's Back, the in-game MENU's CHARACTER-SELECT / AQUARIUM / MAP-SELECT, the
# aquarium menu, GAME EXIT -> state 8), then the sweep's in-game panels (help / guides close, the
# repair NPC's window -> RepaireItemReq).
run_scenario front_sysmenu
"$PY" -I tools/check_log.py --in-order out/profiles/front_sysmenu/Log.txt "UI message 0x2089901 (2, 0x0, 0)"   "[world] CheckOut from map server slot 0: status 1" "Begin StateServerChoice OK!" "State begin 5 (Aquarium)"   "State begin 4 (CharChoice)" "State begin 7 (MainGame)" "State begin 4 (CharChoice)" "State begin 5 (Aquarium)"   "[world] CheckOut from map server slot 0: status 1" "UI message 0x2089100 (2, 0x37, 0)" "State begin 8 (Quit)"
rm -rf out/profiles/fix2_hud_popups; mkdir -p out/profiles/fix2_hud_popups
cp tests/scenarios/fix2_repair_profile.json out/profiles/fix2_hud_popups/profile.json
"$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --no-audio --profile-dir out/profiles/fix2_hud_popups   --scenario tests/scenarios/fix2_hud_popups.fcs --shot-dir out/shots/fix2_hud_popups --rules out/lui/fix2_repair.json
"$PY" -I tools/check_log.py --in-order out/profiles/fix2_hud_popups/Log.txt "FishingOn_Help.mpd Release"   "LEVEL_GRADE_INFO.mpd Release" "[world] RepairItem 080101 5/8: status 1, 0 ping, durability 50"   "UI message 0x2089000 (2, 0xD9, 0)" "[world] RepairItem 080101 5/8: status 2" "Scenario quit after"
# L9: the in-game OPTION page with real inputs and options.json: run 1 (empty profile) switches to
# mouse reeling on the page (no --reel), sets the volumes / High textures and lands a fish with
# circles; run 2 (same profile) finds every choice again; run 3 overrides with --reel keyboard. The
# page over Map Select vs the ORIGINAL client's captures; the window icon (hidden run).
rm -rf out/profiles/l9 out/shots/l9 out/profiles/l9m out/shots/l9m
step "scenario l9_options (3 runs on one profile)"
L9ARGS=(--warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --no-audio --profile-dir out/profiles/l9 --shot-dir out/shots/l9)
"$EXE" "${L9ARGS[@]}" --rules tests/data/q1_rules.json --scenario tests/scenarios/l9_options.fcs
"$PY" -I tests/scenarios/l9_check.py --shots out/shots/l9 --log out/profiles/l9/Log.txt --options out/profiles/l9/options.json   --min-shots 7 --expect bUsePoll=1 --expect MapOption=1 --expect StreamVolum=-2500 --expect EffectVolum=-10000
"$EXE" "${L9ARGS[@]}" --rules tests/data/q1_rules.json --scenario tests/scenarios/l9_options_persist.fcs
"$PY" -I tools/check_log.py out/profiles/l9/Log.txt "Options: options.json (bUsePoll 1, MapOption 1)"   "Sound volumes: stream -2500, effect -10000 (options.json)"
"$EXE" "${L9ARGS[@]}" --reel keyboard --scenario tests/scenarios/l9_options_override.fcs
mkdir -p out/profiles/l9m && cp tests/data/l9_oracle_options.json out/profiles/l9m/options.json
"$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --no-audio --profile-dir out/profiles/l9m   --shot-dir out/shots/l9m --scenario tests/scenarios/l9_options_mapselect.fcs
for p in sound video; do
  skippable "L9 options page ($p) vs the original" "$PY" -I tools/imgdiff.py --ref "$REF/oracle/oracle_options_$p.png" --skip-missing-ref \
    --got "out/shots/l9m/options_$p.png" --mask tests/masks/l9_options_mapselect.json --max-rmse 0.05 --max-diff 1
done
"$PY" -I tests/scenarios/l9_icon_check.py --exe "$EXE" --profile-dir out/profiles/l9_icon --png out/shots/l9_icon/icon.png

# L11: the character info window and the fish album with real inputs (the oracle run's profile),
# each window against the ORIGINAL client's capture (tests/scenarios/l11_oracle_check.py).
rm -rf out/profiles/l11 out/shots/l11; mkdir -p out/profiles/l11
cp tests/scenarios/l11_album_profile.json out/profiles/l11/profile.json
step "scenario l11_charinfo_album"
"$EXE" --warp --hidden --fixed-dt 0.0166667 --seed 1 --no-bots --no-audio --profile-dir out/profiles/l11   --shot-dir out/shots/l11 --rules tests/data/l11_rules.json --reel mouse --scenario tests/scenarios/l11_charinfo_album.fcs
"$PY" -I tools/check_log.py out/profiles/l11/Log.txt "UI message 0x2082111 (2, 0x0, 0)" "UI message 0x2082137 (2, 0x0, 0)"   "UI message 0x2082126 (2, 0x0, 0)" "Scenario quit after"
skippable "L11 windows vs the original" "$PY" -I tests/scenarios/l11_oracle_check.py --shots out/shots/l11 --oracle-dir "$REF/oracle" --work out/l11_oracle

step "verify: ALL PASSED"
