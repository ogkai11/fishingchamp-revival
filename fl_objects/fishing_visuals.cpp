#include "fl_objects/fishing_visuals.h"

#include <cmath>
#include <format>

#include "engine/assets/vfs.h"
#include "engine/core/log.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "fl_objects/avatar_model_mng.h"
#include "engine/assets/ptc.h"
#include "fl_objects/base_avatar.h"
#include "fl_objects/fish_model.h"
#include "fl_objects/fish_swim.h"
#include "fl_objects/my_avatar.h"
#include "fl_objects/scene_texture.h"

namespace fc::objects {
namespace {

using namespace render::d3d9;

constexpr const char* kCursorFile = "Models\\Item\\Etc\\CastingPt.i3d";  // (Etc dir)
constexpr const char* kCursorClip = "Cursor";
constexpr const char* kCorkDir = "Models\\Item\\Cork\\";
constexpr const char* kBaitDir = "Models\\Item\\Bait\\";                 // [I: folder of the ITEM names]
constexpr const char* kCorkFirstClip = "Cork_000";

Vec3 row(const render::Matrix& m, int r) { return {m.m[r][0], m.m[r][1], m.m[r][2]}; }
Vec3 translation(const render::Matrix& m) { return row(m, 3); }

struct LineVertex {  // FVF 0x42 (XYZ | DIFFUSE), stride 0x10
  float x, y, z;
  std::uint32_t color;
};

}  // namespace

// ---------------------------------------------------------------- helpers

Vec3 forward_of(const render::Matrix& m) {
  const Vec3 z = row(m, 2);
  return {-z.x, -z.y, -z.z};
}

render::Matrix aim_frame_seated(const render::Matrix& seated) {
  render::Matrix f;
  const Vec3 fwd = forward_of(seated);
  f.m[2][0] = fwd.x;  // row 2 = -(row 2), w = 0
  f.m[2][1] = fwd.y;
  f.m[2][2] = fwd.z;
  f.m[2][3] = 0.0f;
  return f;
}

void aim_frame_rotate(render::Matrix& frame, float step) { frame = frame * rotation_y(step); }

render::Matrix aim_frame_clamped(const render::Matrix& seated, float angle) {
  render::Matrix f = seated;
  const Vec3 fwd = forward_of(seated);
  f.m[2][0] = fwd.x;
  f.m[2][1] = fwd.y;
  f.m[2][2] = fwd.z;
  f.m[2][3] = 0.0f;
  MyAvatar::rotate_about_up(f, angle);
  return f;
}

Vec3 aim_cursor_point(const render::Matrix& seated, const render::Matrix& frame) {
  return translation(seated) + row(frame, 2) * kCastDistance;
}

Vec3 aim_cursor_reset_point(const render::Matrix& seated) {
  return translation(seated) + forward_of(seated) * kCastDistance;
}

void turn_to_point(render::Matrix& world, const Vec3& p) {
  const Vec3 f = forward_of(world);
  Vec3 d = p - translation(world);
  d.y = 0.0f;
  d = normalize(d);
  const float c = dot(d, f);
  const float angle = c <= 1.0f ? std::acos(c) : 0.0f;  // (_CIacos)
  const float s = d.x * f.z - d.z * f.x;
  if (0.0f < s) MyAvatar::rotate_about_up(world, angle);
  else if (s != 0.0f) MyAvatar::rotate_about_up(world, -angle);
}

void turn_back_step(render::Matrix& world, const render::Matrix& seated, float dt) {
  const Vec3 f = forward_of(world);
  Vec3 g = forward_of(seated);
  g.y = 0.0f;
  g = normalize(g);
  const float c = dot(g, f);
  if (!(c <= 1.0f)) return;
  const float a = std::acos(c);
  if (!(a <= -0.0001f || 0.0001f <= a)) return;
  const float s = g.x * f.z - g.z * f.x;
  float step = dt * kTurnBackSpeed;
  if (!(step <= a)) step = a;
  if (0.0001f < s) MyAvatar::rotate_about_up(world, step);
  else if (s != 0.0f) MyAvatar::rotate_about_up(world, -step);
}

bool night_hour(float h) { return (21.5f <= h && h <= 24.0f) || (0.0f <= h && h < 5.25f); }

void CkWave::begin(float half_size) {
  frame = 0;
  active = done = false;
  t = 0.0f;
  size = half_size;
}

void CkWave::place(float x, float z) {
  quad[0] = {x - size, kWaveY, z - size, 0.0f, 1.0f};
  quad[1] = {x - size, kWaveY, z + size, 0.0f, 0.0f};
  quad[2] = {x + size, kWaveY, z - size, 1.0f, 1.0f};
  quad[3] = {x + size, kWaveY, z + size, 1.0f, 0.0f};
}

bool CkWave::tick(float dt) {
  if (done) return false;
  active = true;
  t = dt + t;
  frame = static_cast<int>(t * kWaveFps);  // ftol
  if (kWaveFrames - 1 < frame) {
    done = true;
    return false;
  }
  return true;
}

// ---------------------------------------------------------------- FishingVisuals

FishingVisuals::FishingVisuals() : swim_(std::make_unique<FishSwim>()), fish_model_(std::make_unique<FishModel>()) {}
FishingVisuals::~FishingVisuals() = default;

bool FishingVisuals::create(const Init& init, std::string& error) {
  init_ = init;
  if (!init.device || !init.models || !init.vfs) {
    error = "FishingVisuals: no device";
    return false;
  }
  // CastingPt.i3d, clip "Cursor" looping, hidden.
  std::string e;
  if (auto res = init.models->load_resource(kCursorFile, e)) {
    cursor_ = std::make_unique<render::ModelInstance>();
    if (cursor_->create(init.device, res, e)) {
      cursor_->set_animation(kCursorClip, true);
      cursor_->set_visible(false);
    } else {
      cursor_.reset();
    }
  }
  if (!cursor_) log::line("CastingPt.i3d Load Fail! " + e);
  // CKWAVE000..009.TGA from Effect.IGD (archive 1).
  for (int i = 0; i < kWaveFrames; ++i) {
    const std::string name = std::format("CKWAVE{:03d}.TGA", i);  // "%s%03d.TGA"
    wave_tex_ok_[static_cast<std::size_t>(i)] =
        load_archive_texture(init.device, *init.vfs, assets::ArchiveId::Effect, name, TexLoad::OneLevel,
                             wave_tex_[static_cast<std::size_t>(i)], e);
    if (!wave_tex_ok_[static_cast<std::size_t>(i)]) log::line("CKWAVE texture missing: " + e);
  }
  // G4c: FLFish's rings, FGTWAVE000..009 ("FGTWAVE%03d.TGA", Effect.IGD),
  // and the FIGHTPTC000..013 records ("FIGHTPTC%03d.PTC", Effect.IGD).
  for (int i = 0; i < kWaveFrames; ++i) {
    const std::string name = std::format("FGTWAVE{:03d}.TGA", i);
    fgt_tex_ok_[static_cast<std::size_t>(i)] =
        load_archive_texture(init.device, *init.vfs, assets::ArchiveId::Effect, name, TexLoad::OneLevel,
                             fgt_tex_[static_cast<std::size_t>(i)], e);
    if (!fgt_tex_ok_[static_cast<std::size_t>(i)]) log::line("FGTWAVE texture missing: " + e);
  }
  for (int i = 0; i < kFightPtcCount; ++i) {
    const std::string name = std::format("FIGHTPTC{:03d}.PTC", i);
    std::vector<std::uint8_t> bytes;
    assets::PtcDef def;
    if (init.vfs->read(assets::ArchiveId::Effect, name, bytes, e) && assets::parse_ptc(bytes, def, e)) {
      swim_->set_ptc_def(i, def);
    } else {
      log::line(name + " Load Fail! " + e);
    }
  }
  return true;
}

void FishingVisuals::wear_float(int item_index, bool seated) {
  cork_.reset();
  cork_row_ = 0;
  if (item_index < 0 || !init_.models) return;
  const auto& tables = init_.models->tables();
  if (static_cast<std::size_t>(item_index) >= tables.items.records.size()) return;
  const data::ItemRecord& item = tables.items.records[static_cast<std::size_t>(item_index)];
  cork_row_ = item.key[2];  // key byte 2
  // CORK.FOB pair .first = the Cork_Ani number (1-based).
  int anim = 0;
  const std::size_t pr = static_cast<std::size_t>(cork_row_ - 1);
  if (cork_row_ >= 1 && pr < tables.cork.pairs.size()) anim = static_cast<int>(tables.cork.pairs[pr][0]);
  std::string err;
  cork_ = init_.models->load_part(kCorkDir, item.model, 11, 1, anim, err);
  if (!cork_) {
    log::linef("{} - Get Model FAILED!", item.model);
    return;
  }
  cork_->set_visible(seated);
  if (!cork_->set_animation(kCorkFirstClip, false)) {
    log::linef("{} - Set 0 index Cork Animation FAILED!", item.model);
  }
}

void FishingVisuals::wear_bait(int item_index, bool seated) {
  bait_.reset();
  bait_row_ = item_index;
  if (item_index < 0 || !init_.models) return;
  const auto& tables = init_.models->tables();
  if (static_cast<std::size_t>(item_index) >= tables.items.records.size()) return;
  const data::ItemRecord& item = tables.items.records[static_cast<std::size_t>(item_index)];
  std::string err;
  bait_ = init_.models->load_part(kBaitDir, item.model, 10, 1, 0, err);
  if (!bait_) {
    log::linef("{} - Get Model FAILED!", item.model);
    return;
  }
  bait_->set_visible(seated);
}

void FishingVisuals::set_visibility(int bits, BaseAvatar* body) {
  if (body && body->bag()) body->bag()->set_visible((bits & 1) != 0);
  if (cork_) cork_->set_visible((bits & 2) != 0);
  if (bait_) bait_->set_visible((bits & 4) != 0);
  line_on_ = (bits & 8) != 0;
}

void FishingVisuals::show_cursor(bool on) {
  if (cursor_) cursor_->set_visible(on);
}

void FishingVisuals::wave_begin(float half_size, float x, float z) {
  wave_.begin(half_size);
  wave_.place(x, z);
}

void FishingVisuals::seat(const render::Matrix& seated) {
  aim_frame_ = aim_frame_seated(seated);
}

void FishingVisuals::aim_turn(const render::Matrix& seated, float v, bool absolute) {
  if (absolute) aim_frame_ = aim_frame_clamped(seated, v);
  else aim_frame_rotate(aim_frame_, v);
  // the cursor keeps its matrix, translation = the aim point.
  cursor_point_ = aim_cursor_point(seated, aim_frame_);
  if (cursor_) {
    render::Matrix m = cursor_->world();
    set_translation(m, cursor_point_);
    cursor_->set_world(m);
  }
}

void FishingVisuals::cursor_reset(const render::Matrix& seated, float aim_angle) {
  if (aim_angle != 0.0f) return;  // only while the aim angle is 0
  render::Matrix m = seated;
  cursor_point_ = aim_cursor_reset_point(seated);
  set_translation(m, cursor_point_);
  if (cursor_) cursor_->set_world(m);
}

void FishingVisuals::advance_cursor(float dt, int line_mode) {
  if (cursor_ && line_mode == 0) cursor_->advance_seconds(dt);
}

void FishingVisuals::update(float dt, const BaseAvatar& body, int line_mode, float game_hour,
                            bool has_chemilight, std::uint32_t wall_time) {
  // FLFish's update (the state's update) while seated;
  // in the hooked state moves the fish's x / z (G4c).
  if (swim_->active()) {
    const int rolls = swim_->rolls(), bursts = swim_->bursts();
    swim_->update(dt, wall_time, fish_);
    if (swim_->rolls() != rolls) {
      log::linef("FLFish swim: level {} -> {}, amplitude ({:.2f}, {:.2f}), frequency ({:.2f}, {:.2f}), period {:.2f}{}",
                 swim_->last_level(), swim_->level(), swim_->amp_x(), swim_->amp_z(), swim_->freq_x(),
                 swim_->freq_z(), swim_->period(),
                 swim_->bursts() != bursts ? std::format(", FIGHTPTC{:03d} burst + FGTWAVE rings",
                                                         swim_ptc_index(swim_->fish().fish_id, swim_->level()))
                                           : std::string());
    }
  }
  // FIX3: a loaded fish model with a lift group (avatar) of 1..3
  // follows the bag matrix, then FLFish's update runs
  // state.
  if (fish_model_->loaded()) {
    if (lift_group_ > 0 && lift_group_ <= 3) {
      const render::Matrix& bm = body.bag_matrix();
      fish_model_->set_pos({bm.m[3][0], bm.m[3][1], bm.m[3][2]});
    }
    if (fish_state_ == 2 && !fish_model_->update(dt)) {
      fish_state_ = 0;  // unloaded, state 0
      log::line("FLFish: the play-once clip ended, model released (0x437A60)");
    }
  }
  render::ModelInstance* rod = body.rod_fl();
  // The line points only move while the FL rod has a clip.
  if (!rod || !body.fishing_mode() || rod->clip_index() < 0) return;
  auto rod_node = [&](BaseAvatar::RodDummy d) {
    const int id = body.rod_dummy(d);
    return id < 0 ? render::Matrix{} : render::to_matrix(rod->node_matrix(static_cast<std::uint32_t>(id)));
  };
  const render::Matrix& bag_m = body.bag_matrix();
  const render::Matrix& rod_m = body.rod_matrix();
  line_.p0 = translation(rod_node(BaseAvatar::kRodTip) * rod_m);
  if (line_mode >= 0 && line_mode <= 2) {
    if (bait_) {
      bait_m_ = rod_node(BaseAvatar::kRodBait) * bag_m;
      bait_->set_world(bait_m_);
      line_.p2 = translation(bait_m_);
    } else {
      line_.p2 = translation(bag_m);
    }
    const bool dark = !has_chemilight && night_hour(game_hour);  // < 1 && night
    if (line_mode == 1) {
      if ((bait_ ? translation(bait_m_).y : translation(bag_m).y) < kBaitSplashY) {
        wave_.tick(dt);
        if (dark && cork_) cork_->set_visible(false);
      }
    } else if (line_mode == 2) {
      if (cork_) line_.p2 = translation(cork_->world());  // last frame's cork world
      if (dark && cork_) cork_->set_visible(false);
    }
    if (cork_) {
      if (cork_->playing()) cork_->advance_seconds(dt);
      cork_m_ = rod_node(BaseAvatar::kRodCork) * bag_m;
      cork_->set_world(cork_m_);
      line_.p1 = translation(cork_m_);
      fish_ = line_.p1;                 // FLFish
      fish_set_ = true;
    } else {
      line_.p1 = line_.p0;
    }
    // the chemilight on the cork (FLLight) is not ported (A-G4A-06).
  } else if (line_mode == 3 || line_mode == 4) {
    // the hooked fish rises to the water line (-0.4) at dt * 0.52 * 0.5.
    if (!fish_set_) seed_fish_position(cork_ ? translation(cork_->world()) : line_.p0);
    if (fish_.y < kFishLineY) fish_.y += dt * kFishRise * 0.5f;
    if (fish_.y > kFishLineY) fish_.y = kFishLineY;
    line_.p1 = fish_;
    line_.p2 = fish_;
  }
}

void FishingVisuals::set_fish_frame(const render::Matrix& avatar_world, const Vec3& cast_point) {
  const render::Matrix f = swim_frame(avatar_world, cast_point);
  swim_->set_frame(f);
  fish_ = translation(f);
  fish_set_ = true;
}

void FishingVisuals::fish_state(int state, const SwimFish& fish, std::uint32_t wall_time) {
  // FIX3: the state list's current state. Entering state 0 from S8's exit follows
  // (the model released); state 2 is entered by fish_lift (it needs the avatar's matrices).
  if (state == 0 && fish_model_->loaded()) {
    fish_model_->unload();
    log::line("FLFish: model released (0x437270), state 0");
  }
  if (state == 0 || state == 1) fish_state_ = state;
  if (state == 1) {
    if (!swim_->active()) {  // only when not running
      swim_->enter(fish, wall_time);
      const render::Matrix& f = swim_->frame();
      log::linef("FLFish hooked (0x4372A0): fish {} rank {} group {}, swim frame at ({:.3f}, {:.3f})", fish.fish_id,
                 fish.size_rank, fish.size_group, f.m[3][0], f.m[3][2]);
    }
  } else if (swim_->active()) {
    swim_->exit();  // (the state machine's exit before A / C)
  }
}

const sfx::ParticleSystem* FishingVisuals::fight_particles() const { return swim_->particles(); }

void FishingVisuals::fish_lift_play_once() { fish_model_->set_play_once(true); }

// (the hold data of each lift group) +.
void FishingVisuals::fish_lift(const FishLift& l) {
  lift_group_ = l.group;
  auto row = [](const render::Matrix& m, int r) { return aqua::Vec3{m.m[r][0], m.m[r][1], m.m[r][2]}; };
  switch (l.group) {
    case 1:
      if (l.other_avatar) break;  // the clip only
      [[fallthrough]];
    case 2:
    case 3:
      fish_model_->set_dir(aqua::neg(row(l.avatar_world, 2)));
      break;
    case 4:
    case 5:
      fish_model_->set_dir(row(l.seated_world, 2));
      fish_model_->set_pos(row(l.seated_world, 3));
      break;
    default:
      break;
  }
  if (fish_state_ == 2) return;  // only when state 2 is not current
  fish_state_ = 2;
  if (!init_.models || !init_.device) return;
  const data::FishRecord* rec = l.rec;
  if (!rec && l.fish_id >= 0) rec = init_.models->tables().fish.find(static_cast<std::uint16_t>(l.fish_id));
  fish_model_->load(*init_.models, init_.device, rec, l.fish_id, l.size, l.group, l.main_game);
}

// (the seated part): cork, bait, line.
void FishingVisuals::draw(render::FfpDevice& dev, bool seated) const {
  if (!seated) return;
  if (cork_ && cork_->visible()) cork_->draw(dev);
  if (bait_ && bait_->visible()) bait_->draw(dev);
  draw_line(dev);
}

void FishingVisuals::draw_line(render::FfpDevice& dev) const {
  if (!line_on_) return;
  const LineVertex v[3] = {{line_.p0.x, line_.p0.y, line_.p0.z, 0xFFFFFFFFu},
                           {line_.p1.x, line_.p1.y, line_.p1.z, 0xFFFFFFFFu},
                           {line_.p2.x, line_.p2.y, line_.p2.z, 0xFFFFFFFFu}};
  dev.set_transform(ts::WORLD, render::Matrix{});
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  dev.set_texture(0, nullptr);
  dev.set_fvf(fvf::XYZ | fvf::DIFFUSE);  // 0x42
  dev.draw_primitive_up(pt::LINESTRIP, 2, v, sizeof(LineVertex));
}

void FishingVisuals::draw_late(render::FfpDevice& dev, bool seated, int line_mode) const {
  if (seated && cursor_ && cursor_->visible() && line_mode == 0) {
    dev.set_render_state(rs::LIGHTING, 0);
    dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
    dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
    cursor_->draw(dev);
    dev.set_render_state(rs::LIGHTING, 1);
  }
  if (seated) {
    draw_wave(dev, wave_, wave_tex_, wave_tex_ok_);  // CKWAVE
    // FLFish's model (4; loaded only in state 2, FIX3), then
    // its FGTWAVE rings (the FIGHTPTC burst, is X1's effects pass).
    if (fish_model_->loaded()) {
      dev.set_render_state(rs::LIGHTING, 1);
      fish_model_->draw(dev);
    }
    for (const CkWave& w : swim_->rings()) draw_wave(dev, w, fgt_tex_, fgt_tex_ok_);
  }
}

void FishingVisuals::draw_wave(render::FfpDevice& dev, const CkWave& w,
                               const std::array<render::Texture, kWaveFrames>& tex,
                               const std::array<bool, kWaveFrames>& ok) const {
  if (!w.visible()) return;
  dev.set_transform(ts::WORLD, render::Matrix{});
  dev.set_render_state(rs::LIGHTING, 0);
  dev.set_render_state(rs::ALPHABLENDENABLE, 1);
  dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
  dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::MODULATE);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  dev.set_texture_stage_state(0, tss::ALPHAARG2, ta::DIFFUSE);
  dev.set_fvf(fvf::XYZ | fvf::TEX1);  // 0x102
  const std::size_t f = static_cast<std::size_t>(w.frame);
  dev.set_texture(0, f < tex.size() && ok[f] ? &tex[f] : nullptr);
  dev.draw_primitive_up(pt::TRIANGLESTRIP, 2, w.quad.data(), sizeof(CkWave::Vertex));
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
}

}  // namespace fc::objects
