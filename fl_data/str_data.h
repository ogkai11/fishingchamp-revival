// FLStrData (FL_DATA\FLStrData.cpp) and the GAMEINMESSAGE table: UI message strings by id.
//
//   GAMEINMESSAGE.TXT (FL_2DUI game-in control): array
//   GUIDEMESSAGE.TXT: array
//   FISHMENU.TXT: 0x124-byte rows (catalog text)
//
// GAMEINMESSAGE and GUIDEMESSAGE are read whole and split with strtok(buf, "\n") (delimiter
// string): message id = token index (a blank CRLF line is the token CR; only two
// bare LFs in a row collapse), and each message keeps the CR of its CRLF line end in memory
// (MessageTable::text strips it).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "engine/assets/igd_stream.h"
#include "fl_data/load_log.h"

namespace fc::assets {
class Vfs;
}

namespace fc::data {

struct MessageTable {
  std::string file;
  std::vector<std::string> raw;  // strtok tokens, exactly as the original keeps them

  std::size_t size() const { return raw.size(); }
  bool has(std::size_t id) const { return id < raw.size(); }
  // The message without the trailing '\r' (empty when the id is out of range; the original
  // returns a NULL pointer from the array's zero tail there).
  std::string_view text(std::size_t id) const;
};

// FISHMENU.TXT row (0x124 bytes): tab-separated, header line skipped, stops at "END".
// Column names from the file's header line.
struct FishMenuRow {
  std::int32_t fish_id = 0;    // FishID (atoi)
  std::string name;            // char[0x20] FishName
  std::string classification;  // char[0x40] Classification
  std::string max_size;        // char[0x40] (header in cp949: "최대 크기", e.g. "102cm")
  std::string habitat;         // char[0x40] Habitat
  std::string prey;            // char[0x40] Major prey (keeps the line's '\n')
};

struct FishMenu {
  std::string header;  // first line (as read by GetString)
  std::vector<FishMenuRow> rows;
  const FishMenuRow* find(std::int32_t fish_id) const;
};

// Parsers on an opened entry (tests feed hand-made streams).
bool read_message_table(assets::IgdStream stream, const char* file, MessageTable& out);
bool read_fish_menu(assets::IgdStream stream, FishMenu& out, LoadLog& log);

// Loaders with the original open/log behaviour (NGR.IGD).
bool load_gamein_message(const assets::Vfs& vfs, MessageTable& out, LoadLog& log);
bool load_guide_message(const assets::Vfs& vfs, MessageTable& out, LoadLog& log);
bool load_fish_menu(const assets::Vfs& vfs, FishMenu& out, LoadLog& log);

}  // namespace fc::data
