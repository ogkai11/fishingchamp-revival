# Native tools. Each subfolder becomes an executable in its phase:
#   fc_dump   (A1+)  CLI: igd | fob | i3d | flm | mpd | wav -> JSON
#   fc_viewer (R2+)  model / map / mpd viewer
#   fc_worldd (O1)   the world service over TCP
# Python helpers (imgdiff.py, gen_messages.py (run by fl_network)) need no build step.

add_subdirectory(fc_dump)
add_subdirectory(fc_viewer)   # R2 models/avatars, U1 --mpd
add_subdirectory(fc_worldd)   # O1 world service over TCP for the original client
