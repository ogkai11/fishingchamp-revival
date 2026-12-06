#include "fl_data/str_data.h"

#include <format>

#include "engine/assets/vfs.h"
#include "fl_data/crt.h"
#include "fl_data/item_manager.h"
#include "fl_data/text_file.h"

namespace fc::data {

namespace {
constexpr std::string_view kTab = "\t";
constexpr std::string_view kLf = "\n";
}  // namespace

std::string_view MessageTable::text(std::size_t id) const {
  if (id >= raw.size()) return {};
  return strip_cr(raw[id]);
}

const FishMenuRow* FishMenu::find(std::int32_t fish_id) const {
  for (const auto& r : rows) {
    if (r.fish_id == fish_id) return &r;
  }
  return nullptr;
}

bool read_message_table(assets::IgdStream s, const char* file, MessageTable& out) {
  out = MessageTable{};
  out.file = file;
  out.raw = split_whole_file(s, kLf);
  return true;
}

// FISHMENU.TXT.
bool read_fish_menu(assets::IgdStream s, FishMenu& out, LoadLog& log) {
  out = FishMenu{};
  std::string line;
  // The header line goes into its own buffer; a failure is logged and the load goes on.
  if (!s.get_string(line, 0x400)) {
    log.error("FLStrData.cpp:0x69", "FISHMENU.TXT first line missing");
    log.line("FishMenu.txt Read ERROR!!");
  }
  out.header = line;
  bool more = s.get_string(line, 0x400);
  while (more && line.compare(0, 3, "END") != 0) {
    FishMenuRow r;
    StrTok tok(line);
    if (auto t = tok.next(kTab)) r.fish_id = c_atoi(std::string_view(*t));
    if (auto t = tok.next(kTab)) r.name = *t;
    if (auto t = tok.next(kTab)) r.classification = *t;
    if (auto t = tok.next(kTab)) r.max_size = *t;
    if (auto t = tok.next(kTab)) r.habitat = *t;
    if (auto t = tok.next(kTab)) r.prey = *t;
    out.rows.push_back(std::move(r));
    more = s.get_string(line, 0x400);
  }
  return true;
}

namespace {

bool load_split(const assets::Vfs& vfs, const char* name, const char* where, MessageTable& out,
                LoadLog& log) {
  assets::IgdStream s;
  if (!open_ngr(vfs, name, s, log, where)) {
    log.line(std::format("{} - File Open FAILED!", name));
    return false;
  }
  log.line(std::format("{} Load OK!.", name));  // "%s Load OK!." (original Log.txt)
  return read_message_table(std::move(s), name, out);
}

}  // namespace

bool load_gamein_message(const assets::Vfs& vfs, MessageTable& out, LoadLog& log) {
  return load_split(vfs, "GAMEINMESSAGE.TXT", "ORIG 0x004A2250", out, log);
}

bool load_guide_message(const assets::Vfs& vfs, MessageTable& out, LoadLog& log) {
  return load_split(vfs, "GUIDEMESSAGE.TXT", "FLStrData.cpp:0xA5", out, log);
}

bool load_fish_menu(const assets::Vfs& vfs, FishMenu& out, LoadLog& log) {
  assets::IgdStream s;
  if (!open_ngr(vfs, "FISHMENU.TXT", s, log, "FLStrData.cpp:0x61")) return false;
  return read_fish_menu(std::move(s), out, log);  // no log line on success
}

}  // namespace fc::data
