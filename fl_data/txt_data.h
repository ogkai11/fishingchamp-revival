// LETxtData (FL_DATA\LETxtData.cpp): TXTDATA.TXT lists, STRINGDATA.TXT, FILTERINGMESSAGE.TXT.
//
// TXTDATA.TXT holds 9 comma lists, each read
//   skip lines that start with ';' or are empty (at most 10 tries), a line of >= 2 chars gives the
//   count (atoi, 0 = failure), the next line holds exactly `count` commas; each field is copied
//   into a fixed `width`-byte slot (failure if longer). Fields keep inner spaces; leading spaces
//   after a comma are skipped, the first field is copied as is.
// STRINGDATA.TXT: whole file split on "\r\n"; must give exactly
//   94 (0x5E) entries, else the load fails. Lookup returns NULL for id > 0x5D.
// FILTERINGMESSAGE.TXT: whole file split on "\r\n", array.
#pragma once

#include <array>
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

// The 9 lists in file order; names are the ';' comments of TXTDATA.TXT.
enum class TxtList : int {
  PlayClass = 0,           // count, width 0x20
  TournamentName = 1,      // width 0x20
  TournamentRule = 2,
  TournamentPerson = 3,
  TournamentPrivate = 4,
  TournamentTime = 5,
  TournamentMoneyRule = 6, // (";TournametMoneyRule" in the file)
  Job = 7,                 // width 0x40
  MapName = 8,             // width 0x40
};
inline constexpr int kTxtListCount = 9;
inline constexpr std::array<int, kTxtListCount> kTxtListWidth = {0x20, 0x20, 0x20, 0x20, 0x20,
                                                                0x20, 0x20, 0x40, 0x40};
inline constexpr std::array<const char*, kTxtListCount> kTxtListName = {
    "PlayClass", "TournamentName", "TournamentRule", "TournamentPerson", "TournamentPrivate",
    "TournamentTime", "TournametMoneyRule", "Job", "MapName"};

inline constexpr int kStringDataCount = 0x5E;  // 94

struct TxtData {
  std::array<std::vector<std::string>, kTxtListCount> lists;
  const std::vector<std::string>& list(TxtList l) const { return lists[static_cast<int>(l)]; }
};

struct StringData {
  std::vector<std::string> entries;  // split on CR/LF: no line ends inside
  // empty view for id > 0x5D (the original returns NULL).
  std::string_view get(int id) const;
};

struct FilteringMessage {
  std::vector<std::string> entries;
};

// one list. Returns false where the original returns NULL.
bool read_txt_list(assets::IgdStream& s, int width, std::vector<std::string>& out);
// body after the Open: the 9 lists in order, stops at the first failure.
bool read_txt_data(assets::IgdStream s, TxtData& out, LoadLog& log);
bool read_string_data(assets::IgdStream s, StringData& out, LoadLog& log);

// (TXTDATA, then STRINGDATA through).
bool load_txt_data(const assets::Vfs& vfs, TxtData& txt, StringData& strings, LoadLog& log);
bool load_filtering_message(const assets::Vfs& vfs, FilteringMessage& out, LoadLog& log);

}  // namespace fc::data
