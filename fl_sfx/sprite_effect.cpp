#include "fl_sfx/sprite_effect.h"

#include <algorithm>
#include <cctype>

#include <nlohmann/json.hpp>

#include "engine/assets/vfs.h"
#include "engine/core/log.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "fl_data/item_manager.h"
#include "fl_objects/scene_texture.h"

namespace fc::sfx {

using namespace render::d3d9;
namespace ob = fc::objects;

namespace {

constexpr const char* kProcCpp = "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_MAIN\\Procedure\\FLMainGameProc.cpp";
constexpr int kHoldLastFrame = 0x1A;
constexpr int kChainFrom = 0x21, kChainTo = 0x22;

std::string upper(std::string s) {
  for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

struct QuadVertex {  // FVF 0x102
  float x, y, z, u, v;
};

}  // namespace

void WorldSpriteEffects::init(ID3D11Device* device, const assets::Vfs* vfs, const data::EffectTable* table) {
  device_ = device;
  vfs_ = vfs;
  table_ = table;
}

const WorldSpriteEffects::Loaded* WorldSpriteEffects::load(int row, std::string* why) {
  if (auto it = cache_.find(row); it != cache_.end()) return it->second.get();
  auto l = std::make_unique<Loaded>();
  l->row = row;
  auto fail = [&](const std::string& w) -> const Loaded* {
    if (why) *why = w;
    Loaded* p = l.get();
    cache_[row] = std::move(l);
    return p;
  };
  if (!table_ || row < 0 || row >= static_cast<int>(table_->records.size())) return fail("unknown EFFECT.FOB row");
  const data::EffectRecord& rec = table_->records[static_cast<std::size_t>(row)];
  l->file = rec.file;
  if (rec.w46 != 1) return fail("EFFECT.FOB +0x46 is not 1 (FLSpriteEffect)");
  std::vector<std::uint8_t> bytes;
  std::string err;
  if (!vfs_ || !vfs_->read(assets::ArchiveId::Effect, rec.file, bytes, err) || !assets::parse_i2e(bytes, l->i2e, err)) {
    log::linef("{}(0x92D): ERROR: effect {} ({}) Load FAILED! {}", kProcCpp, row, rec.file, err);
    return fail("load failed: " + err);
  }
  if (device_) {
    // the _strupr'ed texture name from Effect.IGD.
    l->texture_ok = ob::load_archive_texture(device_, *vfs_, assets::ArchiveId::Effect, upper(l->i2e.texture),
                                             ob::TexLoad::OneLevel, l->texture, err);
    if (!l->texture_ok) {
      log::linef("{} - Load Texture FAILED! {}", l->i2e.texture, err);
      return fail("texture failed: " + err);
    }
  }
  l->valid = !l->i2e.frames.empty();
  Loaded* p = l.get();
  cache_[row] = std::move(l);
  return p;
}

bool WorldSpriteEffects::is_world(int row) {
  const Loaded* l = load(row, nullptr);
  return l && l->valid && l->i2e.screen_space == 0;
}

WorldSpriteEffects::PlayResult WorldSpriteEffects::play(int row, std::int32_t owner, std::string* why) {
  if (!table_ || row < 0 || row >= static_cast<int>(table_->records.size())) {
    if (why) *why = "unknown EFFECT.FOB row";
    return PlayResult::kUnknownRow;
  }
  if (table_->records[static_cast<std::size_t>(row)].w46 != 1) return PlayResult::kNotSprite;
  const Loaded* l = load(row, why);
  if (!l || !l->valid) return PlayResult::kLoadFailed;
  if (l->i2e.screen_space != 0) return PlayResult::kScreenSpace;  // list (G4b)
  Active a;
  a.fx = l;
  a.owner = owner;
  active_.push_back(a);
  ++started_;
  return PlayResult::kStarted;
}

void WorldSpriteEffects::update(float dt, const AnchorFn& anchor) {
  std::vector<int> chained;
  for (auto it = active_.begin(); it != active_.end();) {
    Active& a = *it;
    const auto& frames = a.fx->i2e.frames;
    // the anchor (an owner that is not in the list keeps the last one).
    if (anchor) {
      if (auto p = anchor(a.owner)) {
        a.pos = *p;
        a.anchored = true;
      }
    }
    // the frame timer (a frame's time starts at the update after the
    // previous frame ended).
    bool remove = false;
    if (a.t < 0.0f) {
      a.t = 0.0f;  // start timing now (elapsed 0)
    } else {
      a.t += dt;
    }
    const float dur = static_cast<float>(frames[static_cast<std::size_t>(a.frame)].duration_ms) * 0.001f;
    if (dur <= a.t) {
      ++a.frame;
      a.t = -1.0f;  // re-armed on the next update
      if (a.frame >= static_cast<int>(frames.size())) {
        const int id = a.fx->row;
        if (id == kHoldLastFrame) {
          a.frame = static_cast<int>(frames.size()) - 1;
        } else {
          if (id == kChainFrom) chained.push_back(kChainTo);
          a.frame = 0;
          if (a.fx->i2e.loop == 0) remove = true;
        }
      }
    }
    if (remove) {
      it = active_.erase(it);
    } else {
      ++it;
    }
  }
  for (int row : chained) play(row, -1);
}

void WorldSpriteEffects::sorted(const ob::Vec3& eye, std::vector<Sorted>& out) const {
  for (std::size_t i = 0; i < active_.size(); ++i) {
    out.push_back({ob::length_sq(eye - active_[i].pos), static_cast<int>(i)});
  }
}

void WorldSpriteEffects::draw_one(render::FfpDevice& dev, int index, const render::Matrix& view) const {
  if (index < 0 || index >= static_cast<int>(active_.size())) return;
  const Active& a = active_[static_cast<std::size_t>(index)];
  const auto& fr = a.fx->i2e.frames[static_cast<std::size_t>(a.frame)];
  // (world branch): the frame's corners and per-corner UVs.
  QuadVertex v[4];
  for (int c = 0; c < 4; ++c) {
    v[c] = {fr.corners[static_cast<std::size_t>(c)].x, fr.corners[static_cast<std::size_t>(c)].y,
            fr.corners[static_cast<std::size_t>(c)].z, fr.u[static_cast<std::size_t>(c)], fr.v[static_cast<std::size_t>(c)]};
  }
  // billboard = inverse of the view's rotation, translation = the anchor.
  render::Matrix rot = view;
  rot.m[3][0] = rot.m[3][1] = rot.m[3][2] = 0.0f;
  render::Matrix world;
  render::invert(rot, world);
  ob::set_translation(world, a.pos);
  dev.set_transform(ts::WORLD, world);
  dev.set_render_state(rs::LIGHTING, 0);
  dev.set_render_state(rs::ALPHABLENDENABLE, 1);
  dev.set_render_state(rs::TEXTUREFACTOR, (static_cast<std::uint32_t>(fr.alpha) << 24) | 0x00FFFFFFu);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::MODULATE);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TFACTOR);
  dev.set_texture_stage_state(0, tss::ALPHAARG2, ta::TEXTURE);
  dev.set_render_state(rs::ALPHATESTENABLE, 1);
  dev.set_render_state(rs::ALPHAFUNC, cmp::NOTEQUAL);
  dev.set_render_state(rs::ALPHAREF, 0);
  dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
  dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
  dev.set_fvf(fvf::XYZ | fvf::TEX1);
  dev.set_texture(0, a.fx->texture_ok ? &a.fx->texture : nullptr);
  dev.draw_primitive_up(pt::TRIANGLESTRIP, 2, v, sizeof(QuadVertex));
  dev.set_texture(0, nullptr);
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_render_state(rs::ALPHATESTENABLE, 0);
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
}

void WorldSpriteEffects::draw_all(render::FfpDevice& dev, const ob::Vec3& eye, const render::Matrix& view) const {
  std::vector<Sorted> s;
  sorted(eye, s);
  std::stable_sort(s.begin(), s.end(), [](const Sorted& a, const Sorted& b) { return a.dist_sq > b.dist_sq; });
  for (const Sorted& e : s) draw_one(dev, e.index, view);
}

nlohmann::json WorldSpriteEffects::json() const {
  nlohmann::json list = nlohmann::json::array();
  for (const Active& a : active_) {
    list.push_back({{"row", a.fx->row}, {"file", a.fx->file}, {"owner", a.owner}, {"frame", a.frame},
                    {"pos", {a.pos.x, a.pos.y, a.pos.z}}});
  }
  return {{"active", list}, {"started", started_}};
}

}  // namespace fc::sfx
