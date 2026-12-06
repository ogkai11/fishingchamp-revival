# fl_main: the app layer. P0: command-line options, scenario runner, main loop.
# G1: FLApp 8-state machine, procs/ skeletons, full scenario language.
# Later: load_map, sound_mgr, texture_mng, word_filter.
fc_add_module(fl_main
  SOURCES
    options.cpp options.h
    game_options.cpp game_options.h   # L9: options.json (registry Software\BETO\FishingOn + SoundLog.ini)
    fl_app.cpp fl_app.h app_hooks.h server_clock.h
    procs/proc.h procs/game_start_proc.h procs/server_choice_proc.h procs/map_choice_proc.h
    procs/char_choice_proc.h procs/aquarium_proc.h procs/tutorial_proc.h procs/main_game_proc.h
    scenario_runner.cpp scenario_runner.h scenario_probes.h
    ui_hooks.cpp ui_hooks.h
    load_map.cpp load_map.h   # A4: LoadMap.cpp
    front_end.h procs/front_procs.cpp   # W2: GameStart / ServerChoice connection logic
    client_session.cpp client_session.h # W2: world service + client handlers wiring
    client_session_tmt.cpp  # L4: `front tmt ...` and /client/tmt
    hud_context.cpp hud_context.h procs/main_game_hud.h  # HUD: in-game UI context + MainGame hooks
    procs/aquarium_scene.cpp procs/aquarium_scene.h  # L1a: aquarium fish list + tank
    procs/aquarium_proc_host.cpp procs/aquarium_proc_host.h  # L1c: the aquarium screens + room
    front_screens.cpp front_screens.h   # G2: the front screens (Map Select, character select/create)
    procs/char_choice_proc.cpp          # G2: CharChoice preview avatars
    item_ui_glue.cpp item_ui_glue.h     # G5UI: item panels <-> GameGlobals + Send*
    sound_mgr.cpp sound_mgr.h           # S1: FLSoundMgr
    procs/main_game_proc.cpp procs/main_game_hud.h main_game.cpp main_game.h  # G3: the zone
    procs/main_game_lui.cpp procs/main_game_lui.h lui_glue.cpp lui_glue.h     # LUI: world-side windows + picks
    tmt_glue.cpp tmt_glue.h  # L4c: the tournament windows bound to the session
    procs/main_game_fight.cpp procs/main_game_fight.h  # G4b: the fight HUD, panels, effects, sounds
    other_avatars_view.cpp other_avatars_view.h name_tag.cpp name_tag.h  # L6c: other avatars, name tags
    fx_front_probe.h  # X1: `front fx ...`
  DEPS
    fc_core fc_platform fc_render fc_audio fc_assets
    fl_data fl_network fc_world fl_objects fl_2dui fl_sfx)

# The game executable (Q1): a windowed GUI program (no console window), entered through wmain.
# Automated runs still get the exit code and, with redirected handles (bash, ctest), stdout;
# --help / bad arguments attach to the parent console (main.cpp).
# Q1: data/autoplay_fishing.fcs (the --autoplay-fishing soak bot) is built into the exe.
set(FC_MAIN_GEN "${CMAKE_BINARY_DIR}/generated/fl_main")
add_custom_command(
  OUTPUT "${FC_MAIN_GEN}/autoplay_fishing.inc"
  COMMAND "${CMAKE_COMMAND}" -D "IN=${PROJECT_SOURCE_DIR}/data/autoplay_fishing.fcs"
          -D "OUT=${FC_MAIN_GEN}/autoplay_fishing.inc" -D NAME=kAutoplayFishingScript
          -P "${PROJECT_SOURCE_DIR}/cmake/embed_text.cmake"
  DEPENDS "${PROJECT_SOURCE_DIR}/data/autoplay_fishing.fcs" "${PROJECT_SOURCE_DIR}/cmake/embed_text.cmake"
  COMMENT "Embedding data/autoplay_fishing.fcs"
  VERBATIM)
add_executable(FishingChamp WIN32 main.cpp "${FC_MAIN_GEN}/autoplay_fishing.inc")
target_include_directories(FishingChamp PRIVATE "${FC_MAIN_GEN}")
target_link_libraries(FishingChamp PRIVATE fl_main SDL3::SDL3-static psapi)
target_link_options(FishingChamp PRIVATE /ENTRY:wmainCRTStartup)
fc_target_defaults(FishingChamp)
set_target_properties(FishingChamp PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
