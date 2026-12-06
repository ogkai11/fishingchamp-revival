// fc_dump fob <name> / fc_dump txt <name>: the FL_DATA tables as JSON (phase A2).
#pragma once

#include <filesystem>
#include <string>

namespace fc::dump {

// <name>: CHARACTER ITEM FISH EFFECT CORK, <ZONE>SHOP (EORI SOMI KINYO SENA AQUA; `map_index`
// picks the lists the original would keep), <ZONE>CASHSHOP. ".FOB" optional, any letter case.
// Returns the fc_dump exit code (0 ok, 1 failure, 2 unknown name).
int fob_cmd(const std::filesystem::path& game, const std::string& name, int map_index);

// <name>: GAMEINMESSAGE GUIDEMESSAGE FISHMENU TXTDATA STRINGDATA FILTERINGMESSAGE QUESTDATA
// REWARDATA SPEECHDATA FIGHTINGDATA SOUNDLOG PARADISE SOUTHFISH BLUEDRAGON FOREST.
int txt_cmd(const std::filesystem::path& game, const std::string& name);

}  // namespace fc::dump
