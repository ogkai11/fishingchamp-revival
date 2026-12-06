# Tests. Every test carries one CTest label so phases can run a slice:
#   unit      pure logic, no files outside the repo
#   assets    reads the REAL original install (fails, never skips, when it is missing)
#   render    D3D11 on WARP (deterministic, no GPU needed)
#   protocol  message codec (W1+)          world     world service rules (W2+)
#   scenario  runs FishingChamp.exe with a .fcs script and checks its outputs
#   tools     Python helper tools (imgdiff)
include(Catch)

set(FC_TEST_OUT "${CMAKE_BINARY_DIR}/test_out")

function(fc_add_catch_tests target label)
  add_executable(${target} ${ARGN})
  target_link_libraries(${target} PRIVATE Catch2::Catch2WithMain)
  target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
  fc_target_defaults(${target})
  catch_discover_tests(${target}
    DISCOVERY_MODE PRE_TEST
    PROPERTIES LABELS ${label})
endfunction()

fc_add_catch_tests(fc_tests_unit unit
  unit/test_msvc_rand.cpp
  unit/test_text.cpp
  unit/test_config.cpp
  unit/test_log.cpp
  unit/test_scenario.cpp
  unit/test_options.cpp
  unit/test_state_machine.cpp
  unit/test_dik_map.cpp
  unit/test_input.cpp
  unit/test_front_procs.cpp)
target_link_libraries(fc_tests_unit PRIVATE fl_main)

fc_add_catch_tests(fc_tests_assets assets
  assets/test_game_dir.cpp)
target_link_libraries(fc_tests_assets PRIVATE fc_core)

# A1: IGD archives, VFS, TGA/BMP. Unit tests on hand-built files; asset tests on the real
# install; parity scripts against SH/tools/igd.py and Pillow.
fc_add_catch_tests(fc_tests_assets_unit unit
  unit/test_igd.cpp
  unit/test_image.cpp)
target_link_libraries(fc_tests_assets_unit PRIVATE fc_assets)

fc_add_catch_tests(fc_tests_assets_igd assets
  assets/test_igd_real.cpp)
target_link_libraries(fc_tests_assets_igd PRIVATE fc_assets fc_core)

add_test(NAME assets.igd_parity
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/assets/igd_parity.py"
    --fc-dump "$<TARGET_FILE:fc_dump>")
add_test(NAME assets.image_parity
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/assets/image_parity.py"
    --fc-dump "$<TARGET_FILE:fc_dump>")
set_tests_properties(assets.igd_parity assets.image_parity PROPERTIES LABELS assets)
set_tests_properties(assets.igd_parity PROPERTIES SKIP_RETURN_CODE 77)  # no reference parser

# A2: FOB and TXT tables (fl_data) on the real install; parity with SH/tools/fob.py and the
# decoded FISH table (tests/assets/fob_parity.py).
fc_add_catch_tests(fc_tests_fl_data_real assets
  assets/test_fl_data_real.cpp
  assets/test_fl_data_text_real.cpp)
target_link_libraries(fc_tests_fl_data_real PRIVATE fl_data fc_assets fc_core)

fc_add_catch_tests(fc_tests_fl_data_unit unit
  unit/test_fl_data.cpp)
target_link_libraries(fc_tests_fl_data_unit PRIVATE fl_data fc_assets)

add_test(NAME assets.fob_parity
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/assets/fob_parity.py"
    --fc-dump "$<TARGET_FILE:fc_dump>")
set_tests_properties(assets.fob_parity PROPERTIES LABELS assets SKIP_RETURN_CODE 77)

# A3: I3D models. Unit tests on hand-built files + the ported math; asset tests on every real
# model; parity script against SH/tools/i3d.py and i3d_bulk.py.
fc_add_catch_tests(fc_tests_i3d_unit unit
  unit/test_i3d.cpp)
target_link_libraries(fc_tests_i3d_unit PRIVATE fc_assets)

fc_add_catch_tests(fc_tests_assets_i3d assets
  assets/test_i3d_real.cpp)
target_link_libraries(fc_tests_assets_i3d PRIVATE fc_assets fc_core)

add_test(NAME assets.i3d_parity
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/assets/i3d_parity.py"
    --fc-dump "$<TARGET_FILE:fc_dump>")
set_tests_properties(assets.i3d_parity PROPERTIES LABELS assets SKIP_RETURN_CODE 77)

# A5: MPD screen files. Decoder facts on the real install; byte/pixel parity with the reference
# decoder SH/tools/mpd_full.py; the CPU composite of MapSelect against the original client's
# screenshot (reference images: FC_REF_DIR, default the first folder above the repo - at most 3
# levels, so lane worktrees find it - that holds oracle/, else the folder above the repo, where the
# reference checks skip; never copied into the repo).
set(FC_REF_DIR "$ENV{FC_REF_DIR}" CACHE PATH "Folder with the original client's screenshots")
if(NOT FC_REF_DIR)
  get_filename_component(_fc_ref_default "${PROJECT_SOURCE_DIR}/.." ABSOLUTE)
  set(_fc_ref_up "${PROJECT_SOURCE_DIR}")
  foreach(_fc_level 1 2 3)
    get_filename_component(_fc_ref_up "${_fc_ref_up}/.." ABSOLUTE)
    if(IS_DIRECTORY "${_fc_ref_up}/oracle")
      set(_fc_ref_default "${_fc_ref_up}")
      break()
    endif()
  endforeach()
  set(FC_REF_DIR "${_fc_ref_default}" CACHE PATH "Folder with the original client's screenshots" FORCE)
endif()
fc_add_catch_tests(fc_tests_assets_mpd assets
  assets/test_mpd_real.cpp)
target_link_libraries(fc_tests_assets_mpd PRIVATE fc_assets fc_core)

# G5UI: the inventory / shop panels on the real GameInUI.mpd, Shop.mpd and common.mpd (logic, no
# device) with a fake item state: the requests they send.
fc_add_catch_tests(fc_tests_g5ui_panels assets
  assets/test_g5ui_panels_real.cpp)
target_link_libraries(fc_tests_g5ui_panels PRIVATE fl_2dui fl_data fc_assets fc_core)
add_test(NAME assets.mpd_parity
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/assets/mpd_parity.py"
    --fc-dump "$<TARGET_FILE:fc_dump>")
add_test(NAME assets.mpd_composite_mapselect
  COMMAND fc_dump mpd MapSelect.mpd --composite "${FC_TEST_OUT}/a5/mapselect.png")
add_test(NAME assets.mpd_composite_mapselect.imgdiff
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/imgdiff.py"
    --ref "${FC_REF_DIR}/screen_zone_list_full.png" --skip-missing-ref --got "${FC_TEST_OUT}/a5/mapselect.png"
    --mask "${PROJECT_SOURCE_DIR}/tests/masks/mapselect_dynamic.json" --max-rmse 0 --max-diff 0)
set_tests_properties(assets.mpd_parity assets.mpd_composite_mapselect assets.mpd_composite_mapselect.imgdiff
  PROPERTIES LABELS assets)
# Skipped (77) without the reference decoder / the original client's screenshot.
set_tests_properties(assets.mpd_parity assets.mpd_composite_mapselect.imgdiff PROPERTIES SKIP_RETURN_CODE 77)
set_tests_properties(assets.mpd_composite_mapselect PROPERTIES FIXTURES_SETUP fx_a5_composite)
set_tests_properties(assets.mpd_composite_mapselect.imgdiff PROPERTIES FIXTURES_REQUIRED fx_a5_composite)

fc_add_catch_tests(fc_tests_render render
  render/test_warp_clear.cpp
  render/test_blit.cpp
  render/test_ffp.cpp
  render/test_overlay.cpp)
target_link_libraries(fc_tests_render PRIVATE fc_render)
target_compile_definitions(fc_tests_render PRIVATE
  FC_TEST_OUT_DIR="${FC_TEST_OUT}" FC_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

# R2: models, skinning, animation and avatar assembly on WARP with the real models.
fc_add_catch_tests(fc_tests_render_models render
  render/test_models.cpp)
target_link_libraries(fc_tests_render_models PRIVATE fl_objects fc_render fc_assets fc_core)
target_compile_definitions(fc_tests_render_models PRIVATE
  FC_TEST_OUT_DIR="${FC_TEST_OUT}" FC_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
# R2: the viewer's offscreen screenshots (PLAN R2 acceptance commands).
add_test(NAME render.viewer_avatar
  COMMAND fc_viewer --warp --avatar 1 --clip 0 --shot "${FC_TEST_OUT}/render/r2_viewer_c01.png")
add_test(NAME render.viewer_fish
  COMMAND fc_viewer --warp --model Fishes/F000100_H.i3d --shot "${FC_TEST_OUT}/render/r2_viewer_fish.png")
set_tests_properties(render.viewer_avatar render.viewer_fish PROPERTIES LABELS render)

# R3: the world scene (terrain, water, sky, objects, sun/clock, FLCamera). Unit tests for the
# camera/sun math; WARP acceptance on the 11 real maps; the PLAN R3 viewer commands.
fc_add_catch_tests(fc_tests_world_unit unit
  unit/test_world_math.cpp)
target_link_libraries(fc_tests_world_unit PRIVATE fl_objects)
fc_add_catch_tests(fc_tests_render_world render
  render/test_world.cpp)
target_link_libraries(fc_tests_render_world PRIVATE fl_main fl_objects fc_render fc_assets fc_core)
target_compile_definitions(fc_tests_render_world PRIVATE
  FC_TEST_OUT_DIR="${FC_TEST_OUT}" FC_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
add_test(NAME render.viewer_map_forest_noon
  COMMAND fc_viewer --warp --map Forest.flm --time 12:00 --shot "${FC_TEST_OUT}/render/r3_forest_noon.png")
add_test(NAME render.viewer_map_forest_night
  COMMAND fc_viewer --warp --map Forest.flm --time 22:00 --shot "${FC_TEST_OUT}/render/r3_forest_night.png")
set_tests_properties(render.viewer_map_forest_noon render.viewer_map_forest_night PROPERTIES
  LABELS render FAIL_REGULAR_EXPRESSION "missing texture;missing model;warning:")

# ---------------------------------------------------------------- protocol (W1)
fc_add_catch_tests(fc_tests_protocol protocol
  protocol/layout_interp.cpp protocol/layout_interp.h
  protocol/test_codec_roundtrip.cpp
  protocol/test_known_layouts.cpp
  protocol/test_dispatch.cpp
  protocol/test_send_limiter.cpp)
target_link_libraries(fc_tests_protocol PRIVATE fl_network)

# L1a: the Aqua* handlers on replies in the original byte layouts, the request layouts, and the
# status/feed -> scene -> fish behaviour chain.
fc_add_catch_tests(fc_tests_aqua_protocol protocol
  protocol/test_aqua_handlers.cpp)
target_link_libraries(fc_tests_aqua_protocol PRIVATE fl_main fl_network fl_objects fl_data)

# The generator validates its inputs (catalog + overrides + senders).
add_test(NAME protocol.generator_check
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/gen_messages.py" --check)
# Snapshot drift against report 03's messages.json: a warning (skipped, exit 77), not a failure.
add_test(NAME protocol.catalog_drift
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/protocol/catalog_drift.py")
set_tests_properties(protocol.generator_check protocol.catalog_drift
  PROPERTIES LABELS protocol SKIP_RETURN_CODE 77)

# ---------------------------------------------------------------- tool self-tests
add_test(NAME tools.imgdiff_selftest
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/imgdiff.py" --self-test)
set_tests_properties(tools.imgdiff_selftest PROPERTIES LABELS tools)

# ---------------------------------------------------------------- scenarios
# fc_add_scenario(<name> [SCRIPT <fcs name>] [EXPECT_EXIT <code>] [EXE_ARGS <args...>]
#                 [IMGDIFF <imgdiff args...>] [LOG_CONTAINS <text>...])
# Runs tests/scenarios/<SCRIPT or name>.fcs on WARP (hidden window, private profile folder),
# then checks a screenshot with imgdiff (run inside the shot folder) and that the log
# contains each text. EXPECT_EXIT (default 0) is the exit code the run must end with.
function(fc_add_scenario name)
  cmake_parse_arguments(ARG "" "SCRIPT;EXPECT_EXIT;SEED_PROFILE_FROM;SEED_PROFILE_FILE;SEED_OPTIONS_FILE;RUN_TIMEOUT" "EXE_ARGS;IMGDIFF;LOG_CONTAINS" ${ARGN})
  if(NOT DEFINED ARG_EXPECT_EXIT)
    set(ARG_EXPECT_EXIT 0)
  endif()
  if(NOT ARG_SCRIPT)
    set(ARG_SCRIPT ${name})
  endif()
  # L6: scenarios run without NPC fishers unless they pass --bots (the last switch wins).
  string(JOIN "|" exe_args --no-bots ${ARG_EXE_ARGS})
  set(profile "${FC_TEST_OUT}/profiles/${name}")
  set(shots "${FC_TEST_OUT}/shots/${name}")
  set(seed "")
  if(ARG_SEED_PROFILE_FROM)  # start from the profile.json another scenario wrote (W2)
    set(seed "${FC_TEST_OUT}/profiles/${ARG_SEED_PROFILE_FROM}/profile.json")
  endif()
  if(ARG_SEED_PROFILE_FILE)  # L1c: a profile.json kept in the repo (tests/scenarios)
    set(seed "${ARG_SEED_PROFILE_FILE}")
  endif()
  # Cleanup of old outputs + the run, in one cmake -P script (exit code = the exe's).
  add_test(NAME scenario.${name}
    COMMAND "${CMAKE_COMMAND}"
      -D "EXE=$<TARGET_FILE:FishingChamp>"
      -D "SCENARIO=${PROJECT_SOURCE_DIR}/tests/scenarios/${ARG_SCRIPT}.fcs"
      -D "EXTRA_ARGS=${exe_args}"
      -D "PROFILE=${profile}"
      -D "SHOTS=${shots}"
      -D "EXPECT_EXIT=${ARG_EXPECT_EXIT}"
      -D "SEED_PROFILE=${seed}"
      -D "SEED_OPTIONS=${ARG_SEED_OPTIONS_FILE}"
      -D "RUN_TIMEOUT=${ARG_RUN_TIMEOUT}"
      -P "${PROJECT_SOURCE_DIR}/tests/scenarios/run_scenario.cmake")
  set_tests_properties(scenario.${name} PROPERTIES
    LABELS scenario FIXTURES_SETUP fx_${name} WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
  if(ARG_SEED_PROFILE_FROM)
    set_tests_properties(scenario.${name} PROPERTIES FIXTURES_REQUIRED fx_${ARG_SEED_PROFILE_FROM})
  endif()
  if(ARG_IMGDIFF)
    add_test(NAME scenario.${name}.imgdiff
      COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/imgdiff.py" ${ARG_IMGDIFF})
    set_tests_properties(scenario.${name}.imgdiff PROPERTIES
      LABELS scenario FIXTURES_REQUIRED fx_${name} WORKING_DIRECTORY "${shots}" SKIP_RETURN_CODE 77)
  endif()
  if(ARG_LOG_CONTAINS)
    add_test(NAME scenario.${name}.log
      COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/check_log.py"
        "${profile}/Log.txt" ${ARG_LOG_CONTAINS})
    set_tests_properties(scenario.${name}.log PROPERTIES
      LABELS scenario FIXTURES_REQUIRED fx_${name})
  endif()
endfunction()

# (G2: the real front screens draw the intro and Map Select; the skeleton checks run with
# --no-ui, which keeps the W2 headless procs and a black frame.)
fc_add_scenario(p0_window
  EXE_ARGS --no-ui
  IMGDIFF --got p0_clear.png --ref-solid "#000000" --size 1024x768 --max-rmse 0 --max-diff 0
  LOG_CONTAINS "Application Start!" "Screenshot:" "Scenario quit after 4 frames.")

# Same script with a non-black clear colour: proves the swap-chain readback really
# returns what was drawn (a black image could also mean "nothing was rendered").
fc_add_scenario(p0_window_color
  SCRIPT p0_window
  EXE_ARGS --clear-color "#3366CC" --no-ui
  IMGDIFF --got p0_clear.png --ref-solid "#3366CC" --size 1024x768 --max-rmse 0 --max-diff 0)

# A4a + A4b: FLM / ITF / ITC loaders and the LoadMap port. Unit tests on hand-built files;
# acceptance on the real 11 maps; parity against SH/tools/flm_full.py.
fc_add_catch_tests(fc_tests_flm_unit unit
  unit/test_flm.cpp)
target_link_libraries(fc_tests_flm_unit PRIVATE fc_assets)

fc_add_catch_tests(fc_tests_assets_flm assets
  assets/test_flm_real.cpp)
target_link_libraries(fc_tests_assets_flm PRIVATE fl_main fc_assets fc_core)

add_test(NAME assets.flm_parity
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/assets/flm_parity.py"
    --fc-dump "$<TARGET_FILE:fc_dump>")
set_tests_properties(assets.flm_parity PROPERTIES LABELS assets SKIP_RETURN_CODE 77)

# ---------------------------------------------------------------- G1: states, input, runner
# 1 -> 2 -> 4 -> 7 -> 8 through the debug `state` command; state 8 quits the app (exit 0).
fc_add_scenario(g1_states
  EXE_ARGS --no-ui
  IMGDIFF --got g1_state2.png --ref-solid "#000000" --size 1024x768 --max-rmse 0 --max-diff 0
  LOG_CONTAINS "Game Application Create!" "Begin StateGameStart OK!" "End StateGameStart OK!"
    "Begin StateServerChoice OK!" "End StateServerChoice OK!" "Begin StateCharChoice OK!"
    "End StateCharChoice OK!" "Begin StateMainGame OK!" "End StateMainGame OK!"
    "State begin 8 (Quit)" "Quit message after")
# The original log lines appear in the original order (R02 §2.3).
add_test(NAME scenario.g1_states.order
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/check_log.py" --in-order
    "${FC_TEST_OUT}/profiles/g1_states/Log.txt"
    "Application Start!" "Game Application Create!" "Initialize Game Application OK!"
    "Begin StateGameStart OK!" "End StateGameStart OK!" "Begin StateServerChoice OK!"
    "End StateServerChoice OK!" "Begin StateCharChoice OK!" "End StateCharChoice OK!"
    "Begin StateMainGame OK!" "End StateMainGame OK!" "State begin 8 (Quit)"
    "Scenario line 18: expect state 8 (after quit)" "Logging Finished.")
set_tests_properties(scenario.g1_states.order PROPERTIES LABELS scenario FIXTURES_REQUIRED fx_g1_states)

# Every input command end to end: Alt+F4 exit prompts in states 1, 5 and 7 (UI messages
# 0x2089901/3/2), PrintScreen in state 2 (ScreenShot000.png), mouse, circle, flick, type.
set(_g1_input_log
  "UI message 0x2089901 (2, 0x0, 0)" "UI message 0x2089903 (2, 0x0, 0)"
  "UI message 0x2089902 (2, 0x0, 0)" "Screenshot: ScreenShot000.png" "Scenario quit after")
fc_add_scenario(g1_input
  EXE_ARGS --no-ui
  IMGDIFF --got ScreenShot000.png --ref-solid "#000000" --size 1024x768 --max-rmse 0 --max-diff 0
  LOG_CONTAINS ${_g1_input_log})

# A failed expect ends the run with exit code 2 and says why.
fc_add_scenario(g1_expect_fail EXPECT_EXIT 2
  LOG_CONTAINS "Scenario FAILED: line 3: 'expect state 4': expect failed: active state is 1, expected 4")

# Determinism: the same scenario twice with --fixed-dt gives the same Log.txt once the
# wall-clock header/footer times are normalised (tools/log_diff.py).
fc_add_scenario(g1_determinism_a SCRIPT g1_input EXE_ARGS --no-ui)
fc_add_scenario(g1_determinism_b SCRIPT g1_input EXE_ARGS --no-ui)
add_test(NAME scenario.g1_determinism.compare
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/log_diff.py"
    "${FC_TEST_OUT}/profiles/g1_determinism_a/Log.txt" "${FC_TEST_OUT}/profiles/g1_determinism_b/Log.txt")
set_tests_properties(scenario.g1_determinism.compare PROPERTIES
  LABELS scenario FIXTURES_REQUIRED "fx_g1_determinism_a;fx_g1_determinism_b")
add_test(NAME tools.log_diff_selftest
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/log_diff.py" --self-test)
set_tests_properties(tools.log_diff_selftest PROPERTIES LABELS tools)

# R1: --debug-ui overlay on top of the frame; outside the overlay window the frame stays black.
fc_add_scenario(r1_debug_ui
  EXE_ARGS --debug-ui --no-ui
  IMGDIFF --got r1_debug_ui.png --ref-solid "#000000" --size 1024x768 --max-rmse 0 --max-diff 0
          --mask "${PROJECT_SOURCE_DIR}/tests/masks/r1_debug_ui.json"
  LOG_CONTAINS "Debug overlay: on" "Screenshot:")
# ---------------------------------------------------------------- world (W2)
# Session flow between the ported client handlers and the world service, save file, bytes.
fc_add_catch_tests(fc_tests_world world
  world/headless_client.h
  world/test_session.cpp)
target_link_libraries(fc_tests_world PRIVATE fc_world fl_network)
target_compile_definitions(fc_tests_world PRIVATE FC_SOURCE_DIR="${PROJECT_SOURCE_DIR}")  # Q1: tests/data

# L1a: aquarium fish behaviour (headless port of FLAquaFish / FLAquaFishMng / FLAquaForm).
fc_add_catch_tests(fc_tests_aqua_unit unit
  unit/test_aqua_fish.cpp)
target_link_libraries(fc_tests_aqua_unit PRIVATE fl_objects)

# L1c: the aquarium screens' status logic (FLAquaControl on a fake game) and the room on WARP.
fc_add_catch_tests(fc_tests_aqua_ui unit
  unit/test_aqua_ui.cpp)
target_link_libraries(fc_tests_aqua_ui PRIVATE fl_2dui)
fc_add_catch_tests(fc_tests_aqua_render render
  render/test_aqua_room.cpp)
target_link_libraries(fc_tests_aqua_render PRIVATE fl_main fl_objects fc_render fc_assets fc_core)
target_compile_definitions(fc_tests_aqua_render PRIVATE
  FC_TEST_OUT_DIR="${FC_TEST_OUT}" FC_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

# L1a: aquarium fish behaviour on the real AQU tanks and aquarium fish models.
fc_add_catch_tests(fc_tests_aqua_assets assets
  assets/test_aqua_real.cpp)
target_link_libraries(fc_tests_aqua_assets PRIVATE fl_main fl_objects fl_data fc_assets fc_core)
# W3: inventory, equipment, shop, selling, durability on the REAL tables (needs the install;
# label world because these are the W3 acceptance checks).
fc_add_catch_tests(fc_tests_world_items world
  world/headless_client.h
  world/test_items.cpp)
target_link_libraries(fc_tests_world_items PRIVATE fc_world fl_network fl_data fc_assets fc_core)

# O1: fc_worldd's TCP framing adapter (loopback sockets, ports 47100+ and an ephemeral login port).
fc_add_catch_tests(fc_tests_worldd world
  world/test_worldd_tcp.cpp)
target_link_libraries(fc_tests_worldd PRIVATE fc_worldd_lib)

# The world rules' spawn points against the real maps (label assets: needs the install).
fc_add_catch_tests(fc_tests_world_assets assets
  world/test_spawn_real.cpp)
target_link_libraries(fc_tests_world_assets PRIVATE fc_world fl_main fc_assets fc_core)

# L5: offline cash shop, item use (+20% exp through W4's catch), lucky box, renames, the Kinyo
# unlock and persistence on the REAL tables and maps (needs the install; label world).
fc_add_catch_tests(fc_tests_cash_shop world
  world/fishing_test_support.h world/headless_client.h
  world/test_cash_shop.cpp)
target_link_libraries(fc_tests_cash_shop PRIVATE fc_world fl_network fl_data fc_assets fc_core)

# ---------------------------------------------------------------- world (W4)
# Fishing rules without the install: progression, the exp formula, fight table, pools, service.
fc_add_catch_tests(fc_tests_fishing world
  world/fishing_test_support.h
  world/test_fishing.cpp)
target_link_libraries(fc_tests_fishing PRIVATE fc_world fl_network)
# W4 acceptance against the REAL tables and maps: labels world AND assets (fails without the
# install): 10,000 seeded casts per map, golden hash, one catch's message sequence, lost fight.
add_executable(fc_tests_fishing_real
  world/fishing_test_support.h world/headless_client.h
  world/test_fishing_real.cpp)
target_link_libraries(fc_tests_fishing_real PRIVATE Catch2::Catch2WithMain fc_world fl_network fc_assets fc_core)
target_include_directories(fc_tests_fishing_real PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
fc_target_defaults(fc_tests_fishing_real)
catch_discover_tests(fc_tests_fishing_real
  DISCOVERY_MODE PRE_TEST
  ADD_TAGS_AS_LABELS  # the tags [world][assets] become the labels world and assets
  PROPERTIES TIMEOUT 600)
# L1b: the aquarium's server rules between the real client handlers and the world service,
# against the real ITEM/FISH/AQUASHOP tables (labels world AND assets, docs/aquarium_rules.md).
add_executable(fc_tests_aquarium_world
  world/fishing_test_support.h world/headless_client.h
  world/test_aquarium.cpp)
target_link_libraries(fc_tests_aquarium_world PRIVATE Catch2::Catch2WithMain fc_world fl_network fc_assets fc_core)
target_include_directories(fc_tests_aquarium_world PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
fc_target_defaults(fc_tests_aquarium_world)
catch_discover_tests(fc_tests_aquarium_world
  DISCOVERY_MODE PRE_TEST
  ADD_TAGS_AS_LABELS
  PROPERTIES TIMEOUT 600)

# L6: other players and NPC fishers. Handlers, presence encoder and rules (label world), then the
# acceptance on the REAL maps and tables (labels world + assets): bots seen by the client in the
# original message order, seat yielding, the player's broadcasts, determinism.
fc_add_catch_tests(fc_tests_presence world
  world/presence_test_support.h
  world/test_presence.cpp)
target_link_libraries(fc_tests_presence PRIVATE fc_world fl_network)
add_executable(fc_tests_presence_real
  world/fishing_test_support.h world/headless_client.h world/presence_test_support.h
  world/test_presence_real.cpp)
target_link_libraries(fc_tests_presence_real PRIVATE Catch2::Catch2WithMain fc_world fl_network fc_assets fc_core)
target_include_directories(fc_tests_presence_real PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
fc_target_defaults(fc_tests_presence_real)
catch_discover_tests(fc_tests_presence_real
  DISCOVERY_MODE PRE_TEST
  ADD_TAGS_AS_LABELS
  PROPERTIES TIMEOUT 600)

# ---------------------------------------------------------------- world (L2)
# Quests: rules and statuses (synthetic quest over the real tables), the client handlers, and the
# acceptance playthrough (accept quest 1 from QUESTDATA, satisfy it by W4 fishing, hand in,
# rewards, restart). Labels world (and assets where the install is read).
add_executable(fc_tests_quests
  world/fishing_test_support.h world/headless_client.h
  world/test_quests.cpp world/test_quests_real.cpp)
target_link_libraries(fc_tests_quests PRIVATE Catch2::Catch2WithMain fc_world fl_network fl_data fc_assets fc_core)
target_include_directories(fc_tests_quests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
fc_target_defaults(fc_tests_quests)
catch_discover_tests(fc_tests_quests
  DISCOVERY_MODE PRE_TEST
  ADD_TAGS_AS_LABELS
  PROPERTIES TIMEOUT 600)

# ---------------------------------------------------------------- world (L4)
# Tournaments against bots: the ported client logic, and the acceptance on the real Tournament
# map (announce, list, join, ready, start, catches -> rankings, finish, prizes, restart).
add_executable(fc_tests_tournament
  world/fishing_test_support.h world/headless_client.h
  world/test_tournament_real.cpp)
target_link_libraries(fc_tests_tournament PRIVATE Catch2::Catch2WithMain fc_world fl_network fl_data fc_assets fc_core)
target_include_directories(fc_tests_tournament PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
fc_target_defaults(fc_tests_tournament)
catch_discover_tests(fc_tests_tournament
  DISCOVERY_MODE PRE_TEST
  ADD_TAGS_AS_LABELS
  PROPERTIES TIMEOUT 600)

# L4 in the real app: `front tmt ...` on the Tournament map with a rules copy where a tournament
# minute lasts 6 s.
file(READ "${PROJECT_SOURCE_DIR}/data/world_rules.json" _l4_rules)
string(REPLACE "\"seconds_per_minute\": 60.0" "\"seconds_per_minute\": 6.0" _l4_rules "${_l4_rules}")
if(NOT _l4_rules MATCHES "\"seconds_per_minute\": 6.0")
  message(FATAL_ERROR "tests: data/world_rules.json changed shape; update the L4 rules patch")
endif()
file(WRITE "${FC_TEST_OUT}/l4/rules_short_tournament.json" "${_l4_rules}")
fc_add_scenario(l4_tournament RUN_TIMEOUT 300  # X1: WARP renders the shadow pass too; slow under ctest -j
  EXE_ARGS --rules "${FC_TEST_OUT}/l4/rules_short_tournament.json"
  LOG_CONTAINS "[tmt] room 1 'Let's get fishin'!' created on map 10 by 'Marlin'" "[tmt] 'Champ' joins room 1 (4 members)"
    "[tmt] room 1 starts: mode 1, 30 s, 4 participants, pot 400" "[tmt] room 1 result: 4." "[tmt] 'Champ' finishes"
    "Scenario quit after")
# L4c: the tournament windows with real inputs (docs/tournament_rules.md §7): the hosted room
# from the room list to the result with a catch, then our own room through the create panel; the
# password box and the refusals around a private hosted room. Rules: a tournament minute = 18 s.
fc_add_catch_tests(fc_tests_l4c_assets assets
  assets/test_l4c_tournament_ui_real.cpp)
target_link_libraries(fc_tests_l4c_assets PRIVATE fl_2dui fl_data fc_assets fc_core)
fc_add_scenario(l4c_tournament_ui RUN_TIMEOUT 1700  # ~150 s alone; slow under a loaded ctest -j
  EXE_ARGS --rules "${PROJECT_SOURCE_DIR}/tests/data/l4c_rules.json" --reel mouse
  LOG_CONTAINS "UI message 0x2082401 (2, 0x0, 0)" "[tmt] 'Champ' joins room 1 (4 members)"
    "[chat] The tournament has started." "[world] caught fish" "[chat] The tournament has ended."
    "UI message 0x2089000 (2, 0x2E, 0)" "UI message 0x2089000 (2, 0x30, 0)"
    "[chat] At least 2 users are needed to start a tournament." "UI message 0x2089000 (2, 0x31, 0)"
    "[chat] Ruffe was kicked from the room by the room master." "Scenario quit after")
# Every window against the original client's captures (RE/oracle/oracle_tournament_*.png).
add_test(NAME scenario.l4c_tournament_ui.oracle
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/l4c_oracle_check.py"
    --fc-dump "$<TARGET_FILE:fc_dump>" --shots "${FC_TEST_OUT}/shots/l4c_tournament_ui"
    --ref-dir "${FC_REF_DIR}" --work "${FC_TEST_OUT}/l4c_oracle" --max-rmse 0.1 --max-diff 1)
set_tests_properties(scenario.l4c_tournament_ui.oracle PROPERTIES LABELS scenario FIXTURES_REQUIRED fx_l4c_tournament_ui
  SKIP_RETURN_CODE 77)
fc_add_scenario(l4c_tournament_password RUN_TIMEOUT 600
  EXE_ARGS --rules "${PROJECT_SOURCE_DIR}/tests/data/l4c_private_rules.json" --reel mouse
  LOG_CONTAINS "UI message 0x2082410 (2, 0x0, 0)" "UI message 0x2082411 (2, 0x0, 0)"
    "UI message 0x2089100 (2, 0x7A, 0)" "[chat] A tournament is already in progress." "Scenario quit after")
set_tests_properties(scenario.l4c_tournament_ui scenario.l4c_tournament_password PROPERTIES TIMEOUT 1800)

# ---------------------------------------------------------------- world (L3)
# Bait collection and cooking: rules, the cooking gauge port, services, client handlers.
fc_add_catch_tests(fc_tests_cooking world
  world/test_cooking.cpp)
target_link_libraries(fc_tests_cooking PRIVATE fc_world fl_network)
# L3 acceptance on the REAL maps, models and tables (labels world AND assets).
add_executable(fc_tests_cooking_real
  world/fishing_test_support.h world/headless_client.h
  world/test_cooking_real.cpp)
target_link_libraries(fc_tests_cooking_real PRIVATE Catch2::Catch2WithMain fc_world fl_network fc_assets fc_core)
target_include_directories(fc_tests_cooking_real PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
fc_target_defaults(fc_tests_cooking_real)
catch_discover_tests(fc_tests_cooking_real
  DISCOVERY_MODE PRE_TEST
  ADD_TAGS_AS_LABELS
  PROPERTIES TIMEOUT 600)
# L6: the real app with NPC fishers in The Sanctuary: AddPC on entry, bots walking, sitting,
# casting and landing fish; the ported FLOtherAvatar handlers report no error line.
fc_add_scenario(l6_bots RUN_TIMEOUT 400  # G4b: the long fight runs share the machine under ctest -j
  EXE_ARGS --bots
  LOG_CONTAINS "[bots] map 0: 5 bot(s), 53 chairs, prewarm 90 s" "[presence] player 1001 'Watcher' enters map 0"
    "[bots] bot 50000 caught fish" "[bots] bot 50003 'Bobber'" "[bots] bot 50003 sits on seat"
    "Scenario quit after")

# W2: states 1 -> 2 -> 4 -> 7 through the real message flow (headless front end), then the
# same profile again: the character is listed, preselected and enters the world.
fc_add_scenario(w2_session
  LOG_CONTAINS "Connect To LogIn Server OK!" "Receive GS Key: 20070601" "Zone List Reply Success!"
    "[world] character created: 'Tester' slot 1 id 1" "SELECT_PC_SUCCESS Select : 0 ChaIndex : 1 ZoneID: 0"
    "Character Selected OK!" "Begin StateMainGame OK!" "Scenario quit after")
# W3: the starter kit through the real app and tables (world state probes).
fc_add_scenario(w3_items
  LOG_CONTAINS "[world] starter kit for 'Tester': 4 item(s)" "Begin StateMainGame OK!" "Scenario quit after")
fc_add_scenario(w2_existing_profile
  SEED_PROFILE_FROM w2_session
  LOG_CONTAINS "[world] profile loaded: 1 character(s)" "Begin StateMainGame OK!")


# ---------------------------------------------------------------- U1: UI toolkit on the MPD screens
# ---------------------------------------------------------------- S1: audio and sound manager
fc_add_catch_tests(fc_tests_audio_unit unit
  unit/test_audio_mixer.cpp)
target_link_libraries(fc_tests_audio_unit PRIVATE fc_audio)

fc_add_catch_tests(fc_tests_audio_real assets
  assets/test_audio_real.cpp)
target_link_libraries(fc_tests_audio_real PRIVATE fl_main fc_audio fc_assets fc_core)

# s1_audio.fcs goes to the Bamboo Forest (Level 100 + on the tile art): the rules with the level
# gate off are generated from data/world_rules.json at configure time.
configure_file("${PROJECT_SOURCE_DIR}/data/world_rules.json" "${FC_TEST_OUT}/s1/world_rules_src.json" COPYONLY)
file(READ "${FC_TEST_OUT}/s1/world_rules_src.json" _s1_rules)
string(REPLACE "\"enforce_map_min_level\": true" "\"enforce_map_min_level\": false" _s1_rules "${_s1_rules}")
file(WRITE "${FC_TEST_OUT}/s1/rules_no_level_gate.json" "${_s1_rules}")
fc_add_scenario(s1_audio
  EXE_ARGS --no-audio --rules "${FC_TEST_OUT}/s1/rules_no_level_gate.json"
  LOG_CONTAINS "Sound device: null" "Sound zone: map 6, FOREST.TXT (10 NPC sounds, 6 ambient entries)"
    "PLAY BGM FLBG01.WAV (loop)" "PLAY BGM FLBG09.WAV (loop)" "PLAY SFX SFX07.WAV (sfx 6)"
    "PLAY SFX GAMEEFFECT02.WAV (effect 1)")
# The same run on the default audio device (AUDIO=1: no --no-audio). Falls back to the null
# device when the machine has none, so it checks "no crash, same plays", not the device.
fc_add_scenario(s1_audio_hw SCRIPT s1_audio
  EXE_ARGS --rules "${FC_TEST_OUT}/s1/rules_no_level_gate.json" --audio
  LOG_CONTAINS "Sound device: " "PLAY BGM FLBG09.WAV (loop)" "PLAY SFX SFX07.WAV (sfx 6)")

fc_add_catch_tests(fc_tests_ui unit
  unit/test_ui_events.cpp)
target_link_libraries(fc_tests_ui PRIVATE fl_2dui)

fc_add_catch_tests(fc_tests_ui_render render
  render/test_ui_text.cpp)
target_link_libraries(fc_tests_ui_render PRIVATE fl_2dui fc_render)
target_compile_definitions(fc_tests_ui_render PRIVATE
  FC_TEST_OUT_DIR="${FC_TEST_OUT}" FC_SOURCE_DIR="${PROJECT_SOURCE_DIR}")

# Screens against the original client's screenshots (FC_REF_DIR). PLAN thresholds: Map Select
# RMSE <= 4, character creation <= 5, message box (dialog rectangle) <= 6. Achieved: <= 0.011
# with no pixel off by more than 1 (D3D vs PIL blend rounding), so the gates are tightened to
# RMSE 0.05 and max channel difference 1 (the message-box rectangle is exact: 0 / 0).
fc_add_scenario(u1_mapselect
  IMGDIFF --ref "${FC_REF_DIR}/character_select.png" --skip-missing-ref --got mapselect_hover.png
          --mask "${PROJECT_SOURCE_DIR}/tests/masks/mapselect_text.json" --max-rmse 0.05 --max-diff 1
  LOG_CONTAINS "MapSelect.mpd Load Success" "UI event 0x10000 from TheSanctuary (ControlID 1) in MapSelect.mpd")
add_test(NAME scenario.u1_mapselect.selected
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/imgdiff.py"
    --ref "${FC_REF_DIR}/screen_zone_list_full.png" --skip-missing-ref --got mapselect_selected.png --max-rmse 0.05 --max-diff 1)
set_tests_properties(scenario.u1_mapselect.selected PROPERTIES
  LABELS scenario FIXTURES_REQUIRED fx_u1_mapselect WORKING_DIRECTORY "${FC_TEST_OUT}/shots/u1_mapselect" SKIP_RETURN_CODE 77)

fc_add_scenario(u1_charcreate
  IMGDIFF --ref "${FC_REF_DIR}/flow_start.png" --skip-missing-ref --got charcreate_empty.png
          --mask "${PROJECT_SOURCE_DIR}/tests/masks/charcreate_empty.json" --max-rmse 0.05 --max-diff 1
  LOG_CONTAINS "CharCreate.mpd Load OK!" "CharCreBG.mpd Load OK!")

fc_add_scenario(u1_msgbox
  IMGDIFF --ref "${FC_REF_DIR}/step4_fresh.png" --skip-missing-ref --got msgbox.png
          --mask "${PROJECT_SOURCE_DIR}/tests/masks/msgbox_dialog_only.json" --max-rmse 0 --max-diff 0
  LOG_CONTAINS "UI message 0x2089000 (2, 0x3A, 0)"
    "UI event 0x10000 from MButton009 (ControlID 2) in common.mpd" "State begin 8 (Quit)")
add_test(NAME scenario.u1_msgbox.full_frame
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/imgdiff.py"
    --ref "${FC_REF_DIR}/step4_fresh.png" --skip-missing-ref --got msgbox.png --max-rmse 0.05 --max-diff 1)
set_tests_properties(scenario.u1_msgbox.full_frame PROPERTIES
  LABELS scenario FIXTURES_REQUIRED fx_u1_msgbox WORKING_DIRECTORY "${FC_TEST_OUT}/shots/u1_msgbox" SKIP_RETURN_CODE 77)

fc_add_scenario(u1_exit_prompt
  LOG_CONTAINS "UI message 0x2089901 (2, 0x0, 0)" "UI message 0x2089901 (1, 0x0, 0)")

# ---------------------------------------------------------------- HUD: in-game HUD (state 7)
fc_add_catch_tests(fc_tests_hud unit
  unit/test_hud_logic.cpp)
target_link_libraries(fc_tests_hud PRIVATE fl_2dui fc_assets)

fc_add_catch_tests(fc_tests_hud_assets assets
  assets/test_hud_real.cpp)
target_link_libraries(fc_tests_hud_assets PRIVATE fl_2dui fl_data fc_assets fc_core)

# The HUD scenario pins the world clock (GameTimeNotify 14:00) with a copy of the built-in rules
# whose "time" is fixed, so the clock in the screenshots is the same on every run.
file(READ "${PROJECT_SOURCE_DIR}/data/world_rules.json" _hud_rules)
string(REPLACE "\"mode\": \"local\"" "\"mode\": \"fixed\"" _hud_rules "${_hud_rules}")
string(REGEX REPLACE "(\"mode\": \"fixed\",[ \t\r\n]*\"hour\": )[0-9]+" "\\114" _hud_rules "${_hud_rules}")
if(NOT _hud_rules MATCHES "\"mode\": \"fixed\"" OR NOT _hud_rules MATCHES "\"hour\": 14")
  message(FATAL_ERROR "tests: data/world_rules.json changed shape; update the HUD rules patch")
endif()
file(WRITE "${FC_TEST_OUT}/hud/hud_rules.json" "${_hud_rules}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/data/world_rules.json")

# State 7 through the real W2 flow, the HUD over the clear colour; chat echo, word filter, hot-key
# help, exit prompt, minimap, chat size, notice tip, MENU -> GAME EXIT -> quit.
fc_add_scenario(hud_basic
  EXE_ARGS --rules "${FC_TEST_OUT}/hud/hud_rules.json"
  LOG_CONTAINS "GameInUI.mpd Load OK!!" "[world] chat (type 0) from 'Tester': hello"
    "[hud] chat line (type 0): Tester : hello" "[hud] word filter: line replaced by FILTERINGMESSAGE"
    "HOTKEY.mpd Load OK!" "HOTKEY.mpd Release" "UI message 0x2089902 (2, 0x0, 0)"
    "UI message 0x2089100 (2, 0x37, 0)" "State begin 8 (Quit)")
# The HUD against fc_dump's composite of GameInUI.mpd in the static regions (pixel exact).
add_test(NAME scenario.hud_basic.composite
  COMMAND fc_dump mpd GameInUI --composite "${FC_TEST_OUT}/hud/gameinui_composite.png")
set_tests_properties(scenario.hud_basic.composite PROPERTIES LABELS scenario FIXTURES_SETUP fx_hud_composite)
# G3: the zone is drawn under the HUD, so only the composite's fully opaque pixels are compared.
add_test(NAME scenario.hud_basic.opaque
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/mpd_opaque.py" --fc-dump "$<TARGET_FILE:fc_dump>"
    --mpd GameInUI.mpd --out "${FC_TEST_OUT}/hud/gameinui_opaque.png" --work "${FC_TEST_OUT}/hud/opaque")
set_tests_properties(scenario.hud_basic.opaque PROPERTIES LABELS scenario FIXTURES_SETUP fx_hud_opaque)
add_test(NAME scenario.hud_basic.imgdiff
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/imgdiff.py"
    --ref "${FC_TEST_OUT}/hud/gameinui_composite.png" --got hud.png
    --mask "${PROJECT_SOURCE_DIR}/tests/masks/hud_static.json"
    --keep-image "${FC_TEST_OUT}/hud/gameinui_opaque.png" --max-rmse 0 --max-diff 0)
set_tests_properties(scenario.hud_basic.imgdiff PROPERTIES LABELS scenario
  FIXTURES_REQUIRED "fx_hud_basic;fx_hud_composite;fx_hud_opaque" WORKING_DIRECTORY "${FC_TEST_OUT}/shots/hud_basic")
# ... and against the ORIGINAL client in the zone (O1's capture, when it exists: skipped otherwise).
add_test(NAME scenario.hud_basic.oracle
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/hud_oracle_check.py"
    --got hud.png --oracle "${FC_REF_DIR}/oracle/oracle_sanctuary_enter.png")
set_tests_properties(scenario.hud_basic.oracle PROPERTIES LABELS scenario SKIP_RETURN_CODE 77
  FIXTURES_REQUIRED fx_hud_basic WORKING_DIRECTORY "${FC_TEST_OUT}/shots/hud_basic")
# ---------------------------------------------------------------- G2: front screens
# From an empty profile through the real screens: intro, Map Select, character creation (Cory,
# "Tester"), character select, channel 1 -> state 7. Screens against the original client's
# screenshots (PLAN gates 4 / 5; achieved <= 0.012 with max channel difference 1, so the
# gates are tightened like U1's). The pictures with a picked character mask the rotating 3D
# preview avatar (its angle and animation frame at capture time are unknown); the unmasked RMSE
# is reported by scripts/verify.sh and docs/front_screens.md.
set(_g2_order
  "Begin StateGameStart OK!" "Connect To LogIn Server OK!" "Set BackGround Color OK!"
  "End StateGameStart OK!" "Begin StateServerChoice OK!" "MapSelect.mpd Load Success"
  "Receive GS Key:" "End StateServerChoice OK!" "Begin StateCharChoice OK!" "MapSelect.mpd Release"
  "CharSelect.mpd" "CharSelBG.mpd Load OK!!" "CharCreate.mpd Load OK!!" "CharSelBG.mpd Release!!"
  "CharCreBG.mpd Load OK!!" "CharCreBG.mpd Release!!" "CharSelBG.mpd Load OK!!"
  "CharSelBG.mpd Release!!" "End StateCharChoice OK!" "Begin StateMainGame OK!")
fc_add_scenario(g2_new_profile
  IMGDIFF --ref "${FC_REF_DIR}/screen_zone_list_full.png" --skip-missing-ref --got mapselect.png
          --mask "${PROJECT_SOURCE_DIR}/tests/masks/mapselect_text.json" --max-rmse 0.05 --max-diff 1
  LOG_CONTAINS "[world] character created: 'Tester' slot 1 id 1" "Character Selected OK!"
    "UI event 0x10000 from TheSanctuary (ControlID 1) in MapSelect.mpd" "Scenario quit after")
add_test(NAME scenario.g2_new_profile.order
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/check_log.py" --in-order
    "${FC_TEST_OUT}/profiles/g2_new_profile/Log.txt" ${_g2_order})
set(_g2_shots "${FC_TEST_OUT}/shots/g2_new_profile")
add_test(NAME scenario.g2_new_profile.charcreate_empty
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/imgdiff.py"
    --ref "${FC_REF_DIR}/flow_start.png" --skip-missing-ref --got charcreate_empty.png
    --mask "${PROJECT_SOURCE_DIR}/tests/masks/g2_charcreate.json" --max-rmse 0.05 --max-diff 1)
add_test(NAME scenario.g2_new_profile.charcreate_cory
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/imgdiff.py"
    --ref "${FC_REF_DIR}/delayed_mychar.png" --skip-missing-ref --got charcreate_cory.png
    --mask "${PROJECT_SOURCE_DIR}/tests/masks/g2_charcreate_preview.json" --max-rmse 0.05 --max-diff 1)
add_test(NAME scenario.g2_new_profile.charcreate_name
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/imgdiff.py"
    --ref "${FC_REF_DIR}/empty_mychar_create_state.png" --skip-missing-ref --got charcreate_name.png
    --mask "${PROJECT_SOURCE_DIR}/tests/masks/g2_charcreate_preview.json" --max-rmse 0.05 --max-diff 1)
set_tests_properties(scenario.g2_new_profile.order PROPERTIES LABELS scenario FIXTURES_REQUIRED fx_g2_new_profile)
set_tests_properties(scenario.g2_new_profile.charcreate_empty scenario.g2_new_profile.charcreate_cory
  scenario.g2_new_profile.charcreate_name PROPERTIES
  LABELS scenario FIXTURES_REQUIRED fx_g2_new_profile WORKING_DIRECTORY "${_g2_shots}" SKIP_RETURN_CODE 77)
# The same run twice gives the same Log.txt (dates/times normalised).
fc_add_scenario(g2_new_profile_rerun SCRIPT g2_new_profile)
add_test(NAME scenario.g2_determinism.compare
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/log_diff.py"
    "${FC_TEST_OUT}/profiles/g2_new_profile/Log.txt" "${FC_TEST_OUT}/profiles/g2_new_profile_rerun/Log.txt")
set_tests_properties(scenario.g2_determinism.compare PROPERTIES
  LABELS scenario FIXTURES_REQUIRED "fx_g2_new_profile;fx_g2_new_profile_rerun")
# The same profile again: character select with "Tester" listed and selected, enter again.
fc_add_scenario(g2_existing_profile
  SEED_PROFILE_FROM g2_new_profile
  LOG_CONTAINS "[world] profile loaded: 1 character(s)" "CharSelect.mpd" "Character Selected OK!"
    "Begin StateMainGame OK!")
# L1b: character select -> "Aquarium" -> state 5 on the world service (no zone join).
fc_add_scenario(l1b_aquarium
  SEED_PROFILE_FROM g2_new_profile
  LOG_CONTAINS "Character Selected OK!" "State begin 5 (Aquarium)"
    "[world] AquaSelect 257 ('Tester', tank 0e0009): 0 fish" "Tester, SelectAquaOK!!(AQUA_SELECT_REPLY)"
    "Scenario quit after")
# L1c: the aquarium screens (AquaSelect, exhibit, AquaShop, the tank view, feeding, back) on the
# oracle run's world (tests/scenarios/l1c_aquarium_profile.json); the screenshots are compared with
# the original client's captures by scripts/verify.sh.
fc_add_scenario(l1c_aquarium
  SEED_PROFILE_FILE "${PROJECT_SOURCE_DIR}/tests/scenarios/l1c_aquarium_profile.json"
  LOG_CONTAINS "State begin 5 (Aquarium)" "AquaSelect.mpd Load OK!!" "ItemMoveReq (10, 1) <- (3, 0)"
    "UI message 0x2089000 (2, 0x4D, 0)" "AquaShop.mpd Load OK!!" "Go AquaMain OK!!"
    "LoadAquarium AQ_ST01.AQU: 50 objects, 2 fish" "[world] AquaFeed 513: 2/0/0 ->"
    "State begin 4 (CharChoice)" "Scenario quit after")
fc_add_scenario(l1c_aquarium_more
  SEED_PROFILE_FILE "${PROJECT_SOURCE_DIR}/tests/scenarios/l1c_aquarium_profile.json"
  LOG_CONTAINS "[world] AquaSelect 514 ('Reef', tank 0e000a): 0 fish" "[world] AquaUpgrade 514: status 1 -> tank 0e000b, 6000 ping"
    "LoadAquarium AQ_A01_02.AQU" "[world] AquaReplaceWater 514: status 1" "Go GoAquaExhibit OK!!"
    "[world] AquaView 257 '': status 1" "Go AquaSelect OK!!" "Scenario quit after")
# Delete on the select screen: box text 4 -> 5 -> CharDeleteReq -> CharDeleteReply.
fc_add_scenario(g2_delete
  SEED_PROFILE_FROM g2_new_profile
  LOG_CONTAINS "UI message 0x2089100 (2, 0x4, 0)" "UI message 0x2089100 (2, 0x5, 0)"
    "[world] character deleted: 'Tester' slot 1" "UI message 0x2089000 (2, 0x9, 0)")

fc_add_catch_tests(fc_tests_front unit
  unit/test_front_screens.cpp)
target_link_libraries(fc_tests_front PRIVATE fl_2dui fl_main)
# W4: sit (seat 51 refused below level 100), ready, cast, bite, strike, catch; then a lost fight
# and the rise, in the real app (headless `front fish` actions stand in for the avatar FSM).
fc_add_scenario(w4_fishing RUN_TIMEOUT 600  # FIX4/FIX7: 20-30 s fights, the wait after the cork lands
  LOG_CONTAINS "[world] map 0: 53 fishing seats" "[world] TakeChair 51 refused: level 1 below 100"
    "[world] object 1001 sits on seat 0 of map 0" "[world] caught fish" "[chat] "
    "[world] object 1001 rises from seat 0" "Scenario quit after")
# L2: quests in the real app (headless `front quest` actions stand in for the quest NPC, the
# list and Quest.mpd's buttons): QuestList, accept, progress check, refused hand-in, give up.
fc_add_scenario(l2_quest
  LOG_CONTAINS "[world] quest 1 'Getting Started!' accepted" "FinishQuestReply::INVALID_FISH_COUNT"
    "[world] FailQuest 1: status 1" "UI sub message 0x2083501 (2, 0, 0)" "Scenario quit after")

# A6: effect formats (PTC, I2E, AQU, REF) and the headless particle update (fl_sfx_core).
# Unit tests on hand-built files + the ported math; acceptance on every real file
# (fc_dump ptc|i2e|aqu|ref scan does the same from the command line).
fc_add_catch_tests(fc_tests_effects_unit unit
  unit/test_effects.cpp)
target_link_libraries(fc_tests_effects_unit PRIVATE fl_sfx_core fc_assets)

fc_add_catch_tests(fc_tests_assets_effects assets
  assets/test_effects_real.cpp)
target_link_libraries(fc_tests_assets_effects PRIVATE fl_sfx_core fl_data fc_assets fc_core)

add_test(NAME assets.effects_parity
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/assets/effects_parity.py"
    --fc-dump "$<TARGET_FILE:fc_dump>")
set_tests_properties(assets.effects_parity PROPERTIES LABELS assets)
foreach(_kind ptc i2e aqu ref)
  add_test(NAME assets.effects_scan_${_kind} COMMAND fc_dump ${_kind} scan)
  set_tests_properties(assets.effects_scan_${_kind} PROPERTIES LABELS assets)
endforeach()
# G5UI: inventory, keep-net, tooltip, NPC shop and cash-shop frame through the W2 flow; the
# requests the panels send (ItemMoveReq / ItemBuyReq / ItemSellReq / SellAllFishReq) and static
# regions of the screenshots against fc_dump's composites / images of the source .mpd files.
fc_add_scenario(g5ui_panels
  LOG_CONTAINS "GameInUI.mpd Load OK!" "UI message 0x2082113 (2, 0x0, 0)"
    "[world] ItemMove 7/0 <-> 5/11: status 1" "[world] ItemMove 2/0 <-> 7/0: status 1"
    "[world] ItemMove 2/0 <-> 5/11: status 1" "Shop.mpd Load Success" "ShopBG.mpd Load OK!"
    "[world] ItemBuy 010101 x1: status 6" "[world] ItemBuy 0a0003 x5: status 1" "[world] SellAllFish: 1 fish"
    "[world] ItemSell 2/0 uid" "CashShop.mpd Load Success" "Scenario quit after")
add_test(NAME scenario.g5ui_panels.regions
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/g5ui_regions.py"
    --fc-dump "$<TARGET_FILE:fc_dump>" --shots "${FC_TEST_OUT}/shots/g5ui_panels" --work "${FC_TEST_OUT}/g5ui")
set_tests_properties(scenario.g5ui_panels.regions PROPERTIES LABELS scenario FIXTURES_REQUIRED fx_g5ui_panels)

# ---------------------------------------------------------------- GCORE: headless fishing logic
# unit.strike_detector, unit.aim, the FSM walks (hand-made tables, messages encoded with fl_network).
fc_add_catch_tests(fc_tests_fishing_unit unit
  unit/fishing_harness.h
  unit/test_strike_detector.cpp
  unit/test_aim.cpp
  unit/test_fishing_fsm.cpp
  unit/test_fight_turn_chance.cpp)  # FIX4: the fish-turn chance (A-FIX4-02)
target_link_libraries(fc_tests_fishing_unit PRIVATE fl_fishing fl_network)
# Tables vs the original exe, and unit.fight_sim on the real FISH/CORK/FIGHTINGDATA (needs the install).
fc_add_catch_tests(fc_tests_fishing_assets assets
  assets/test_fishing_tables_real.cpp
  assets/test_fight_sim.cpp)
target_link_libraries(fc_tests_fishing_assets PRIVATE fl_fishing fc_world fl_data fc_assets fc_core)
target_compile_definitions(fc_tests_fishing_assets PRIVATE FC_TEST_OUT_DIR="${FC_TEST_OUT}")
# G4a: the cast-frame evidence in the real clips, GCORE on the real clip ranges, the visuals' math.
fc_add_catch_tests(fc_tests_g4a_assets assets
  assets/test_g4a_fishing_real.cpp)
target_link_libraries(fc_tests_g4a_assets PRIVATE fl_objects fl_fishing fl_data fc_assets fc_core)

# ---------------------------------------------------------------- G3: enter the world
# unit: picking (screen ray, sphere list, terrain rings) and FLMyAvatar S0/S1 + the sit flow.
fc_add_catch_tests(fc_tests_g3_unit unit
  unit/test_g3_avatar.cpp)
target_link_libraries(fc_tests_g3_unit PRIVATE fl_objects fl_fishing)
# The scenarios pin the world clock like the O1 captures: 12:00 (Pangaea) and 22:00 (Sanctuary).
file(READ "${PROJECT_SOURCE_DIR}/data/world_rules.json" _g3_rules)
string(REPLACE "\"mode\": \"local\"" "\"mode\": \"fixed\"" _g3_rules "${_g3_rules}")
foreach(_g3_hour 12 22)
  string(REGEX REPLACE "(\"mode\": \"fixed\",[ \t\r\n]*\"hour\": )[0-9]+" "\\1${_g3_hour}" _g3_r "${_g3_rules}")
  if(NOT _g3_r MATCHES "\"hour\": ${_g3_hour}")
    message(FATAL_ERROR "tests: data/world_rules.json changed shape; update the G3 rules patch")
  endif()
  file(WRITE "${FC_TEST_OUT}/g3/rules_${_g3_hour}h.json" "${_g3_r}")
endforeach()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PROJECT_SOURCE_DIR}/data/world_rules.json")
# Enter Pangaea, click the ground, walk, sit on seat 0, stand up (O1 run 5's seat).
fc_add_scenario(g3_walk_sit
  EXE_ARGS --rules "${FC_TEST_OUT}/g3/rules_12h.json"
  LOG_CONTAINS "MainGame: map 4 (pangaia.flm)" "Begin StateMainGame OK!"
    "[world] object 1001 sits on seat 0 of map 4" "[world] object 1001 rises from seat 0" "Scenario quit after")
# The same on The Sanctuary at night, seat 1 (O1's night run).
fc_add_scenario(g3_walk_sit_sanctuary
  EXE_ARGS --rules "${FC_TEST_OUT}/g3/rules_22h.json"
  LOG_CONTAINS "MainGame: map 0 (PiramiZone.flm)" "[world] object 1001 sits on seat 1 of map 0"
    "[world] object 1001 rises from seat 1" "Scenario quit after")
# No error lines, and the world view against the ORIGINAL client (RE/oracle, O1; skipped when the
# captures are missing). The mask leaves the 3D world only (docs/main_game.md §5).
add_test(NAME scenario.g3_walk_sit.oracle
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/g3_oracle_check.py"
    --shots "${FC_TEST_OUT}/shots/g3_walk_sit" --log "${FC_TEST_OUT}/profiles/g3_walk_sit/Log.txt"
    --mask "${PROJECT_SOURCE_DIR}/tests/masks/g3_world_only.json" --work "${FC_TEST_OUT}/g3" --oracle-dir "${FC_REF_DIR}/oracle"
    --pair zone_enter.png=oracle_pangaea_enter.png:20 --pair seated.png=oracle_pangaea_seated.png:20)
add_test(NAME scenario.g3_walk_sit_sanctuary.oracle
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/g3_oracle_check.py"
    --shots "${FC_TEST_OUT}/shots/g3_walk_sit_sanctuary" --log "${FC_TEST_OUT}/profiles/g3_walk_sit_sanctuary/Log.txt"
    --mask "${PROJECT_SOURCE_DIR}/tests/masks/g3_world_only.json" --work "${FC_TEST_OUT}/g3" --oracle-dir "${FC_REF_DIR}/oracle"
    --pair zone_enter.png=oracle_sanctuary_night.png:20 --pair seated.png=oracle_sanctuary_seated_night.png:20
    --pair risen.png=oracle_sanctuary_risen_night.png:20)
set_tests_properties(scenario.g3_walk_sit.oracle PROPERTIES LABELS scenario FIXTURES_REQUIRED fx_g3_walk_sit SKIP_RETURN_CODE 77)
set_tests_properties(scenario.g3_walk_sit_sanctuary.oracle PROPERTIES
  LABELS scenario FIXTURES_REQUIRED fx_g3_walk_sit_sanctuary SKIP_RETURN_CODE 77)

# LUI: the quest / cooking / cash windows through the real UI and the world (docs/lui.md).
# lui_rules.py writes the rules the scenarios run with (clock 12:00; Sanctuary spawns next to the
# quest NPC / the bait spot; a Pale-Chub-only pool for the quest).
execute_process(COMMAND "${Python3_EXECUTABLE}" -I "${PROJECT_SOURCE_DIR}/tests/scenarios/lui_rules.py"
  "${PROJECT_SOURCE_DIR}/data/world_rules.json" "${FC_TEST_OUT}/lui" RESULT_VARIABLE _lui_rules_rc)
if(NOT _lui_rules_rc EQUAL 0)
  message(FATAL_ERROR "tests: lui_rules.py failed (${_lui_rules_rc})")
endif()
fc_add_scenario(lui_quest RUN_TIMEOUT 600
  EXE_ARGS --rules "${FC_TEST_OUT}/lui/lui_quest.json"
  LOG_CONTAINS "Quest.mpd Load OK!!" "MainGame: quest NPC talk -> 1" "[world] quest 1 'Getting Started!' accepted"
    "[world] FailQuest 1: status 1" "Scenario quit after")
fc_add_scenario(lui_cook RUN_TIMEOUT 800
  EXE_ARGS --rules "${FC_TEST_OUT}/lui/lui_cook.json"
  LOG_CONTAINS "MainGame: CollectBaitStartReq at" "[world] bait collection after 12.75 s: result 1"
    "[lui] Start cooking: keep-net slot 0" "[lui] cooking gauge reached" "[world] cooking after" "Scenario quit after")
fc_add_scenario(lui_cash RUN_TIMEOUT 600
  EXE_ARGS --rules "${FC_TEST_OUT}/lui/lui_cash.json"
  LOG_CONTAINS "[world] CashItemBuyGameClient 140001 avatar 3 'Kinyo1': 1/1" "[lui] cash buy 0x110014 column 0"
    "[lui] use bag-4 slot 1: item 0x110017, use kind 8" "Scenario quit after")
# The steps of the ORIGINAL client's oracle run RE/oracle/runs/lui2 (avatar 1, the quest NPC, the
# cash shop), its windows compared with those captures (skipped without RE/oracle).
fc_add_scenario(lui_oracle RUN_TIMEOUT 400
  EXE_ARGS --rules "${FC_TEST_OUT}/lui/lui_quest.json"
  LOG_CONTAINS "MainGame: quest NPC talk -> 1" "[world] quest 1 'Getting Started!' accepted" "CashShop.mpd Load Success"
    "Scenario quit after")
add_test(NAME scenario.lui_oracle.oracle
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/lui_oracle_check.py"
    --shots "${FC_TEST_OUT}/shots/lui_oracle" --oracle-dir "${FC_REF_DIR}/oracle" --work "${FC_TEST_OUT}/lui_oracle")
set_tests_properties(scenario.lui_oracle.oracle PROPERTIES
  LABELS scenario FIXTURES_REQUIRED fx_lui_oracle SKIP_RETURN_CODE 77)
set_tests_properties(scenario.lui_quest scenario.lui_cook scenario.lui_cash scenario.lui_oracle PROPERTIES TIMEOUT 900)
# Static regions of the screenshots against the source .mpd files (fc_dump, CPU only).
add_test(NAME scenario.lui.regions
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/lui_regions.py"
    --fc-dump "$<TARGET_FILE:fc_dump>" --shots-root "${FC_TEST_OUT}/shots" --work "${FC_TEST_OUT}/lui_regions")
set_tests_properties(scenario.lui.regions PROPERTIES
  LABELS scenario FIXTURES_REQUIRED "fx_lui_quest;fx_lui_cook;fx_lui_cash")
# ---------------------------------------------------------------- FIX2: system menus, the ways back
# Real clicks through FlCMapSystemMenu in states 2 and 4 OnShow enables per state, handler
# CheckOutReq -> CheckOutReply -> Map Select, the select screen's "Back", the
# in-game MENU's CHARACTER-SELECT / AQUARIUM / MAP-SELECT (ZoneExitReply), the aquarium
# menu, GAME EXIT -> state 8.
fc_add_scenario(front_sysmenu RUN_TIMEOUT 600
  LOG_CONTAINS "UI event 0x10000 from MButton010 (ControlID 6) in common.mpd" "UI message 0x0000000 (254, 0x0, 0)"
    "[world] CheckOut from map server slot 0: status 1" "UI message 0x2089100 (2, 0x37, 0)"
    "State begin 8 (Quit)" "Quit message after")
# The sweep's in-game panels: the FishingOn help and level/grade guides close, the repair NPC's
# window (FlCDurability) -> RepaireItemReq -> RepaireItemReply.
fc_add_scenario(fix2_hud_popups RUN_TIMEOUT 600
  SEED_PROFILE_FILE "${PROJECT_SOURCE_DIR}/tests/scenarios/fix2_repair_profile.json"
  EXE_ARGS --rules "${FC_TEST_OUT}/lui/fix2_repair.json"
  LOG_CONTAINS "FishingOn_Help.mpd Release" "LEVEL_GRADE_INFO.mpd Release"
    "[world] RepairItem 080101 5/8: status 1, 0 ping, durability 50" "UI message 0x2089000 (2, 0xD9, 0)"
    "[world] RepairItem 080101 5/8: status 2" "UI message 0x2089000 (2, 0xD7, 0)" "Scenario quit after")

# ---------------------------------------------------------------- L6c: other avatars in our client
# unit: FLOtherAvatar's per-frame FSM (walk / turn / sit, the fishing clips by id).
fc_add_catch_tests(fc_tests_l6c_unit unit
  unit/test_l6c_other_avatar.cpp)
target_link_libraries(fc_tests_l6c_unit PRIVATE fl_objects fl_fishing)
# The bots of the O1 run behind RE/oracle/oracle_bots.png (oracle/runs/l6_bots3/
# rules_l6_oracle_near.json): prewarm 30 s, a bot every 12 s, the nearest chair, nobody leaves;
# 12:00 like the capture. FishUpNotify from a size factor of 0.7 so the notice shows within the run.
file(READ "${FC_TEST_OUT}/g3/rules_12h.json" _l6c_r)  # the G3 12:00 rules
foreach(_kv "prewarm_s;30" "arrival_interval_s;12" "keep_free_near_spawn;0" "seat_choice;1" "leave_chance;0.0"
            "fishup_min_factor;0.7")
  list(GET _kv 0 _k)
  list(GET _kv 1 _v)
  string(JSON _l6c_r SET "${_l6c_r}" bots ${_k} ${_v})
endforeach()
file(WRITE "${FC_TEST_OUT}/l6c/rules_l6c.json" "${_l6c_r}")
fc_add_scenario(l6c_bots RUN_TIMEOUT 400
  EXE_ARGS --bots --rules "${FC_TEST_OUT}/l6c/rules_l6c.json"
  LOG_CONTAINS "[bots] bot 50000 'Minnow' (avatar 3, level 9) arrives on map 0"
    "[bots] bot 50001 'OldSalt' (avatar 3, level 6) arrives on map 0" "[notice] " "Scenario quit after")
# The bots shot against the ORIGINAL client showing the same bots (skipped without RE/oracle).
add_test(NAME scenario.l6c_bots.oracle
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/g3_oracle_check.py"
    --shots "${FC_TEST_OUT}/shots/l6c_bots" --log "${FC_TEST_OUT}/profiles/l6c_bots/Log.txt"
    --mask "${PROJECT_SOURCE_DIR}/tests/masks/l6c_bots.json" --work "${FC_TEST_OUT}/l6c" --oracle-dir "${FC_REF_DIR}/oracle"
    --pair bots.png=oracle_bots.png:24)
set_tests_properties(scenario.l6c_bots.oracle PROPERTIES
  LABELS scenario FIXTURES_REQUIRED fx_l6c_bots SKIP_RETURN_CODE 77)

# ---------------------------------------------------------------- G4a: ready, aim, cast, bite, strike
# Pangaea at 12:00 with the bite wait pinned to 12 s after the cork lands (6 s after the cast; FIX7).
file(READ "${FC_TEST_OUT}/g3/rules_12h.json" _g4a_src)
string(REPLACE "\"bite_delay_s\": [5.0, 15.0]" "\"bite_delay_s\": [12.0, 12.0]" _g4a_r "${_g4a_src}")
string(FIND "${_g4a_r}" "\"bite_delay_s\": [12.0, 12.0]" _g4a_pos)
if(_g4a_pos EQUAL -1)
  message(FATAL_ERROR "tests: data/world_rules.json changed shape; update the G4a rules patch")
endif()
file(WRITE "${FC_TEST_OUT}/g4a/rules_12h.json" "${_g4a_r}")
# The O1 run 5 frames2 cast (aim +87 px, style 2): seated, cast, cork floating, bite, Space in the
# cork window, StrikeFishReply -> S6. And the frames.log cast (aim clamped left, style 1).
fc_add_scenario(g4a_cast_bite RUN_TIMEOUT 400
  EXE_ARGS --rules "${FC_TEST_OUT}/g4a/rules_12h.json"
  LOG_CONTAINS "MainGame: map 4 (pangaia.flm)" "[world] object 1001 sits on seat 0 of map 4" "Cork Ani: Cork_"
    "Scenario quit after")
# FIX9: the beginner flag: a level-1 bite waits for the strike (the
# bite clip loops) instead of an automatic late miss; then a Space in the window hooks.
fc_add_scenario(fix9_beginner_bite RUN_TIMEOUT 400
  EXE_ARGS --rules "${FC_TEST_OUT}/g4a/rules_12h.json"
  LOG_CONTAINS "[world] object 1001 sits on seat 0 of map 4" "Cork Ani: Cork_" "Scenario quit after")
fc_add_scenario(g4a_cast_left RUN_TIMEOUT 400
  EXE_ARGS --rules "${FC_TEST_OUT}/g4a/rules_12h.json"
  LOG_CONTAINS "[world] object 1001 sits on seat 0 of map 4" "Scenario quit after")
# The views against the ORIGINAL client (world-only mask: HUD, name tag, G4b's cork mini window) and
# the message sequence against the original client's frame logs (skipped without RE/oracle).
add_test(NAME scenario.g4a_cast_bite.oracle
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/g3_oracle_check.py"
    --shots "${FC_TEST_OUT}/shots/g4a_cast_bite" --log "${FC_TEST_OUT}/profiles/g4a_cast_bite/Log.txt"
    --mask "${PROJECT_SOURCE_DIR}/tests/masks/g4a_world_only.json" --work "${FC_TEST_OUT}/g4a" --oracle-dir "${FC_REF_DIR}/oracle"
    --pair seated.png=oracle_pangaea_seated.png:20 --pair bite.png=oracle_pangaea_bite.png:20
    --pair cork_floating.png=oracle_pangaea_cast.png:25)
add_test(NAME scenario.g4a_cast_left.oracle
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/g3_oracle_check.py"
    --shots "${FC_TEST_OUT}/shots/g4a_cast_left" --log "${FC_TEST_OUT}/profiles/g4a_cast_left/Log.txt"
    --mask "${PROJECT_SOURCE_DIR}/tests/masks/g4a_world_only.json" --work "${FC_TEST_OUT}/g4a" --oracle-dir "${FC_REF_DIR}/oracle"
    --pair cork_floating.png=oracle_pangaea_cast.png:20)
add_test(NAME scenario.g4a_cast_bite.messages
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/g4a_msg_check.py"
    --ours "${FC_TEST_OUT}/profiles/g4a_cast_bite/frames.log" --oracle frames2.log
    --oracle-dir "${FC_REF_DIR}/oracle/runs/run5"
    --start TakeChairReq --end FightingStartTrade --world-body-ok StrikeFishReply)
add_test(NAME scenario.g4a_cast_left.messages
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/g4a_msg_check.py"
    --ours "${FC_TEST_OUT}/profiles/g4a_cast_left/frames.log" --oracle frames.log
    --oracle-dir "${FC_REF_DIR}/oracle/runs/run5"
    --start TakeChairReq --end FightingMotionTrade)
set_tests_properties(scenario.g4a_cast_bite scenario.g4a_cast_left PROPERTIES TIMEOUT 450)
foreach(_g4a_t g4a_cast_bite g4a_cast_left)
  set_tests_properties(scenario.${_g4a_t}.oracle scenario.${_g4a_t}.messages PROPERTIES
    LABELS scenario FIXTURES_REQUIRED fx_${_g4a_t} SKIP_RETURN_CODE 77)
endforeach()

# ---------------------------------------------------------------- X1: effects in the 3D world
# Unit: the pure formulas (shadow grey, light / lamp matrices, FLFish fight choices, rings).
fc_add_catch_tests(fc_tests_x1_unit unit
  unit/test_x1_effects.cpp)
target_link_libraries(fc_tests_x1_unit PRIVATE fl_sfx)
# Assets: every fight / cooker record, the EFFECT.FOB world/screen split, a rod's .ref.
fc_add_catch_tests(fc_tests_x1_assets assets
  assets/test_x1_effects_real.cpp)
target_link_libraries(fc_tests_x1_assets PRIVATE fl_sfx fl_data fc_assets fc_core)
# The scenarios: every effect by its debug trigger (G4a's Pangaea rules), and the real network
# events (the same rules with WeatherNotify kind 3 value 1 at entry and an exp curve of base 1).
file(READ "${FC_TEST_OUT}/g4a/rules_12h.json" _x1_src)
string(JSON _x1_r SET "${_x1_src}" progression exp_curve base 1.0)
string(JSON _x1_r SET "${_x1_r}" weather kind 3)
string(JSON _x1_r SET "${_x1_r}" weather value 1)
file(WRITE "${FC_TEST_OUT}/x1/rules_events.json" "${_x1_r}")
fc_add_scenario(x1_effects RUN_TIMEOUT 400
  EXE_ARGS --rules "${FC_TEST_OUT}/g4a/rules_12h.json"
  LOG_CONTAINS "MainGame: map 4 (pangaia.flm)" "Effect 8 on 1001" "Effect 0 on 1001" "Effect 40 on 1001"
    "fx cooker: object" "Scenario quit after")
fc_add_scenario(x1_effects_events RUN_TIMEOUT 400
  EXE_ARGS --rules "${FC_TEST_OUT}/x1/rules_events.json"
  LOG_CONTAINS "MainGame: map 4 (pangaia.flm)" "Effect 8 on 1001" "Effect 9 on 1001" "Scenario quit after")
set_tests_properties(scenario.x1_effects scenario.x1_effects_events PROPERTIES TIMEOUT 450)
add_test(NAME scenario.x1_effects.check
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/x1_effects_check.py"
    --shots "${FC_TEST_OUT}/shots/x1_effects" --log "${FC_TEST_OUT}/profiles/x1_effects/Log.txt"
    --events-shots "${FC_TEST_OUT}/shots/x1_effects_events" --events-log "${FC_TEST_OUT}/profiles/x1_effects_events/Log.txt"
    --swim-shots "${FC_TEST_OUT}/shots/g4c_swim"
    --mask "${PROJECT_SOURCE_DIR}/tests/masks/g3_world_only.json" --work "${FC_TEST_OUT}/x1" --oracle-dir "${FC_REF_DIR}/oracle")
set_tests_properties(scenario.x1_effects.check PROPERTIES
  LABELS scenario FIXTURES_REQUIRED "fx_x1_effects;fx_x1_effects_events;fx_g4c_swim")
# ---------------------------------------------------------------- G4b: the fight, finish, result
# FIX4 (A-FIX4-01): the G4b scenarios check the fight HUD, the finish and the result, not the fight
# length. Their rules copies keep short test fights (turns_per_factor 20); since FIX5 the line HP is
# the character's HP (A-FIX5-01), no floor to patch.
foreach(_g4b_src g3 g4a)
  file(READ "${FC_TEST_OUT}/${_g4b_src}/rules_12h.json" _g4b_r)
  string(REPLACE "\"turns_per_factor\": 400.0" "\"turns_per_factor\": 20.0" _g4b_r "${_g4b_r}")
  string(FIND "${_g4b_r}" "\"turns_per_factor\": 20.0" _g4b_p1)
  if(_g4b_p1 EQUAL -1)
    message(FATAL_ERROR "tests: data/world_rules.json fishing.fight changed shape; update the G4b rules patch")
  endif()
  file(WRITE "${FC_TEST_OUT}/g4b/rules_${_g4b_src}_12h.json" "${_g4b_r}")
endforeach()
# FIX5 (A-FIX5-01..03): the fail state with key input injected by the runner (hidden window, no OS
# input): a fight without reeling snaps the line (HP 0, LOSE, stay seated), the HP regenerates on
# both sides, then a careful fight (the key of the fish's side held) lands the fish. G4a's 12:00
# rules with short fights (turns_per_factor 20) and a new character at 100 of 300 HP.
file(READ "${FC_TEST_OUT}/g4a/rules_12h.json" _fix5_r)
string(REPLACE "\"turns_per_factor\": 400.0" "\"turns_per_factor\": 20.0" _fix5_r "${_fix5_r}")
string(REPLACE "\"hp\": 300, \"hp_max\": 300" "\"hp\": 100, \"hp_max\": 300" _fix5_r "${_fix5_r}")
string(FIND "${_fix5_r}" "\"turns_per_factor\": 20.0" _fix5_p1)
string(FIND "${_fix5_r}" "\"hp\": 100, \"hp_max\": 300" _fix5_p2)
if(_fix5_p1 EQUAL -1 OR _fix5_p2 EQUAL -1)
  message(FATAL_ERROR "tests: data/world_rules.json changed shape; update the FIX5 rules patch")
endif()
file(WRITE "${FC_TEST_OUT}/fix5/rules.json" "${_fix5_r}")
fc_add_scenario(fix5_fail_state RUN_TIMEOUT 600
  EXE_ARGS --rules "${FC_TEST_OUT}/fix5/rules.json"
  LOG_CONTAINS "[net] C->S StrikeFishTrade" "Fight: FightingFinishReq result 0 after"
    "MainGame: effect 13 (0x404170)" "[world] fight lost (fish" "Fight: FightingFinishReq result 1 after"
    "[world] caught fish" "Scenario quit after")
set_tests_properties(scenario.fix5_fail_state PROPERTIES TIMEOUT 700)
# A catch (Perch 28.63 cm, as O1 run 5's first catch) and a lost fight on Pangaea seat 0 at 12:00,
# joined with G4a: from the seat through the REAL aim, cast, cork mini window, bite and Space strike
# (G4a's rules copy, bite at 12 s) into the fight, through the real messages and the world
# (docs/fight.md). The checks compare the fight HUD, the result and the cork mini window with the
# ORIGINAL client's captures and the message order with run 5's frame logs (skipped without them).
fc_add_scenario(g4b_catch RUN_TIMEOUT 1000
  EXE_ARGS --rules "${FC_TEST_OUT}/g4b/rules_g4a_12h.json"
  LOG_CONTAINS "MainGame: fight panels hooked" "[net] C->S ThrowCorkReq" "MainGame: minimap closed (0x4BF790)"
    "UI message 0x2082130 (2, 0x0, 0)" "[net] C->S StrikeFishTrade" "UI message 0x2082130 (1, 0x0, 0)"
    "MainGame: effect 10 (0x404170)" "[chat] Perch 28.63cm is added to net. You earned 25 experience points"
    "Scenario quit after")
fc_add_scenario(g4b_lose RUN_TIMEOUT 500
  EXE_ARGS --rules "${FC_TEST_OUT}/g4b/rules_g4a_12h.json"
  LOG_CONTAINS "[net] C->S ThrowCorkReq" "[net] C->S StrikeFishTrade" "MainGame: effect 13 (0x404170)"
    "[world] fight lost (fish 4): the fish got away, status 0" "Scenario quit after")
# The extra test: G4b's debug entry into S6 (`front fish core cast` + `front fish core hook`).
fc_add_scenario(g4b_debug_fight RUN_TIMEOUT 500
  EXE_ARGS --rules "${FC_TEST_OUT}/g4b/rules_g3_12h.json"
  LOG_CONTAINS "MainGame: debug hook (front fish core hook): StrikeFishTrade 1" "MainGame: effect 10 (0x404170)"
    "[chat] Perch 28.63cm is added to net. You earned 25 experience points" "Scenario quit after")
add_test(NAME scenario.g4b_catch.oracle
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/g4b_oracle_check.py"
    --shots "${FC_TEST_OUT}/shots/g4b_catch" --log "${FC_TEST_OUT}/profiles/g4b_catch/Log.txt" --work "${FC_TEST_OUT}/g4b" --oracle-dir "${FC_REF_DIR}/oracle"
    --pair fight_hud.png=oracle_pangaea_fight.png:hud:20 --pair fight_reeling.png=oracle_pangaea_fight_reeling.png:hud:25
    --pair result.png=oracle_pangaea_result.png:world:32 --pair cork_window.png=oracle_pangaea_cast.png:corkwin:50
    --seq catch)
add_test(NAME scenario.g4b_lose.oracle
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/g4b_oracle_check.py"
    --shots "${FC_TEST_OUT}/shots/g4b_lose" --log "${FC_TEST_OUT}/profiles/g4b_lose/Log.txt" --work "${FC_TEST_OUT}/g4b" --oracle-dir "${FC_REF_DIR}/oracle"
    --pair fight_start.png=oracle_pangaea_fight.png:hud:20 --seq lose)
set_tests_properties(scenario.g4b_catch.oracle PROPERTIES LABELS scenario FIXTURES_REQUIRED fx_g4b_catch SKIP_RETURN_CODE 77)
set_tests_properties(scenario.g4b_lose.oracle PROPERTIES LABELS scenario FIXTURES_REQUIRED fx_g4b_lose SKIP_RETURN_CODE 77)
set_tests_properties(scenario.g4b_catch scenario.g4b_lose scenario.g4b_debug_fight PROPERTIES TIMEOUT 600)
fc_add_catch_tests(fc_tests_g4b_unit unit
  unit/test_g4b_view.cpp)
target_link_libraries(fc_tests_g4b_unit PRIVATE fl_2dui)
# The join with G4a: FLCorkWindow (the cork mini window's 3D view).
fc_add_catch_tests(fc_tests_g4b_join unit
  unit/test_g4b_cork_window.cpp)
target_link_libraries(fc_tests_g4b_join PRIVATE fl_objects fc_assets fc_core)
# G4c: the hooked fish swims during the fight (FLFish hooked state), with
# Pangaea's pool pinned to fish 89 (frames2.log's 221 cm catch) at >= 90 % of its maximum size so
# the pull level changes and the FGTWAVE rings / FIGHTPTC burst run (docs/fishing.md "G4c").
string(JSON _g4c_np LENGTH "${_g4a_r}" fishing pools)
math(EXPR _g4c_last "${_g4c_np} - 1")
set(_g4c_r "${_g4a_r}")
foreach(_i RANGE ${_g4c_last})
  string(JSON _g4c_map GET "${_g4c_r}" fishing pools ${_i} map)
  if(_g4c_map EQUAL 4)
    string(JSON _g4c_r SET "${_g4c_r}" fishing pools ${_i} fish "[[89, 100]]")
  endif()
endforeach()
string(JSON _g4c_r SET "${_g4c_r}" fishing size min_factor "0.9")
file(WRITE "${FC_TEST_OUT}/g4c/rules_fish89.json" "${_g4c_r}")
fc_add_scenario(g4c_swim RUN_TIMEOUT 500
  EXE_ARGS --rules "${FC_TEST_OUT}/g4c/rules_fish89.json"
  LOG_CONTAINS "MainGame: cork window frame dropped at (536, 192) (0x4C01A0)" "FLFish hooked (0x4372A0): fish 89 rank 10"
    "FLFish swim: level 0 -> 10, amplitude (2.10, 1.60)" "Scenario quit after")
set_tests_properties(scenario.g4c_swim PROPERTIES TIMEOUT 600)
# G4c: the hooked fish's swim (FLFish hooked state) and the cork mini window's water plane.
fc_add_catch_tests(fc_tests_g4c unit
  unit/test_g4c_fish_swim.cpp)
target_link_libraries(fc_tests_g4c PRIVATE fl_objects fc_assets fc_core)
fc_add_catch_tests(fc_tests_g4c_assets assets
  assets/test_g4c_cork_drag_real.cpp)
target_link_libraries(fc_tests_g4c_assets PRIVATE fl_2dui fc_assets fc_core)

# ---------------------------------------------------------------- FIX6: the gee bars, the critical hit, the fish skill
# User issue 5 ("my superpower bar never fills; the fish's bar does nothing"): the combo spark ->
# user gee, the '1' key's critical hit, the fish skill at 100 fish gee
# (with the lists) and the damage / combo digits.
fc_add_catch_tests(fc_tests_fix6 unit
  unit/test_fix6_superpower.cpp)
target_link_libraries(fc_tests_fix6 PRIVATE fl_2dui fl_objects fc_assets fc_core)
fc_add_catch_tests(fc_tests_fix6_assets assets
  assets/test_fix6_panels_real.cpp)
target_link_libraries(fc_tests_fix6_assets PRIVATE fl_2dui fl_objects fc_assets fc_core)
# The same with REAL key input on the shipped fight rules (G4a's rules copy: line HP 1000, the
# FIX4 fight length): 14 Space presses timed on the yellow ring, '1', then the fish skill.
fc_add_scenario(fix6_superpower RUN_TIMEOUT 900
  EXE_ARGS --rules "${FC_TEST_OUT}/g4a/rules_12h.json"
  LOG_CONTAINS "FlCFightingContol: critical tier 0 (key 1, 0x4A5D50)" "MainGame: effect 16 (0x404170) digit"
    "FLTensionSystem: critical tier 0 damage" "MainGame: fish skill" "FLTensionSystem: fish skill over"
    "Scenario quit after")
set_tests_properties(scenario.fix6_superpower PROPERTIES TIMEOUT 1000)

# ---------------------------------------------------------------- FIX3: the catch display
# The user's bug "after a catch nothing shows the fish" (docs/fishing.md "FIX3"): the Fish viewer
# (FlCRecentFishPannel + the catch list), the fish card / manual it opens, the fish model in
# the raised hand at S8 (FLFish state 2, the rod hidden), the WIN effect 0x0C, and EQUIP / NET by
# real clicks in S2, S3, S6, S8 and after standing up. Bots ON, keyboard reel, G4a's 12 s bite.
fc_add_scenario(fix3_catch_display RUN_TIMEOUT 600
  EXE_ARGS --bots --rules "${FC_TEST_OUT}/g4a/rules_12h.json"
  LOG_CONTAINS "MainGame: effect 12 (0x404170)" "MainGame: rod model hidden"
    "FLFish lifted (0x437A50): Models\\Fishes\\F000700_H.i3d fish 4 group 2 scale 0.286 clip 002" "Fish viewer: entry 0 (fish 4, keep-net slot 0) -> FlCFishInfoPannel"
    "FLFish: model released (0x437270), state 0" "MainGame: rod model shown" "Scenario quit after")
set_tests_properties(scenario.fix3_catch_display PROPERTIES TIMEOUT 700)
# The Fish viewer against the ORIGINAL client's capture of the same catch (skipped without RE/oracle):
# our bots-on keyboard catch and G4b's mouse catch (the oracle run's exact path).
add_test(NAME scenario.fix3_catch_display.oracle
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/fix3_oracle_check.py"
    --shot "${FC_TEST_OUT}/shots/fix3_catch_display/catch_pose.png" --oracle-dir "${FC_REF_DIR}/oracle")
set_tests_properties(scenario.fix3_catch_display.oracle PROPERTIES LABELS scenario
  FIXTURES_REQUIRED fx_fix3_catch_display SKIP_RETURN_CODE 77)
add_test(NAME scenario.g4b_catch.fix3_viewer
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/fix3_oracle_check.py"
    --shot "${FC_TEST_OUT}/shots/g4b_catch/result.png" --viewer-limit 6 --oracle-dir "${FC_REF_DIR}/oracle")
set_tests_properties(scenario.g4b_catch.fix3_viewer PROPERTIES LABELS scenario
  FIXTURES_REQUIRED fx_g4b_catch SKIP_RETURN_CODE 77)
fc_add_catch_tests(fc_tests_fix3_unit unit
  unit/test_fix3_catch_display.cpp)

# ---------------------------------------------------------------- FIX7: pool fish, the wait before a bite
# The Sanctuary's N008_Fish play IA001 in place: the probe /avatar/npcs and
# four shots of the same fish 25 clip frames apart, whose pixels must change (fix7_fish_check.py).
fc_add_scenario(fix7_pool_fish RUN_TIMEOUT 400
  EXE_ARGS --rules "${FC_TEST_OUT}/g3/rules_12h.json"
  LOG_CONTAINS "MainGame: map 0 (PiramiZone.flm)" "[world] object 1001 sits on seat 0 of map 0" "Scenario quit after")
add_test(NAME scenario.fix7_pool_fish.shots
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/fix7_fish_check.py"
    --shots "${FC_TEST_OUT}/shots/fix7_pool_fish")
set_tests_properties(scenario.fix7_pool_fish.shots PROPERTIES LABELS scenario FIXTURES_REQUIRED fx_fix7_pool_fish)
# Cast -> the cork lands (6 s, C01 PC002) -> no bite for the 5 s minimum -> the bite (A-FIX7-01),
# with the shipped bite rules at 12:00.
fc_add_scenario(fix7_bite_wait RUN_TIMEOUT 500
  EXE_ARGS --rules "${FC_TEST_OUT}/g3/rules_12h.json"
  LOG_CONTAINS "[world] object 1001 sits on seat 0 of map 4" "[world] cast: fish" "[world] bite after"
    "Scenario quit after")
set_tests_properties(scenario.fix7_pool_fish scenario.fix7_bite_wait PROPERTIES TIMEOUT 600)
target_link_libraries(fc_tests_fix3_unit PRIVATE fl_objects fl_network fc_assets fc_core)
fc_add_catch_tests(fc_tests_fix3_assets assets
  assets/test_fix3_viewer_real.cpp)
target_link_libraries(fc_tests_fix3_assets PRIVATE fl_2dui fc_assets fc_core)
add_executable(fc_tests_fix3_world
  world/fishing_test_support.h world/headless_client.h
  world/test_fix3_catch_list.cpp)
target_link_libraries(fc_tests_fix3_world PRIVATE Catch2::Catch2WithMain fc_world fl_network fc_assets fc_core)
target_include_directories(fc_tests_fix3_world PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
fc_target_defaults(fc_tests_fix3_world)
catch_discover_tests(fc_tests_fix3_world
  DISCOVERY_MODE PRE_TEST
  ADD_TAGS_AS_LABELS
  PROPERTIES TIMEOUT 600)

# ---------------------------------------------------------------- Q1: full playthrough
# From an EMPTY profile with real inputs only (no `front` / `state`): intro, Map Select, create Cory
# "Angler", select, the zone, walk, sit, 3 catches with mouse-circle reeling (--reel mouse, A-Q1-01),
# stand up, the keep-net, the Ping Shop (sell all fish: gold +1679 = the stored values; buy 10 Leech),
# EQUIP the Leech, a 4th catch that levels up (tests/data/q1_rules.json: a 45-exp first level,
# A-Q1-02), Alt+F4, MENU -> GAME EXIT -> OK -> exit 0. 29 screenshots in test_out/shots/q1_full_loop.
fc_add_scenario(q1_full_loop RUN_TIMEOUT 900
  EXE_ARGS --rules "${PROJECT_SOURCE_DIR}/tests/data/q1_rules.json" --reel mouse
  LOG_CONTAINS "World rules: q1_rules.json" "[world] character created: 'Angler' slot 1 id 1"
    "[world] object 1001 sits on seat 1 of map 0" "[world] SellAllFish: 3 fish, +1679 ping"
    "[world] ItemBuy 0a0004 x10: status 1" "[world] ItemMove 2/0 <-> 5/10: status 1" "[world] level up: 2"
    "State begin 8 (Quit)" "Quit message after")
add_test(NAME scenario.q1_full_loop.order
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/check_log.py" --in-order
    "${FC_TEST_OUT}/profiles/q1_full_loop/Log.txt"
    "Begin StateGameStart OK!" "Begin StateServerChoice OK!" "Begin StateCharChoice OK!"
    "[world] character created: 'Angler'" "Begin StateMainGame OK!"
    "[net] C->S TakeChairReq" "[world] caught fish" "[world] caught fish" "[world] caught fish"
    "[net] C->S RiseChairReq" "Shop.mpd Load Success" "[world] SellAllFish: 3 fish" "[world] ItemBuy 0a0004"
    "[world] ItemMove 2/0 <-> 5/10" "[net] C->S TakeChairReq" "[world] level up: 2" "[net] S->C LevelUpNotify"
    "UI message 0x2089100 (2, 0x37, 0)" "State begin 8 (Quit)")
add_test(NAME scenario.q1_full_loop.shots
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/q1_check.py"
    --shots "${FC_TEST_OUT}/shots/q1_full_loop" --log "${FC_TEST_OUT}/profiles/q1_full_loop/Log.txt" --min-shots 20)
set_tests_properties(scenario.q1_full_loop.order scenario.q1_full_loop.shots PROPERTIES
  LABELS scenario FIXTURES_REQUIRED fx_q1_full_loop)
set_tests_properties(scenario.q1_full_loop PROPERTIES TIMEOUT 1000)

# ---------------------------------------------------------------- L9: the options page, options.json
# The in-game OPTION page (FLCSoundOption 0x2088100) with real inputs, options.json instead of the
# registry / SoundLog.ini (A-L9-01), the Controls tab's mouse-circle choice (A-L9-02): run 1 from an
# EMPTY profile switches to mouse reeling on the page (no --reel) and lands a fish with circles; run
# 2 (same profile) finds every choice again; run 3 overrides it with --reel keyboard for one run.
fc_add_catch_tests(fc_tests_l9_assets assets
  assets/test_l9_options_real.cpp)
target_link_libraries(fc_tests_l9_assets PRIVATE fl_main fl_2dui fc_assets fc_core)
fc_add_scenario(l9_options RUN_TIMEOUT 600
  EXE_ARGS --rules "${PROJECT_SOURCE_DIR}/tests/data/q1_rules.json"
  LOG_CONTAINS "Options: options.json (bUsePoll 0, MapOption 0, new)" "Window icon: FishingChamp.ico"
    "UI message 0x2088100 (2, 0x0, 0)"
    "Options: OK (stream -2500 cB, effect -10000 cB, MapOption 1, bUsePoll 1)"
    "Options: reel input mouse circles (bUsePoll 1)" "[world] caught fish"
    "Scenario quit after")
fc_add_scenario(l9_options_persist SEED_PROFILE_FROM l9_options
  EXE_ARGS --rules "${PROJECT_SOURCE_DIR}/tests/data/q1_rules.json"
  LOG_CONTAINS "Options: options.json (bUsePoll 1, MapOption 1)"
    "Sound volumes: stream -2500, effect -10000 (options.json)" "Options: closed" "Scenario quit after")
fc_add_scenario(l9_options_override SEED_PROFILE_FROM l9_options_persist
  EXE_ARGS --reel keyboard
  LOG_CONTAINS "Options: options.json (bUsePoll 1, MapOption 1)" "Options: --reel keyboard overrides bUsePoll for this run")
add_test(NAME scenario.l9_options.shots
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/l9_check.py"
    --shots "${FC_TEST_OUT}/shots/l9_options" --log "${FC_TEST_OUT}/profiles/l9_options/Log.txt"
    --options "${FC_TEST_OUT}/profiles/l9_options/options.json" --min-shots 7
    --expect bUsePoll=1 --expect MapOption=1 --expect StreamVolum=-2500 --expect EffectVolum=-10000)
set_tests_properties(scenario.l9_options.shots PROPERTIES LABELS scenario FIXTURES_REQUIRED fx_l9_options)
# The page over Map Select vs the ORIGINAL client's captures (oracle run l9_options; the user's
# original settings then: both volumes -10000, MapOption 1 = tests/data/l9_oracle_options.json).
fc_add_scenario(l9_options_mapselect
  SEED_OPTIONS_FILE "${PROJECT_SOURCE_DIR}/tests/data/l9_oracle_options.json"
  IMGDIFF --ref "${FC_REF_DIR}/oracle/oracle_options_sound.png" --skip-missing-ref --got options_sound.png
    --mask "${PROJECT_SOURCE_DIR}/tests/masks/l9_options_mapselect.json" --max-rmse 0.05 --max-diff 1
  LOG_CONTAINS "UI message 0x2088100 (2, 0x0, 0)")
add_test(NAME scenario.l9_options_mapselect.video
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tools/imgdiff.py"
    --ref "${FC_REF_DIR}/oracle/oracle_options_video.png" --skip-missing-ref --got "${FC_TEST_OUT}/shots/l9_options_mapselect/options_video.png"
    --mask "${PROJECT_SOURCE_DIR}/tests/masks/l9_options_mapselect.json" --max-rmse 0.05 --max-diff 1)
set_tests_properties(scenario.l9_options_mapselect.video PROPERTIES LABELS scenario FIXTURES_REQUIRED fx_l9_options_mapselect
  SKIP_RETURN_CODE 77)
# The window / taskbar icon from the game folder's FishingChamp.ico (hidden run: class + WM_GETICON).
add_test(NAME scenario.l9_icon
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/l9_icon_check.py"
    --exe "$<TARGET_FILE:FishingChamp>" --profile-dir "${FC_TEST_OUT}/profiles/l9_icon"
    --png "${FC_TEST_OUT}/shots/l9_icon/icon.png")
set_tests_properties(scenario.l9_icon PROPERTIES LABELS scenario TIMEOUT 120)

# ---------------------------------------------------------------- L11: character info, fish album
# Real inputs only: Map Select, channel 1, two catches, MENU -> CHARACTER INFO (the stat balloon,
# Close, C / X), MENU -> CATALOG and the album pages (Next / Previous with the wrap), the Fish Data
# panel of an entry under the cursor. Profile = the oracle run's world (l11_album_profile.json).
# The windows are compared with the original client's captures (RE\oracle\oracle_charinfo*.png,
# oracle_album*.png) by l11_oracle_check.py (skipped, code 77, when the captures are missing).
fc_add_scenario(l11_charinfo_album RUN_TIMEOUT 1500
  SEED_PROFILE_FILE "${PROJECT_SOURCE_DIR}/tests/scenarios/l11_album_profile.json"
  EXE_ARGS --rules "${PROJECT_SOURCE_DIR}/tests/data/l11_rules.json" --reel mouse
  LOG_CONTAINS "UI event 0x10000 from" "UI message 0x2082111 (2, 0x0, 0)" "UI message 0x2082137 (2, 0x0, 0)"
    "UI message 0x2082111 (1, 0x0, 0)" "UI message 0x2082126 (2, 0x0, 0)" "UI message 0x2082126 (1, 0x0, 0)"
    "Scenario quit after")
add_test(NAME scenario.l11_charinfo_album.oracle
  COMMAND Python3::Interpreter -I "${PROJECT_SOURCE_DIR}/tests/scenarios/l11_oracle_check.py"
    --shots "${FC_TEST_OUT}/shots/l11_charinfo_album" --oracle-dir "${FC_REF_DIR}/oracle" --work "${FC_TEST_OUT}/l11_oracle")
set_tests_properties(scenario.l11_charinfo_album.oracle PROPERTIES
  LABELS scenario FIXTURES_REQUIRED fx_l11_charinfo_album SKIP_RETURN_CODE 77)
set_tests_properties(scenario.l11_charinfo_album PROPERTIES TIMEOUT 1600)
