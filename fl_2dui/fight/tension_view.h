// The drawing half of FLTensionSystem (the fight dial in the middle of the screen), phase G4b.
// GCORE (fl_objects/tension) ports the logic; this file ports what the original builds and draws
// from it: the screen quads of the six parts, their render states, and the combo sparks.
//
// (FL_OBJECTS\FLTension*.cpp, FLFishFaceAni.cpp): every part derives from a 2D sprite base
// (ctor, size/centre, quad build, draw).
// With (the default) the quad is pre-transformed (FVF 0x104 XYZRHW|TEX1, 24-byte
// vertices: (x, y+h) uv(0,1), (x, y) uv(0,0), (x+w, y) uv(1,0), (x+w, y+h) uv(1,1), z 0, rhw 1),
// drawn as a 2-triangle fan with alpha blending (SRCALPHA / INVSRCALPHA), ALPHAOP MODULATE
// (CURRENT, TEXTURE), clamped sampling, lighting off. The system's render draws, when
// visible: Status, Bar, Round
//
//   Status  TB_BASE_000 (128x256, the RIGHT half of the dial): the base quad at [x, x+w] and a
//           mirrored copy at [x-w, x] (x - w, u swapped), CULLMODE none.
//   Bar     TB_CONTROL_LINE (1x1): four lines 276..749 at y 112-114 / 116-118 / 110-112 /
//           118-120 with TFACTOR alpha 100/100/50/50 (after the first
//           Animate), then the base line 276..749 x 114..116.
//   Round   TB_ROUND_000 (the green arc): the top-left quarter [384,512]x[256,384]; every reel
//           step of the keyboard scheme turns three local corners (-128,0), (-128,-128),
//           (0,-128) about the centre (512,384) IN PLACE (with), so
//           the arc turns with the reel; FightingReset rebuilds the unturned quad but
//           keeps the turned corners for the next step.
//   Arrow TB_ARR_000 / 001 (by the fish's side): 45x45 at the arrow HUD position.
//   Face TB_FISH_000..007 and the mood images 008..015 that loads for
//           the fish skills / the critical hit (FIX6; all sixteen are loaded once here): x, y = the centre position for
//           its size except on the 0.033 s wobble frames (table).
//   Combo   TB_COMBO_000 (the yellow ring) shrinking on the arrow over a pull pattern:
//           size = 128 - (p + 0.1) * 83, x/y = arrow - (1 - (p + 0.1)) * 42 (p = the
//           pattern progress, arrow). A combo (from FlCFightingCombo) launches a
//           spark: the arrow quad with TB_COMBO_001 flying 1 s on a cubic Bezier from
//           the ring to (100 + 1.5 * user gee, 85) (control points by screen quarter),
//           a 64x64 burst TB_COMBO_002..004 at (target x, 100) from 0.9 s, and at 1 s
//           the user gee gauge of FlCFightingContol grows by 2/3/4/5.
// Order inside a frame: Generate (quads from the state of the last Animate) then
// Animate; the snapshot taken before FishingCore::update is that Generate input.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "engine/render/texture.h"

struct ID3D11Device;

namespace fc::assets {
class Vfs;
}
namespace fc::render {
class FfpDevice;
}

namespace fc::ui::fight {

// The tension-system state the drawing reads (filled from fishing::FishingCore by the MainGame
// glue; plain values so fl_2dui does not depend on the fishing library).
struct TensionSnapshot {
  bool running = false;          // avatar: Generate/Animate run this frame
  bool enabled = false;
  bool visible = false;
  bool status_enabled = false, status_visible = false;
  int status_pulse = 0;
  float status_wobble_t = 0;
  int status_wobble_frame = 0;
  float status_w = 128, status_h = 256;
  bool bar_enabled = false, bar_visible = false;
  bool round_enabled = false, round_visible = false;
  bool arrow_active = false, arrow_visible = false;
  float arrow_x = 0, arrow_y = 0;  // (HUD position)
  int arrow_side = 0;            // TB_ARR_00(side != 0)
  float arrow_progress = 0;      // pattern progress (system)
  bool face_enabled = false, face_visible = false;
  int face_sprite = 0;           // TB_FISH index (absolute: moods 4..7 add their first image)
  int face_zoom = 0;
  float face_wobble_t = 0;
  int face_wobble_frame = 0;
  float face_w = 184, face_h = 184;
  bool combo_enabled = false, combo_visible = false;
  float user_gee = 0;            // FlCFightingContol (combo)
};

// What a frame's Animate produced for the rest of the fight UI.
struct TensionViewEvents {
  std::vector<float> gee_arrivals;  // sparks that arrived: on FlCFightingContol
  bool combo_text = false;          // a spark was launched: FlCFightingCombo
  int combo_quarter = 0;            //   quarter 1..4 of the ring
  float combo_text_x = 0, combo_text_y = 0;  //   (ring x, ring y - 25)
};

class TensionView {
 public:
  TensionView();
  // Loads the TB_* images of Interface.IGD (with the Interface archive). Missing images
  // are logged into `warnings` and their part draws nothing (the original's Init would fail).
  bool create(ID3D11Device* device, const assets::Vfs& vfs, std::vector<std::string>& warnings);
  bool ready() const { return created_; }

  // Generate (vertex building of every enabled part) from the snapshot.
  void generate(const TensionSnapshot& s);
  // the drawing side Animate: the round knob turn of this frame (the keyboard
  // scheme's reel step), the bar's draw flags, the sparks.
  TensionViewEvents animate(float dt, double knob_step);
  // a combo of `count` (FlCFightingCombo): the next
  // Generate launches a spark worth 2/3/4/5 gee.
  void combo(int count);
  // (FightingReset of the round): the unturned quarter again.
  void reset_round();
  void draw(render::FfpDevice& dev) const;

  // Probes / tests.
  struct Vertex {
    float x, y, z, rhw, u, v;
  };
  using Quad = std::array<Vertex, 4>;
  const Quad& status_quad() const { return status_; }
  const Quad& status_mirror() const { return status_mirror_; }
  const Quad& round_quad() const { return round_; }
  const Quad& arrow_quad() const { return arrow_; }
  const Quad& face_quad() const { return face_; }
  const Quad& combo_quad() const { return combo_ring_; }
  std::size_t sparks() const { return sparks_.size(); }
  std::size_t bursts() const { return bursts_.size(); }
  bool visible() const { return snap_.visible; }

 private:
  struct Spark {      // 0xB8-byte record of list
    Quad q{};          // four vertices (a copy of the arrow quad)
    bool burst = true; // the burst at 0.9 s is still to come
    float t = 0;
    float pos_x = 0, pos_y = 0;
    std::array<std::array<float, 2>, 4> p{};  // control points (z = 0)
    float gee = 2;
  };
  struct Burst {
    Quad q{};
    int frame = 2;     // TB_COMBO_%03d
    float t = 0;
  };
  static Quad build(float x, float y, float w, float h);
  void draw_base(render::FfpDevice& dev, const Quad& q, const render::Texture* tex) const;

  bool created_ = false;
  render::Texture base_, line_, round_tex_;
  std::array<render::Texture, 2> arr_{};
  std::array<render::Texture, 16> fish_{};
  std::array<render::Texture, 5> combo_tex_{};
  int arr_count_ = 0, fish_count_ = 0, combo_count_ = 0;

  TensionSnapshot snap_;
  Quad status_{}, status_mirror_{}, bar_base_{}, round_{}, arrow_{}, face_{}, combo_ring_{};
  std::array<Quad, 4> bar_lines_{};
  std::array<int, 4> bar_alpha_{100, 100, 50, 50};
  bool bar_flags_ = false;  // set by the bar's Animate
  // Round: the turned local corners and whether the quad shows them.
  std::array<std::array<float, 2>, 3> round_local_{{{-128.0f, 0.0f}, {-128.0f, -128.0f}, {0.0f, -128.0f}}};
  bool round_built_ = false;
  // Combo
  bool combo_hit_ = false;
  int combo_count_hits_ = 0;
  float combo_gee_ = 2;
  float combo_x_ = 0, combo_y_ = 0, combo_size_ = 128;
  int target_x_ = 100, target_y_ = 85;
  std::vector<Spark> sparks_;
  std::vector<Burst> bursts_;
  TensionViewEvents pending_;
};

}  // namespace fc::ui::fight
