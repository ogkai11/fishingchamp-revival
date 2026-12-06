// FIGHTINGDATA.TXT (Interface.IGD): the 17 fight-tuning values of the tension HUD.
//
// with the Interface archive and "FIGHTINGDATA.TXT"
// stores them on the FLTensionArrow object. Line 1 is a header, line 2 holds the
// values, split with strtok(line, "\t") and converted with atof. Columns 6..12 are multiplied by
// 0.01f (then float): stored = (float)(atof * (double)0.01f).
// A missing first line is logged and ignored; a missing second line logs
// "FightingData.txt Read ERROR!!" and returns success with every value left untouched (zero).
#pragma once

#include <array>
#include <string>

#include "engine/assets/igd_stream.h"
#include "fl_data/load_log.h"

namespace fc::assets {
class Vfs;
}

namespace fc::data {

struct FightingData {
  float reply_keyboard = 0;   // Reply_Kebord (reel turn speed, keys) R02 §5.5
  float reply_mouse = 0;      // Reply_Mouse (reel turn per mouse unit)
  float opposition = 0;       // Opposition
  float left = 0;             // Left
  float right = 0;            // Right
  float w_fish_speed = 0;     // W-FishSpeed x0.01
  float w_heal = 0;           // W-Heal x0.01
  float heal1 = 0;            // 1-Heal x0.01
  float heal2 = 0;            // 2-Heal x0.01
  float heal3 = 0;            // 3-Heal x0.01
  float pp2 = 0;              // 2-PP x0.01
  float pp3 = 0;              // 3-PP x0.01
  float reply_speed2 = 0;     // 2-ReplySpeed
  float reply_speed3 = 0;     // 3-ReplySpeed
  float max_opposition = 0;   // Max_Opposition
  float min_opposition = 0;   // Min_Opposition
  float right_x = 0;          // Right_X

  std::string header;         // the first line, for tools

  // All 17 in file order.
  std::array<float, 17> values() const {
    return {reply_keyboard, reply_mouse, opposition, left, right, w_fish_speed, w_heal,
            heal1, heal2, heal3, pp2, pp3, reply_speed2, reply_speed3, max_opposition,
            min_opposition, right_x};
  }
};

inline constexpr std::array<const char*, 17> kFightingColumns = {
    "Reply_Kebord", "Reply_Mouse", "Opposition", "Left", "Right", "W-FishSpeed", "W-Heal",
    "1-Heal", "2-Heal", "3-Heal", "2-PP", "3-PP", "2-ReplySpeed", "3-ReplySpeed",
    "Max_Opposition", "Min_Opposition", "Right_X"};

bool read_fighting_data(assets::IgdStream s, FightingData& out, LoadLog& log);
bool load_fighting_data(const assets::Vfs& vfs, FightingData& out, LoadLog& log);

}  // namespace fc::data
