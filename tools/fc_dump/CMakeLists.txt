# fc_dump: command-line inspector for the original files (JSON on stdout).
# A1: igd list | igd extract | igd images, image <vpath> [--png].
# A2: fob <table> [--map N], txt <table>.
# A5: mpd <file> [--json|--png-dir|--composite].
# A3: i3d <file|vpath> [--keys] [--verts], i3d scan <folder>.
# A6: ptc | i2e | aqu | ref <file|scan> (ptc <file> sim N [dt]).
add_executable(fc_dump main.cpp
  tables.cpp tables.h        # A2: fob | txt
  i3d_dump.cpp i3d_dump.h    # A3: i3d
  map_cmds.cpp map_cmds.h    # A4: flm | itf | itc
  effect_cmds.cpp effect_cmds.h)  # A6: ptc | i2e | aqu | ref
target_include_directories(fc_dump PRIVATE "${PROJECT_SOURCE_DIR}")
target_link_libraries(fc_dump PRIVATE fl_data fl_sfx_core fc_assets fc_core fc::stb nlohmann_json::nlohmann_json bcrypt)
fc_target_defaults(fc_dump)
