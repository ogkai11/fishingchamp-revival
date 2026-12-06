// The per-fight parameter table built from StrikeFishReply (R02 §5.5).
//
// StrikeFishReply handler: 50 slots (200-byte pointer array at arrow
// "tension system ") of 5 ints, every slot identical, each value stored as v*100>>2.
// The handler reads p0..p3 as u16 (zero-extended) and p4 as i16 (sign-extended).
// Uses (code, this lane):
//   slot[0] pull per correct reel turn: gain = ftol(slot0) (+ turn bonus)
//   slot[1] fish-turn chance: rand()%100 < STORED slot1*4/200 = p1/2 % after a hit
//   slot[2], slot[3] turn bonus = slot2 * (slot3 * 0.01), added to the next gain
//   slot[4] line HP: every 0.1 s in the danger zone HP -= 1; 0 -> fight lost (0x0043B8xx); it also
//           replaces the player's HP from the first danger tick on.
#pragma once

#include <array>
#include <cstdint>

#include "fl_objects/fishing/orig_math.h"

namespace fc::tension {

struct FightTable {
  static constexpr int kSlots = 50;
  std::array<std::array<std::int32_t, 5>, kSlots> stored{};  // obfuscated values
  bool valid = false;

  // (the fill loop). Raw reply fields as they sit in the message.
  void build(std::uint16_t p0, std::uint16_t p1, std::uint16_t p2, std::uint16_t p3, std::int16_t p4) {
    using fishing::orig::obfuscate;
    for (auto& s : stored) {
      s[0] = obfuscate(static_cast<std::int32_t>(p0));
      s[1] = obfuscate(static_cast<std::int32_t>(p1));
      s[2] = obfuscate(static_cast<std::int32_t>(p2));
      s[3] = obfuscate(static_cast<std::int32_t>(p3));
      s[4] = obfuscate(static_cast<std::int32_t>(p4));
    }
    valid = true;
  }
  std::int32_t real(int slot, int field) const {
    return fishing::orig::deobfuscate(stored[static_cast<std::size_t>(slot)][static_cast<std::size_t>(field)]);
  }
  void set_real(int slot, int field, std::int32_t v) {
    stored[static_cast<std::size_t>(slot)][static_cast<std::size_t>(field)] = fishing::orig::obfuscate(v);
  }
};

}  // namespace fc::tension
