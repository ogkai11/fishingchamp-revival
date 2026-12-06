// fc_dump commands for the map formats (phase A4): flm, itf, itc. JSON on stdout.
#pragma once

#include <filesystem>
#include <string>

namespace fc::tools {

// `fc_dump flm <map> [--tiles]`: <map> = .flm path, index 0..10 or a name under Models\Map.
int dump_flm(const std::filesystem::path& game, const std::string& map, bool tiles);
// `fc_dump itf <file> [--water]`: the LeTile reader by default, LeWaterBase with --water.
int dump_itf(const std::filesystem::path& game, const std::string& file, bool water);
// `fc_dump itc <file>`.
int dump_itc(const std::filesystem::path& game, const std::string& file);

}  // namespace fc::tools
