#include "fl_data/txt_data.h"

#include <format>

#include "engine/assets/vfs.h"
#include "fl_data/crt.h"
#include "fl_data/item_manager.h"
#include "fl_data/text_file.h"

namespace fc::data {

namespace {
constexpr std::string_view kCrLf = "\r\n";
// The source lines of the per-list PrintErrTag (LETxtData.cpp).
constexpr std::array<int, kTxtListCount> kListErrLine = {0x57, 0x5C, 0x61, 0x66, 0x6B,
                                                         0x70, 0x75, 0x7A, 0x80};
}  // namespace

std::string_view StringData::get(int id) const {
  if (id < 0 || id > 0x5D || static_cast<std::size_t>(id) >= entries.size()) return {};
  return entries[id];
}

bool read_txt_list(assets::IgdStream& s, int width, std::vector<std::string>& out) {
  out.clear();
  // One 1024-byte buffer, zeroed once; GetString's result is ignored, so at the end of the entry
  // the buffer keeps the previous line (fgets leaves it untouched).
  std::string buf;
  auto get_line = [&] {
    std::string l;
    if (s.get_string(l, 0x400)) buf = std::move(l);
  };
  int count = 0;
  for (int tries = 0;;) {
    get_line();
    if (!buf.empty() && buf[0] != ';' && buf.size() > 1) {
      count = c_atoi(std::string_view(buf));
      if (count == 0) return false;
      get_line();
      break;
    }
    if (++tries > 10) return false;
  }
  // The item line must hold exactly `count` commas.
  int commas = 0;
  for (char c : buf) commas += c == ',';
  if (commas != count) return false;
  std::size_t start = 0, scan = 0;
  for (int n = 0;;) {
    std::size_t comma = buf.find(',', scan);  // always found: commas == count
    scan = comma + 1;
    const std::size_t len = comma - start;
    if (static_cast<int>(len) > width) return false;
    out.push_back(buf.substr(start, len));
    if (++n == count) return true;
    start = scan;
    while (start < buf.size() && buf[start] == ' ') ++start;
    if (start >= buf.size() || buf[start] == ',') return false;  // '\0' or ','
  }
}

bool read_txt_data(assets::IgdStream s, TxtData& out, LoadLog& log) {
  out = TxtData{};
  for (int i = 0; i < kTxtListCount; ++i) {
    if (!read_txt_list(s, kTxtListWidth[i], out.lists[i])) {
      log.error(std::format("LETxtData.cpp:{:#x}", kListErrLine[i]),
                std::format("TXTDATA.TXT list {} failed", kTxtListName[i]));
      log.line(std::format("TXT {} - File Open FAILED!", kTxtListName[i]));
      return false;
    }
  }
  return true;
}

// (after the Open).
bool read_string_data(assets::IgdStream s, StringData& out, LoadLog& log) {
  out = StringData{};
  out.entries = split_whole_file(s, kCrLf);
  if (static_cast<int>(out.entries.size()) != kStringDataCount) {
    log.error("ORIG 0x00467930", std::format("STRINGDATA.TXT has {} entries, want {}",
                                             out.entries.size(), kStringDataCount));
    return false;
  }
  return true;
}

bool load_txt_data(const assets::Vfs& vfs, TxtData& txt, StringData& strings, LoadLog& log) {
  assets::IgdStream s;
  if (!open_ngr(vfs, "TXTDATA.TXT", s, log, "LETxtData.cpp:0x4F")) return false;
  log.line("TXTDATA.TXT Load OK!.");
  if (!read_txt_data(std::move(s), txt, log)) return false;
  assets::IgdStream s2;
  if (!open_ngr(vfs, "STRINGDATA.TXT", s2, log, "LETxtData.cpp:0x10B")) return false;
  log.line("STRINGDATA.TXT Load OK!.");  // original Log.txt
  if (!read_string_data(std::move(s2), strings, log)) {
    log.line("TXT LoadGameInString() - File Open FAILED!");  // [I: line 0x86]
    return false;
  }
  return true;
}

bool load_filtering_message(const assets::Vfs& vfs, FilteringMessage& out, LoadLog& log) {
  assets::IgdStream s;
  if (!open_ngr(vfs, "FILTERINGMESSAGE.TXT", s, log, "LETxtData.cpp:0xB5")) return false;
  log.line("FILTERINGMESSAGE.TXT Load OK!.");  // [I: same "%s Load OK!." pattern]
  out.entries = split_whole_file(s, kCrLf);
  return true;
}

}  // namespace fc::data
