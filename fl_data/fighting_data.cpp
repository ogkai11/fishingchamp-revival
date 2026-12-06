#include "fl_data/fighting_data.h"

#include "engine/assets/vfs.h"
#include "fl_data/crt.h"

namespace fc::data {

namespace {
constexpr std::string_view kTab = "\t";
constexpr float kPercent = 0.01f;
}  // namespace

bool read_fighting_data(assets::IgdStream s, FightingData& out, LoadLog& log) {
  std::string line;
  if (!s.get_string(line, 0x400)) {
    log.error("FLTensionArrow.cpp:0x123", "FIGHTINGDATA.TXT header missing");
    log.line("FightingData.txt Read ERROR!!");
  }
  out.header = line;
  if (!s.get_string(line, 0x400)) {
    log.error("FLTensionArrow.cpp:0x12A", "FIGHTINGDATA.TXT value line missing");
    log.line("FightingData.txt Read ERROR!!");
    return true;  // the original returns 1 here
  }
  StrTok t(line);
  auto plain = [&] { return static_cast<float>(atof_tok(t.next(kTab))); };
  // x87: atof's double times the float constant widened, then rounded once to float.
  auto pct = [&] {
    return static_cast<float>(atof_tok(t.next(kTab)) * static_cast<double>(kPercent));
  };
  out.reply_keyboard = plain();
  out.reply_mouse = plain();
  out.opposition = plain();
  out.left = plain();
  out.right = plain();
  out.w_fish_speed = pct();
  out.w_heal = pct();
  out.heal1 = pct();
  out.heal2 = pct();
  out.heal3 = pct();
  out.pp2 = pct();
  out.pp3 = pct();
  out.reply_speed2 = plain();
  out.reply_speed3 = plain();
  out.max_opposition = plain();
  out.min_opposition = plain();
  out.right_x = plain();
  return true;
}

bool load_fighting_data(const assets::Vfs& vfs, FightingData& out, LoadLog& log) {
  assets::IgdStream s;
  std::string error;
  if (!vfs.open(assets::ArchiveId::Interface, "FIGHTINGDATA.TXT", s, error)) {
    log.error("FLTensionArrow.cpp:0x11A", "FIGHTINGDATA.TXT: " + error);
    log.line("FIGHTINGDATA.TXT - File Open FAILED!");  // with the name
    return false;
  }
  return read_fighting_data(std::move(s), out, log);
}

}  // namespace fc::data
