#include "fl_2dui/fight/sprite_effects.h"

#include <algorithm>
#include <cctype>

#include "engine/assets/image.h"
#include "engine/assets/vfs.h"
#include "engine/render/ffp_device.h"
#include "fl_data/item_manager.h"

namespace fc::ui::fight {
namespace {
struct Vertex {
  float x, y, z, rhw, u, v;
};
}  // namespace

void SpriteEffects::init(ID3D11Device* device, const assets::Vfs* vfs, const data::EffectTable* table) {
  device_ = device;
  vfs_ = vfs;
  table_ = table;
}

const SpriteEffects::Loaded* SpriteEffects::load(int id, std::string* why) {
  for (const auto& l : cache_) {
    if (l->id == id) return l->valid ? l.get() : nullptr;
  }
  auto l = std::make_unique<Loaded>();
  l->id = id;
  auto fail = [&](const std::string& m) -> const Loaded* {
    if (why) *why = m;
    cache_.push_back(std::move(l));
    return nullptr;
  };
  if (!table_ || !vfs_ || id < 0 || id >= static_cast<int>(table_->records.size())) {
    return fail("no EFFECT.FOB row " + std::to_string(id));
  }
  const data::EffectRecord& r = table_->records[static_cast<std::size_t>(id)];
  std::vector<std::uint8_t> bytes;
  std::string err;
  if (!vfs_->read(assets::ArchiveId::Effect, r.file, bytes, err)) return fail(r.file + ": " + err);
  if (!assets::parse_i2e(bytes, l->file, err)) return fail(r.file + ": " + err);
  if (l->file.screen_space == 0) return fail(r.file + " is a world-space effect (X1)");
  if (r.w48 == 10) return fail(r.file + " is centred on an object (fish-god effects)");
  std::string tex = l->file.texture;  // _strupr, Effect.IGD
  std::transform(tex.begin(), tex.end(), tex.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  bytes.clear();
  if (!vfs_->read(assets::ArchiveId::Effect, tex, bytes, err)) return fail(tex + ": " + err);
  assets::Image img;
  if (!assets::decode_image(bytes, img, err, tex)) return fail(tex + ": " + err);
  if (device_) {
    render::TextureDesc d;
    d.width = img.width;
    d.height = img.height;
    if (!l->texture.create(device_, d, img.bgra.data(), img.width * 4, err)) return fail(tex + ": " + err);
  }
  l->valid = !l->file.frames.empty();
  cache_.push_back(std::move(l));
  return cache_.back()->valid ? cache_.back().get() : nullptr;
}

EffectCell digit_cell(int id, int v) {
  EffectCell c;
  switch (id) {
    case 0x0E: c.cell = v / 10; c.hidden = c.cell == 0; return c;
    case 0x0F: case 0x12: case 0x27: c.cell = v % 10; return c;
    case 0x10: c.cell = (v % 1000) / 100; c.hidden = c.cell == 0; return c;
    case 0x11: case 0x26: c.cell = (v % 100) / 10; return c;
    case 0x24: c.cell = v / 1000; c.hidden = c.cell == 0; return c;
    case 0x25: c.cell = (v % 1000) / 100; return c;
    case 0x2D: c.cell = v < 10 ? v % 10 : v < 100 ? v / 10 : v / 100; return c;
    case 0x2E: c.cell = v < 100 ? v % 10 : (v % 100) / 10; return c;
    case 0x2F: c.cell = v % 10; return c;
    default: return c;
  }
}

bool SpriteEffects::play(int id, std::string* why, EffectCell cell) {
  const Loaded* fx = load(id, why);
  if (!fx) return false;
  for (Active& a : active_) {  // reuses the running object of that id
    if (a.fx == fx) {
      a.frame = 0;
      a.t = 0;
      a.cell = cell;
      return true;
    }
  }
  active_.push_back(Active{fx, 0, 0.0f, cell});
  return true;
}

int SpriteEffects::stop(int id) {
  int n = 0;
  for (auto it = active_.begin(); it != active_.end();) {
    const int row = it->fx ? it->fx->id : -2;
    bool hit;
    if (id == -1) hit = row >= 0x19 && row <= 0x22;
    else if (id == 0) hit = (row >= 0x19 && row <= 0x1B) || row == 0x21 || row == 0x22;
    else hit = row == id;
    if (hit) {
      it = active_.erase(it);
      ++n;
    } else {
      ++it;
    }
  }
  return n;
}

// the frame time is up -> next frame; past the last: end (loop: again).
void SpriteEffects::update(float dt) {
  for (auto it = active_.begin(); it != active_.end();) {
    const auto& frames = it->fx->file.frames;
    it->t += dt;
    bool done = false;
    while (!frames.empty() &&
           static_cast<float>(frames[static_cast<std::size_t>(it->frame)].duration_ms) * 0.001f <= it->t) {
      it->t -= static_cast<float>(frames[static_cast<std::size_t>(it->frame)].duration_ms) * 0.001f;
      it->frame += 1;
      if (it->frame >= static_cast<int>(frames.size())) {
        it->frame = 0;
        if (it->fx->file.loop == 0) {
          done = true;
          break;
        }
      }
      if (frames[static_cast<std::size_t>(it->frame)].duration_ms <= 0) break;  // a 0 ms frame shows once
    }
    if (done) it = active_.erase(it);
    else ++it;
  }
}

// screen-space branch.
void SpriteEffects::draw(render::FfpDevice& dev) const {
  for (const Active& a : active_) {
    const assets::I2eFrame& f = a.fx->file.frames[static_cast<std::size_t>(a.frame)];
    if (!a.fx->texture.valid() || a.cell.hidden) continue;
    Vertex v[4];
    for (int i = 0; i < 4; ++i) {  // corner x/y, z 0, rhw 1, the frame's corner uv
      v[i] = {f.corners[static_cast<std::size_t>(i)].x, f.corners[static_cast<std::size_t>(i)].y, 0.0f, 1.0f,
              f.u[static_cast<std::size_t>(i)], f.v[static_cast<std::size_t>(i)]};
    }
    const int cols = a.fx->file.columns, rows = a.fx->file.rows;
    if (a.cell.cell >= 0 && cols > 0 && rows > 0) {  // the atlas cell's uvs (strip order)
      const float cu = 1.0f / static_cast<float>(cols), cv = 1.0f / static_cast<float>(rows);
      const float r = static_cast<float>(a.cell.cell % cols), q = static_cast<float>(a.cell.cell / cols);
      v[0].u = r * cu, v[0].v = (q + 1.0f) * cv;
      v[1].u = r * cu, v[1].v = q * cv;
      v[2].u = (r + 1.0f) * cu, v[2].v = (q + 1.0f) * cv;
      v[3].u = (r + 1.0f) * cu, v[3].v = q * cv;
    }
    dev.set_transform(0x100, render::Matrix::identity());
    dev.set_render_state(0x89, 0);  // lighting
    dev.set_render_state(0x1B, 1);  // alpha blend
    dev.set_render_state(0x3C, static_cast<std::uint32_t>(f.alpha) << 24 | 0xFFFFFFu);
    dev.set_texture_stage_state(0, 4, 4);  // ALPHAOP MODULATE
    dev.set_texture_stage_state(0, 5, 3);  // ALPHAARG1 TFACTOR
    dev.set_texture_stage_state(0, 6, 2);  // ALPHAARG2 TEXTURE
    dev.set_render_state(0x0F, 1);  // alpha test
    dev.set_render_state(0x19, 6);  // NOTEQUAL
    dev.set_render_state(0x18, 0);  // ref 0
    dev.set_render_state(0x13, 5);
    dev.set_render_state(0x14, 6);
    dev.set_fvf(0x104);
    dev.set_texture(0, &a.fx->texture);
    dev.draw_primitive_up(5, 2, v, sizeof(Vertex));  // triangle strip
    dev.set_texture(0, nullptr);
    dev.set_render_state(0x89, 1);
    dev.set_render_state(0x0F, 0);
    dev.set_render_state(0x1B, 0);
  }
}

std::vector<int> SpriteEffects::active_ids() const {
  std::vector<int> out;
  for (const Active& a : active_) out.push_back(a.fx->id);
  return out;
}

int SpriteEffects::frame_of(int id) const {
  for (const Active& a : active_) {
    if (a.fx->id == id) return a.frame;
  }
  return -1;
}

}  // namespace fc::ui::fight
