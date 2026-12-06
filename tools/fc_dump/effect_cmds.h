// fc_dump commands for the effect formats (phase A6): ptc, i2e, aqu, ref. JSON on stdout.
//
//   fc_dump ptc <file> [sim <steps> [<dt>]]   one particle definition; `sim` runs the ported
//                                             update (seed 1, dt default 1/60) and prints stats
//   fc_dump i2e <file>                        one sprite animation
//   fc_dump aqu <file>                        one aquarium room
//   fc_dump ref <file>                        one rod-trace file
//   fc_dump ptc|i2e|aqu|ref scan              every file of that kind: one JSON line each +
//                                             totals; exit 1 when any fails or leaves bytes
// <file>: an existing path, a VFS path ("Effect.IGD/SNOW.PTC"), or a bare name looked up in
// Effect.IGD then Aquarium.IGD (ptc/i2e), Aquarium.IGD (aqu), Models\Item\FishingRod (ref).
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace fc::tools {

// pos = the positional arguments, pos[0] is the kind. Returns the exit code (2 = usage).
int dump_effect(const std::filesystem::path& game, const std::vector<std::string>& pos);

}  // namespace fc::tools
