// Screen-space sprite effects of the fight (FL_SFX\FLSpriteEffect.cpp), phase G4b.
//
// MainGame plays EFFECT.FOB row `id` (record): FIGHTING (0x0A, the strike
// reply), WIN (0x0C, a catch), LOSE (0x0D, the fish got away), STEAL (0x18, the rod broke),
// FIG_CRI (0x19), F_CRI_NUM* (0x10..0x12, 0x24..0x27), COMBO / COMBO_NUM_* (0x2C..0x2F),
// M_GREAT / M_GOOD / M_BAD (0x30..0x32, the strike grade). The fight's are all screen-space I2E
// files: the quad of each frame is drawn as given (second branch; the
// "centred " variant is only for EFFECT, the fish-god effects),
// FVF 0x104, triangle strip, TFACTOR alpha = frame alpha << 24, alpha test NOTEQUAL 0
// A frame lasts its ms (timed with QPC in the original; frame time
// here, A-G4B-05); after the last frame the effect ends unless it loops. Playing an id that is
// still running restarts it (reuses the effect object of that id).
// World-space effects (the avatar's level-up, buffs) belong to X1: play() returns false for them.
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "engine/assets/i2e.h"
#include "engine/render/texture.h"

struct ID3D11Device;

namespace fc::assets {
class Vfs;
}
namespace fc::data {
struct EffectTable;
}
namespace fc::render {
class FfpDevice;
}

namespace fc::ui::fight {

// FIX6: the digit effects. then sets the effect's atlas cell (grid mode via
// cell builds the uvs of cell i: column i % columns,
// row i / columns) and hides a leading zero
//   (EFFECT 0x0E..0x12, 0x24..0x27) from ftol(arrow), the critical's damage:
//     0x0E tens (hidden at 0), 0x0F / 0x12 / 0x27 ones, 0x10 hundreds of v % 1000 (hidden at 0),
//     0x11 / 0x26 tens of v % 100, 0x24 thousands (hidden at 0), 0x25 hundreds of v % 1000;
//   (EFFECT 0x2D..0x2F) from the combo count (combo): 0x2D the first digit of 1, 2
//     or 3 digits, 0x2E the second of 2 / 3 digits (the ones of 2), 0x2F the ones.
struct EffectCell {
  int cell = -1;        // -1: the frame's own uvs
  bool hidden = false;
};
EffectCell digit_cell(int id, int value);

class SpriteEffects {
 public:
  void init(ID3D11Device* device, const assets::Vfs* vfs, const data::EffectTable* table);
  // False (and a log line in `why`) for world-space or unknown ids.
  bool play(int id, std::string* why = nullptr, EffectCell cell = {});
  void update(float dt);  // per effect
  void draw(render::FfpDevice& dev) const;  // per effect (MainGame render after the tension HUD)
  void clear() { active_.clear(); }
  // id > 0 ends that effect; 0 ends rows 0x19..0x1B, 0x21, 0x22 (the critical /
  // fish skill effects); -1 ends rows 0x19..0x22. Returns how many ended.
  int stop(int id);

  // Probes
  std::vector<int> active_ids() const;
  int frame_of(int id) const;  // -1 when not playing

 private:
  struct Loaded {
    int id = -1;
    assets::I2eFile file;
    render::Texture texture;
    bool valid = false;
  };
  struct Active {
    const Loaded* fx = nullptr;
    int frame = 0;
    float t = 0;
    EffectCell cell;
  };
  const Loaded* load(int id, std::string* why);

  ID3D11Device* device_ = nullptr;
  const assets::Vfs* vfs_ = nullptr;
  const data::EffectTable* table_ = nullptr;
  std::vector<std::unique_ptr<Loaded>> cache_;
  std::vector<Active> active_;
};

}  // namespace fc::ui::fight
