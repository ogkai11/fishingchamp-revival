# fc_worldd (phase O1): the world service (world/) over TCP for the ORIGINAL client.
# fc_worldd_lib = frame splitter/logger + the TCP framing adapter (also used by the tests).
add_library(fc_worldd_lib STATIC
  frame_log.cpp frame_log.h
  compat.cpp compat.h
  tcp_bridge.cpp tcp_bridge.h)
target_include_directories(fc_worldd_lib PUBLIC "${PROJECT_SOURCE_DIR}")
target_link_libraries(fc_worldd_lib PUBLIC fc_world fl_network ws2_32)
fc_target_defaults(fc_worldd_lib)

add_executable(fc_worldd main.cpp)
target_link_libraries(fc_worldd PRIVATE fc_worldd_lib fc_world fl_data fc_assets fc_core)
fc_target_defaults(fc_worldd)
