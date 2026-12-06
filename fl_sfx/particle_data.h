// FLParticleData (FL_DATA, phase X1 consumer of A6): the fight and cooker particle definitions
// and their textures, loaded once from Effect.IGD.
//
// LoadFight: FIGHTPTC000..013.PTC (format) into 0xB0-byte records; the
//      texture name is read (and the texture loaded) only for records 0 and 10..13.
// the fight texture getter: 10, 11, 12, 13
//      anything else -> +4 (record 0's texture, "FightPtc_8.bmp"): five LeTexture objects of
//      0x348 bytes. Records 1..9 therefore draw with FIGHTPTC000's texture.
// LoadCooker: COOKER000..002.PTC, texture read for all three; returns
//      texture i (+4 + i * 0x348).
// Every texture is _strupr'ed and loaded from the same archive (Effect.IGD).
#pragma once

#include <array>
#include <string>
#include <vector>

#include "engine/assets/ptc.h"
#include "engine/render/texture.h"

struct ID3D11Device;

namespace fc::assets {
class Vfs;
}

namespace fc::sfx {

class ParticleData {
 public:
  // Loads every record and texture. A missing file or texture is logged with the original's
  // line and recorded in warnings(); the record stays empty (count 0, not drawable).
  bool load(ID3D11Device* device, const assets::Vfs& vfs);

  const assets::PtcDef& fight(int i) const { return fight_[static_cast<std::size_t>(clamp_fight(i))]; }
  const assets::PtcDef& cooker(int i) const { return cooker_[static_cast<std::size_t>(i < 0 ? 0 : i > 2 ? 2 : i)]; }
  // (see above); nullptr when that texture did not load.
  const render::Texture* fight_texture(int i) const;
  // The fight texture whose record carries this texture name (FIGHTPTC001..009 name record 0's
  // FightPtc_8.bmp, which also gives them): for systems simulated elsewhere (G4c).
  const render::Texture* fight_texture_named(const std::string& name) const;
  const render::Texture* cooker_texture(int i) const;
  const std::vector<std::string>& warnings() const { return warnings_; }
  bool loaded() const { return loaded_; }

  static int clamp_fight(int i) { return i < 0 ? 0 : i >= assets::kFightPtcCount ? assets::kFightPtcCount - 1 : i; }

 private:
  std::array<assets::PtcDef, assets::kFightPtcCount> fight_{};
  std::array<assets::PtcDef, assets::kCookerPtcCount> cooker_{};
  std::array<render::Texture, 5> fight_tex_;   // records 0, 10, 11, 12, 13
  std::array<bool, 5> fight_tex_ok_{};
  std::array<render::Texture, 3> cooker_tex_;
  std::array<bool, 3> cooker_tex_ok_{};
  std::vector<std::string> warnings_;
  bool loaded_ = false;
};

}  // namespace fc::sfx
