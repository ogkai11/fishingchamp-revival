// The 3D side of the local avatar's fishing (phase G4a): the cork and bait models, the cast cursor,
// the fishing line, the CKWAVE splash ring and the aim / cast frames. FishingCore (GCORE) decides
// what happens; this class draws it the way FLBaseAvatar / FLMyAvatar do.
//
// Original (FishingChamp.exe, docs/fishing.md "G4a"):
//   FLMyAvatar CastingPt.i3d ("%sCastingPt.i3d", clip "Cursor", loop, hidden)
//   FLBaseAvatar bait model (category 10, Models\Item\Bait\<ITEM model>),
//                cork model (category 11, Models\Item\Cork\<ITEM model> with the
//                clips of Cork_Ani_(n-1), n = CORK.FOB pair[key byte 2 - 1].first; clip "Cork_000"),
//   rod tip p0 = FL rod node(Dum_rod_01) x rod matrix; line modes 0..2:
//   bait world = FL rod node(Dum_bait) x bag matrix; p2 = bait (or bag) position;
//               mode 1: bait below y -0.2 ticks the CKWAVE; modes 1/2 at night (21.5..24, 0..5.25)
//               without a chemilight hide the cork; mode 2: p2 = the cork's world position
//   cork advances while its clip plays; cork world = FL rod node(Dum_cork) x
//               p1 = cork position (no cork: p1 = p0)
//   line vertices p0, p1, p2 (diffuse 0xFFFFFFFF)
//   line draw: WORLD = I, LIGHTING 1, no blend, no texture, FVF 0x42, LINESTRIP x 2
//   avatar draw: ... rod, then while seated cork, bait, line
//   late pass (after the water, MainGame): the cursor while seated
//               in line mode 0 (LIGHTING 0, alpha SELECTARG1 TEXTURE), then CKWAVE
//   aim: frame x RotY(+-dx * 0.00305) at the clamp;
//               cursor = seated position + frame row 2 * 8
//   aim == 0: cursor = seated position + forward * 8
//   cast point = the cursor's world position (x, z), y = -0.2
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "engine/render/ffp_state.h"
#include "engine/render/model.h"
#include "engine/render/texture.h"
#include "fl_objects/le3d_math.h"

struct ID3D11Device;

namespace fc::assets {
class Vfs;
}
namespace fc::render {
class FfpDevice;
class TextureCache;
}  // namespace fc::render

namespace fc::data {
struct FishRecord;
}
namespace fc::sfx {
class ParticleSystem;
}

namespace fc::objects {

class AvatarModelMng;
class BaseAvatar;
class FishModel;
class FishSwim;
struct SwimFish;

// ---------------------------------------------------------------- pure helpers (unit-tested)

inline constexpr float kCastDistance = 8.0f;       // FLMyAvatar
inline constexpr float kTurnBackSpeed = 0.26f;
inline constexpr float kWaveY = -0.197f;            // 0xBE49BA5E
inline constexpr float kWaveSize = 0.37f;
inline constexpr int kWaveFrames = 10;              // CKWAVE000..009
inline constexpr float kWaveFps = 10.0f;
inline constexpr float kBaitSplashY = -0.2f;
inline constexpr float kFishLineY = -0.4f;
inline constexpr float kFishRise = 0.52f;

Vec3 forward_of(const render::Matrix& m);  // -(row 2)
// the aim frame at seat-down: identity with row 2 = the seated forward.
render::Matrix aim_frame_seated(const render::Matrix& seated);
// (D3DXMatrixRotationY) applied as F = F x RotY(step).
void aim_frame_rotate(render::Matrix& frame, float step);
// F = seated, row 2 = forward, then turned by `angle` about its up axis.
render::Matrix aim_frame_clamped(const render::Matrix& seated, float angle);
// tail: seated position + F.row2 * 8.
Vec3 aim_cursor_point(const render::Matrix& seated, const render::Matrix& frame);
// seated position + forward * 8.
Vec3 aim_cursor_reset_point(const render::Matrix& seated);
// turn `world` about its up axis so that its forward points at `p` (xz plane).
void turn_to_point(render::Matrix& world, const Vec3& p);
// turn `world` back towards `seated`'s forward by at most dt * 0.26 rad.
void turn_back_step(render::Matrix& world, const render::Matrix& seated, float dt);
// night test: 21.5 <= h <= 24 or 0 <= h < 5.25.
bool night_hour(float game_hour);

// The FL_SFX CKWAVE ring without its textures.
struct CkWave {
  int frame = 0;
  bool active = false;
  bool done = false;
  float size = 0.0f;      // half size
  float t = 0.0f;
  struct Vertex {
    float x, y, z, u, v;  // FVF 0x102 (XYZ | TEX1), stride 0x14
  };
  std::array<Vertex, 4> quad{};

  void begin(float half_size);
  void place(float x, float z);
  bool tick(float dt);
  void end() { active = done = false; }
  bool visible() const { return active && !done; }
};

// The three line points per mode (switch); `fish` is used by modes 3..4 (G4b).
struct LinePoints {
  Vec3 p0, p1, p2;
};

// ---------------------------------------------------------------- the visuals

class FishingVisuals {
 public:
  struct Init {
    ID3D11Device* device = nullptr;
    render::TextureCache* textures = nullptr;
    const assets::Vfs* vfs = nullptr;
    AvatarModelMng* models = nullptr;
  };
  FishingVisuals();
  ~FishingVisuals();

  // (cursor), (CKWAVE textures, loaded once here), (line).
  // Failures are logged like the original and leave that part out; returns false only when the
  // device is missing.
  bool create(const Init& init, std::string& error);

  // equip the float / bait of ITEM row `item_index` (-1 = none).
  // `seated` = FLBaseAvatar (the new model is shown only while seated).
  void wear_float(int item_index, bool seated);
  void wear_bait(int item_index, bool seated);
  int cork_row() const { return cork_row_; }      // (1-based CORK.FOB row; 0 = none)
  render::ModelInstance* cork() const { return cork_.get(); }
  render::ModelInstance* bait() const { return bait_.get(); }
  render::ModelInstance* cursor() const { return cursor_.get(); }

  // ---- what the fishing events ask (MainGameProc::drain_events)
  void set_visibility(int bits, BaseAvatar* body);  // bit0 bag, bit1 cork, bit2 bait, bit3 line
  void show_cursor(bool on);
  void wave_begin(float half_size, float x, float z);
  void wave_end() { wave_.end(); }
  const CkWave& wave() const { return wave_; }
  bool line_visible() const { return line_on_; }   // FLFishLine +0
  const LinePoints& line() const { return line_; }

  // ---- aim (FLMyAvatar)
  void seat(const render::Matrix& seated);           // frame = forward, cursor reset
  void aim_turn(const render::Matrix& seated, float step, bool absolute);
  void cursor_reset(const render::Matrix& seated, float aim_angle);
  Vec3 cursor_point() const { return cursor_point_; }  // cast point source

  // ---- per frame
  // the cursor advances only in line mode 0.
  void advance_cursor(float dt, int line_mode);
  // (the rod / line part) after BaseAvatar::animate: cork and bait placement,
  // cork clip advance, CKWAVE tick, the line points; modes 3/4 run the hooked fish (G4b).
  // FLFish's update runs first: the swim of the hooked fish (G4c,
  // `fish_swim.h`); `wall_time` = time(NULL) of its srand (A-G4A-04).
  void update(float dt, const BaseAvatar& body, int line_mode, float game_hour, bool has_chemilight,
              std::uint32_t wall_time = 0);
  // FLFish position: the cork's while the cork line runs
  // then in line modes 3/4 risen to the water line -0.4 at 0.26 per second
  // the line's p1 = p2 = this (case 3/4). From the hook on (FLFish
  // state) its x / z swim (G4c, `FishSwim`). The hooked state loads no model: the
  // original draws the fish only from S8 on (state 2, `fish_lift`, FIX3).
  const Vec3& fish_position() const { return fish_; }
  // (the bite): the swim frame at the cast point.
  void set_fish_frame(const render::Matrix& avatar_world, const Vec3& cast_point);
  // (FishingCore kFishState a = 0 / 1 / 2): 1 enters
  // the hooked state unless it runs, another value leaves it.
  void fish_state(int state, const SwimFish& fish, std::uint32_t wall_time);
  const FishSwim* swim() const { return swim_.get(); }
  int fish_state_now() const { return fish_state_; }  // FLFish's current state list (0 / 1 / 2)

  // FIX3: the caught fish in the hand (FLFish, fish_model.h). hold data
  // by lift group, then (state 2; enter loads the model) unless
  // state 2 already runs.
  struct FishLift {
    int group = 0;                         // FLFish
    int fish_id = -1;
    float size = 0.0f;
    const data::FishRecord* rec = nullptr;  // FISH row (mesh)
    render::Matrix avatar_world;
    render::Matrix seated_world;
    bool main_game = true;                 // FLApp
    // FLOtherAvatar's S8 enter: group 1 sets no direction (stays as it was) and
    // group 5 takes group 4's branch; the same result for group 5.
    bool other_avatar = false;
  };
  void fish_lift(const FishLift& lift);
  // (S8 exit for fish 0x5E): clip "005" once, then unloads.
  void fish_lift_play_once();
  const FishModel& fish_model() const { return *fish_model_; }
  int lift_group() const { return lift_group_; }
  // The live FIGHTPTC burst of the hooked fish (FLFish while), null when none runs.
  // X1 draws it (after the FGTWAVE rings); G4c only
  // simulates it (A-G4C-02).
  const sfx::ParticleSystem* fight_particles() const;
  // Sets it when no cork line has placed it yet (an avatar adopted mid-fight).
  void seed_fish_position(const Vec3& p) {
    if (!fish_set_) fish_ = p;
    fish_set_ = true;
  }

  // ---- render
  void draw(render::FfpDevice& dev, bool seated) const;                    // seated part
  void draw_late(render::FfpDevice& dev, bool seated, int line_mode) const;

 private:
  void draw_line(render::FfpDevice& dev) const;
  // with the given frame textures (CKWAVE / FGTWAVE).
  void draw_wave(render::FfpDevice& dev, const CkWave& w, const std::array<render::Texture, kWaveFrames>& tex,
                 const std::array<bool, kWaveFrames>& ok) const;

  Init init_;
  std::unique_ptr<render::ModelInstance> cursor_;
  std::unique_ptr<render::ModelInstance> cork_;
  std::unique_ptr<render::ModelInstance> bait_;
  int cork_row_ = 0;
  int bait_row_ = -1;
  render::Matrix aim_frame_;
  Vec3 cursor_point_;                               // cursor world translation
  render::Matrix cork_m_, bait_m_;
  LinePoints line_;
  bool line_on_ = false;                            // FLFishLine +0
  Vec3 fish_;                                       // FLFish matrix translation
  bool fish_set_ = false;
  CkWave wave_;
  std::array<render::Texture, kWaveFrames> wave_tex_;
  std::array<bool, kWaveFrames> wave_tex_ok_{};
  // G4c: FLFish's hooked state: the swim, its FGTWAVE rings and FIGHTPTC records.
  std::unique_ptr<FishSwim> swim_;
  // FIX3: FLFish's state list and model; avatar.
  int fish_state_ = 0;
  std::unique_ptr<FishModel> fish_model_;
  int lift_group_ = 0;
  std::array<render::Texture, kWaveFrames> fgt_tex_;  // FGTWAVE000..009
  std::array<bool, kWaveFrames> fgt_tex_ok_{};
};

}  // namespace fc::objects
