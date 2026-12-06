# fc_viewer (R2): model / avatar viewer with offscreen screenshots (--shot) on WARP or hardware.
# R3: --map, the world scene of a shipped map (map_view.cpp; LoadMap from fl_main).
# U1: --mpd <Screen> shows a Models\Menu screen through the UI toolkit (mpd_view.cpp).
add_executable(fc_viewer main.cpp map_view.cpp map_view.h mpd_view.cpp)
target_include_directories(fc_viewer PRIVATE "${PROJECT_SOURCE_DIR}")
target_link_libraries(fc_viewer PRIVATE fl_main fl_objects fl_2dui fc_render fc_assets fc_platform fc_core SDL3::SDL3-static)
fc_target_defaults(fc_viewer)
