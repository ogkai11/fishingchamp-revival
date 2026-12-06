// fc_viewer --map: the world scene of one shipped map (phase R3).
#pragma once

namespace fc::viewer {

// True when the command line asks for the map viewer (--map is present).
bool wants_map(int argc, wchar_t** argv);
// Runs it; returns the process exit code (0 ok, 1 failure, 2 usage).
int run_map(int argc, wchar_t** argv);

}  // namespace fc::viewer
