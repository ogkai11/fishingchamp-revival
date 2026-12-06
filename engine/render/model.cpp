#include "engine/render/model.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"

namespace fc::render {

namespace i3d = assets::i3d;
using namespace d3d9;

namespace {

// _stricmp on ASCII (the original compares node and mesh names with _stricmp).
bool iequals(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    char x = a[i], y = b[i];
    if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
    if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
    if (x != y) return false;
  }
  return true;
}

bool is_pow2(int v) { return v > 0 && (v & (v - 1)) == 0; }
int next_pow2(int v) {
  int p = 1;
  while (p < v) p <<= 1;
  return p;
}

// Bilinear resample of a BGRA8 image (used for D3DX_DEFAULT power-of-two rounding).
std::vector<std::uint8_t> resample_bgra(const std::vector<std::uint8_t>& src, int sw, int sh,
                                        int dw, int dh) {
  std::vector<std::uint8_t> out(static_cast<std::size_t>(dw) * dh * 4);
  for (int y = 0; y < dh; ++y) {
    const float fy = std::clamp((y + 0.5f) * sh / dh - 0.5f, 0.0f, static_cast<float>(sh - 1));
    const int y0 = static_cast<int>(fy), y1 = std::min(y0 + 1, sh - 1);
    const float ty = fy - y0;
    for (int x = 0; x < dw; ++x) {
      const float fx = std::clamp((x + 0.5f) * sw / dw - 0.5f, 0.0f, static_cast<float>(sw - 1));
      const int x0 = static_cast<int>(fx), x1 = std::min(x0 + 1, sw - 1);
      const float tx = fx - x0;
      for (int c = 0; c < 4; ++c) {
        auto at = [&](int xx, int yy) {
          return static_cast<float>(src[(static_cast<std::size_t>(yy) * sw + xx) * 4 + c]);
        };
        const float v = (at(x0, y0) * (1 - tx) + at(x1, y0) * tx) * (1 - ty) +
                        (at(x0, y1) * (1 - tx) + at(x1, y1) * tx) * ty;
        out[(static_cast<std::size_t>(y) * dw + x) * 4 + c] =
            static_cast<std::uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f));
      }
    }
  }
  return out;
}

std::vector<ModelVertex> make_vertices(const i3d::Group& g) {
  const std::uint32_t n = g.vertex_count();
  std::vector<ModelVertex> v(n);
  for (std::uint32_t i = 0; i < n; ++i) {
    v[i].x = g.positions[i * 3];
    v[i].y = g.positions[i * 3 + 1];
    v[i].z = g.positions[i * 3 + 2];
    if (g.normals.size() >= (i + 1) * 3) {
      v[i].nx = g.normals[i * 3];
      v[i].ny = g.normals[i * 3 + 1];
      v[i].nz = g.normals[i * 3 + 2];
    } else {
      v[i].nx = v[i].ny = v[i].nz = 0;
    }
    if (g.uvs.size() >= (i + 1) * 2) {
      v[i].u = g.uvs[i * 2];
      v[i].v = g.uvs[i * 2 + 1];
    } else {
      v[i].u = v[i].v = 0;
    }
  }
  return v;
}

const assets::Mat4 kZero{};

}  // namespace

// ---------------------------------------------------------------- matrices

Matrix to_matrix(const assets::Mat4& m) {
  Matrix r;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) r.m[i][j] = m.m[i][j];
  return r;
}

assets::Mat4 to_mat4(const Matrix& m) {
  assets::Mat4 r;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j) r.m[i][j] = m.m[i][j];
  return r;
}

Matrix look_at_lh(const float eye[3], const float at[3], const float up[3]) {
  auto norm = [](float v[3]) {
    const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (l > 0) {
      v[0] /= l;
      v[1] /= l;
      v[2] /= l;
    }
  };
  auto cross = [](const float a[3], const float b[3], float o[3]) {
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
  };
  auto dot = [](const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  float z[3] = {at[0] - eye[0], at[1] - eye[1], at[2] - eye[2]};
  norm(z);
  float x[3];
  cross(up, z, x);
  norm(x);
  float y[3];
  cross(z, x, y);
  Matrix r;
  r.m[0][0] = x[0]; r.m[0][1] = y[0]; r.m[0][2] = z[0]; r.m[0][3] = 0;
  r.m[1][0] = x[1]; r.m[1][1] = y[1]; r.m[1][2] = z[1]; r.m[1][3] = 0;
  r.m[2][0] = x[2]; r.m[2][1] = y[2]; r.m[2][2] = z[2]; r.m[2][3] = 0;
  r.m[3][0] = -dot(x, eye); r.m[3][1] = -dot(y, eye); r.m[3][2] = -dot(z, eye); r.m[3][3] = 1;
  return r;
}

Matrix perspective_fov_lh(float fov_y, float aspect, float zn, float zf) {
  const float ys = 1.0f / std::tan(fov_y * 0.5f);
  const float xs = ys / aspect;
  Matrix r;
  r.m[0][0] = xs; r.m[0][1] = 0; r.m[0][2] = 0; r.m[0][3] = 0;
  r.m[1][0] = 0; r.m[1][1] = ys; r.m[1][2] = 0; r.m[1][3] = 0;
  r.m[2][0] = 0; r.m[2][1] = 0; r.m[2][2] = zf / (zf - zn); r.m[2][3] = 1;
  r.m[3][0] = 0; r.m[3][1] = 0; r.m[3][2] = -zn * zf / (zf - zn); r.m[3][3] = 0;
  return r;
}

void Bounds::add(float x, float y, float z) {
  const float p[3] = {x, y, z};
  for (int i = 0; i < 3; ++i) {
    min[i] = std::min(min[i], p[i]);
    max[i] = std::max(max[i], p[i]);
  }
}

void frame_bounds(const Bounds& b, float yaw_deg, float pitch_deg, float aspect, float zoom,
                  Matrix& view, Matrix& proj) {
  constexpr float kPi = 3.14159265358979f;
  constexpr float kFov = kPi / 4;  // argument 0x3F490FDB
  float c[3] = {0, 0, 0};
  float r = 1.0f;
  if (!b.empty()) {
    float d2 = 0;
    for (int i = 0; i < 3; ++i) {
      c[i] = (b.min[i] + b.max[i]) * 0.5f;
      const float h = (b.max[i] - b.min[i]) * 0.5f;
      d2 += h * h;
    }
    r = std::max(std::sqrt(d2), 1e-3f);
  }
  const float dist = r / std::sin(kFov / 2) / std::max(zoom, 1e-3f);
  const float yaw = yaw_deg * kPi / 180, pitch = pitch_deg * kPi / 180;
  const float eye[3] = {c[0] + dist * std::sin(yaw) * std::cos(pitch), c[1] + dist * std::sin(pitch),
                        c[2] - dist * std::cos(yaw) * std::cos(pitch)};
  const float up[3] = {0, 1, 0};
  view = look_at_lh(eye, c, up);
  const float zn = std::min(0.1f, std::max(dist - r * 1.5f, dist * 0.01f));  // R02 §2.5 near 0.1
  const float zf = std::max(150.0f, dist + r * 2);                           // far 150
  proj = perspective_fov_lh(kFov, aspect, zn, zf);
}

// ---------------------------------------------------------------- TextureCache

std::shared_ptr<const ManagedTexture> TextureCache::find(std::string_view key) {
  const auto it = textures_.find(std::string(key));
  if (it != textures_.end()) {
    if (auto t = it->second.lock()) return t;
    textures_.erase(it);  // the last user released it (refcount reached 0)
  }
  if (key.find("KC_") != std::string_view::npos) color_key_mode_ = true;
  return nullptr;
}

std::size_t TextureCache::size() {
  std::size_t n = 0;
  for (auto it = textures_.begin(); it != textures_.end();) {
    if (it->second.expired()) {
      it = textures_.erase(it);
    } else {
      ++n;
      ++it;
    }
  }
  return n;
}

std::shared_ptr<const ManagedTexture> TextureCache::register_texture(ID3D11Device* device,
                                                                     const assets::i3d::Texture& t,
                                                                     std::string& error) {
  if (auto existing = find(t.key)) return existing;
  if (!t.decoded || t.image.width <= 0 || t.image.height <= 0) {
    error = std::format("texture {} did not decode ({})", t.key, t.decode_error);
    return nullptr;
  }
  auto mt = std::make_shared<ManagedTexture>();
  mt->key = t.key;
  mt->color_keyed = color_key_mode_;
  mt->serial = next_serial_++;
  // D3DXCreateTextureFromFileInMemoryEx: D3DX_DEFAULT width/height (rounded up
  // to a power of two), mip (never changed), format
  // from the file. Colour keyed: key 0x00FF00FF, filter NONE.
  int w = t.image.width, h = t.image.height;
  std::vector<std::uint8_t> pixels = t.image.bgra;
  if (mt->color_keyed) {
    // The key is compared in the source format: files without alpha (BMP, 24-bit TGA) decode with
    // alpha 255 and match on RGB; 32-bit TGA texels match only when their alpha is 0.
    const bool src_has_alpha = t.data.size() > 17 && t.data[0] != 'B' && t.data[16] == 32;
    for (std::size_t p = 0; p + 3 < pixels.size(); p += 4) {
      const bool rgb = pixels[p] == 0xFF && pixels[p + 1] == 0x00 && pixels[p + 2] == 0xFF;
      if (rgb && (!src_has_alpha || pixels[p + 3] == 0)) {
        pixels[p] = pixels[p + 1] = pixels[p + 2] = pixels[p + 3] = 0;  // transparent black
      }
    }
  }
  if (!is_pow2(w) || !is_pow2(h)) {
    // ASSUMPTION A-R2-03: the D3DX triangle filter of the rounding is approximated by a bilinear
    // resample (no shipped model texture needs it; render.models_textures counts them).
    const int nw = next_pow2(w), nh = next_pow2(h);
    pixels = resample_bgra(pixels, w, h, nw, nh);
    w = nw;
    h = nh;
  }
  if (!mt->texture.create(device, TextureDesc{w, h, TextureFormat::A8R8G8B8, 1}, pixels.data(), 0, error)) {
    error = std::format("texture {}: {}", t.key, error);
    return nullptr;
  }
  textures_[t.key] = mt;
  return mt;
}

// ---------------------------------------------------------------- ModelResource

bool ModelResource::create(ID3D11Device* device, TextureCache& cache,
                           std::shared_ptr<const i3d::Model> model, std::string name,
                           std::string& error) {
  model_ = std::move(model);
  name_ = std::move(name);
  textures_.clear();
  groups_.clear();
  warnings_.clear();
  const i3d::Model& m = *model_;

  // Texture table first, in file order.
  for (const i3d::Texture& t : m.textures) {
    std::string terr;
    auto mt = cache.register_texture(device, t, terr);
    if (!mt) {
      warnings_.push_back(std::format("{} ({})", terr, name_));
      continue;
    }
    textures_.push_back(std::move(mt));
  }

  groups_.resize(m.meshes.size());
  for (std::size_t mi = 0; mi < m.meshes.size(); ++mi) {
    const i3d::MeshNode& mesh = m.meshes[mi];
    groups_[mi].resize(mesh.groups.size());
    for (std::size_t gi = 0; gi < mesh.groups.size(); ++gi) {
      const i3d::Group& g = mesh.groups[gi];
      GroupBuffers& gb = groups_[mi][gi];
      if (g.has_material && !g.material.texture0.empty()) {
        gb.texture0 = cache.find(g.material.texture0);
        if (!gb.texture0) {
          warnings_.push_back(std::format("missing texture {} ({})", g.material.texture0, name_));
        }
      }
      gb.vertices = make_vertices(g);
      if (gb.vertices.empty() || g.indices.empty()) continue;
      std::string berr;
      if (!gb.vb.create(device, static_cast<std::uint32_t>(gb.vertices.size() * sizeof(ModelVertex)),
                        gb.vertices.data(), berr) ||
          !gb.ib.create(device, static_cast<std::uint32_t>(g.indices.size() * 4),
                        102u /* D3DFMT_INDEX32 */, g.indices.data(), berr)) {
        error = std::format("{}: mesh {} group {}: {}", name_, mesh.name, gi, berr);
        return false;
      }
    }
  }
  return true;
}

const ManagedTexture* ModelResource::group_texture(int mesh, int group) const {
  return groups_[mesh][group].texture0.get();
}

// ---------------------------------------------------------------- ModelInstance

std::string ModelInstance::MeshSlot::name() const { return res->model().meshes[mesh].name; }

bool ModelInstance::init_slot(MeshSlot& slot, std::string& error) {
  const i3d::MeshNode& mesh = slot.res->model().meshes[slot.mesh];
  slot.node_id = mesh.node_id;
  slot.skinned = mesh.skinned;
  slot.skin.clear();
  slot.skinned_vb.clear();
  slot.skinned_vertices.clear();
  if (!slot.skinned) return true;
  for (std::size_t gi = 0; gi < mesh.groups.size(); ++gi) {
    slot.skin.push_back(mesh.groups[gi].skin);
    const auto& base = slot.res->group(slot.mesh, static_cast<int>(gi)).vertices;
    slot.skinned_vertices.push_back(base);
    auto vb = std::make_unique<VertexBuffer>();
    if (!base.empty()) {
      std::string berr;
      if (!vb->create(device_, static_cast<std::uint32_t>(base.size() * sizeof(ModelVertex)),
                      base.data(), berr)) {
        error = std::format("{}: skinned buffer: {}", slot.res->name(), berr);
        return false;
      }
    }
    slot.skinned_vb.push_back(std::move(vb));
  }
  return true;
}

bool ModelInstance::create(ID3D11Device* device, std::shared_ptr<const ModelResource> res,
                           std::string& error) {
  device_ = device;
  device_->GetImmediateContext(&context_);
  if (context_) context_->Release();  // keep a weak pointer: the device owns the context
  res_ = std::move(res);
  anim_res_.reset();
  meshes_.clear();
  for (std::size_t mi = 0; mi < res_->model().meshes.size(); ++mi) {
    MeshSlot slot;
    slot.res = res_;
    slot.mesh = static_cast<int>(mi);
    if (!init_slot(slot, error)) return false;
    meshes_.push_back(std::move(slot));
  }
  // the node matrix array starts as zero matrices.
  node_matrices_.assign(res_->model().nodes.size(), assets::Mat4{});
  i3d::bind_palette(res_->model(), palette_);
  clip_ = -1;
  time_ = {};
  world_ = Matrix::identity();
  visible_ = true;
  return true;
}

void ModelInstance::share_animation_from(std::shared_ptr<const ModelResource> anim_source) {
  anim_res_ = std::move(anim_source);
  clip_ = -1;
  time_ = {};
}

const i3d::Model* ModelInstance::animation_model() const {
  return anim_res_ ? &anim_res_->model() : &res_->model();
}

bool ModelInstance::has_animation_set() const { return !animation_model()->clips.empty(); }

const i3d::Clip* ModelInstance::clip() const {
  const i3d::Model* am = animation_model();
  if (clip_ < 0 || static_cast<std::size_t>(clip_) >= am->clips.size()) return nullptr;
  return &am->clips[clip_];
}

bool ModelInstance::set_animation(std::string_view clip_name, bool loop) {
  if (!has_animation_set()) return false;
  const int idx = animation_model()->find_clip(clip_name);
  if (idx < 0) {
    clip_ = -1;
    return false;
  }
  return set_animation_index(idx, loop);
}

bool ModelInstance::set_animation_index(int clip_index, bool loop) {
  const i3d::Model* am = animation_model();
  if (clip_index < 0 || static_cast<std::size_t>(clip_index) >= am->clips.size()) {
    clip_ = -1;
    return false;
  }
  clip_ = clip_index;
  loop_ = loop;
  time_ = i3d::start_clip(am->clips[clip_]);
  return true;
}

void ModelInstance::set_frame(float frame) {
  const i3d::Clip* c = clip();
  if (!c) return;
  time_.frame = std::clamp(frame, c->start_frame, c->end_frame);
  time_.playing = true;
  sample_current();
}

void ModelInstance::sample_current() {
  const i3d::Clip* c = clip();
  if (!c) return;
  // Tracks are accepted against THIS model's node table (a shared clip addresses nodes by id).
  i3d::sample_clip(res_->model(), *c, time_.frame, node_matrices_);
  i3d::skin_palette(res_->model(), node_matrices_, palette_);
  update_meshes();
}

void ModelInstance::advance(float delta_frames) {
  const i3d::Clip* c = clip();
  if (!c) return;
  time_ = i3d::advance_clip(*c, time_, delta_frames, loop_);
  sample_current();
}

void ModelInstance::apply_bind_pose() {
  const i3d::Model& m = res_->model();
  node_matrices_.resize(m.nodes.size());
  for (std::size_t i = 0; i < m.nodes.size(); ++i) node_matrices_[i] = m.nodes[i].bind;
  i3d::bind_palette(m, palette_);
  update_meshes();
}

const assets::Mat4& ModelInstance::node_matrix(std::uint32_t id) const {
  return id < node_matrices_.size() ? node_matrices_[id] : kZero;
}

// Per mesh node update (4 of the mesh node): static, skinned.
void ModelInstance::update_meshes() {
  std::vector<float> skinned;
  for (MeshSlot& slot : meshes_) {
    const i3d::MeshNode& mesh = slot.res->model().meshes[slot.mesh];
    if (!slot.skinned) {
      // palette[node id] (the original indexes by id; out of range reads garbage there).
      slot.node_world = slot.node_id < palette_.size() ? palette_[slot.node_id] : assets::Mat4::identity();
      continue;
    }
    for (std::size_t gi = 0; gi < mesh.groups.size(); ++gi) {
      const i3d::Group& g = mesh.groups[gi];
      auto& verts = slot.skinned_vertices[gi];
      if (verts.empty()) continue;
      i3d::skin_positions(g, slot.skin[gi], palette_, skinned);
      for (std::size_t v = 0; v < verts.size(); ++v) {
        verts[v].x = skinned[v * 3];
        verts[v].y = skinned[v * 3 + 1];
        verts[v].z = skinned[v * 3 + 2];
      }
      if (context_) {
        slot.skinned_vb[gi]->write(context_, 0, verts.data(),
                                   static_cast<std::uint32_t>(verts.size() * sizeof(ModelVertex)));
      }
    }
  }
}

// (remap) + the swap loop.
int ModelInstance::replace_meshes_from(const ModelInstance& part, std::string& error) {
  const i3d::Model& body = res_->model();
  const i3d::Model& pm = part.res_->model();
  // Part node id -> body node id of the same name (or 0xFFFF), in part node order.
  std::vector<std::pair<std::uint16_t, std::uint16_t>> table;
  for (const i3d::Node& pn : pm.nodes) {
    std::uint16_t mapped = 0xFFFF;
    for (const i3d::Node& bn : body.nodes) {
      if (iequals(pn.name, bn.name)) mapped = static_cast<std::uint16_t>(bn.id);  // last match wins
    }
    table.emplace_back(static_cast<std::uint16_t>(pn.id), mapped);
  }
  int moved = 0;
  for (const MeshSlot& src : part.meshes_) {
    // The part mesh node takes the node id of the body mesh node with the same name.
    auto it = std::find_if(meshes_.begin(), meshes_.end(),
                           [&](const MeshSlot& s) { return iequals(s.name(), src.name()); });
    if (it == meshes_.end()) {
      error += std::format("{}: mesh '{}' has no namesake in {}; ", part.res_->name(), src.name(),
                           res_->name());
      continue;
    }
    MeshSlot slot;
    slot.res = src.res;
    slot.mesh = src.mesh;
    if (!init_slot(slot, error)) return moved;
    slot.node_id = it->node_id;
    for (auto& group_skin : slot.skin) {
      for (i3d::SkinWeights& sw : group_skin) {
        for (auto& b : sw.bone) {
          for (const auto& [from, to] : table) {
            if (b == from) {
              b = to;
              break;  // part node ids are unique
            }
          }
        }
      }
    }
    meshes_.erase(it);
    meshes_.push_back(std::move(slot));
    ++moved;
  }
  update_meshes();
  return moved;
}

int ModelInstance::count_meshes_from(const ModelResource* res) const {
  return static_cast<int>(std::count_if(meshes_.begin(), meshes_.end(),
                                        [&](const MeshSlot& s) { return s.res.get() == res; }));
}

void ModelInstance::set_resource_hidden(const ModelResource* res, bool hidden) {
  auto it = std::find(hidden_.begin(), hidden_.end(), res);
  if (hidden && it == hidden_.end()) hidden_.push_back(res);
  if (!hidden && it != hidden_.end()) hidden_.erase(it);
}

void ModelInstance::draw(FfpDevice& dev, std::uint32_t alpha_ref) const {
  if (!visible_) return;
  for (std::size_t si = 0; si < meshes_.size(); ++si) {
    const int n = group_count(static_cast<int>(si));
    for (int gi = 0; gi < n; ++gi) draw_group(dev, static_cast<int>(si), gi, alpha_ref);
  }
}

int ModelInstance::group_count(int slot) const {
  const MeshSlot& s = meshes_[static_cast<std::size_t>(slot)];
  return static_cast<int>(s.res->model().meshes[s.mesh].groups.size());
}

// (WORLD for one mesh node) + (one group)
void ModelInstance::draw_group(FfpDevice& dev, int slot_index, int group_index,
                               std::uint32_t alpha_ref) const {
  if (!visible_) return;
  const bool per_node = has_animation_set();
  {
    const MeshSlot& slot = meshes_[static_cast<std::size_t>(slot_index)];
    if (std::find(hidden_.begin(), hidden_.end(), slot.res.get()) != hidden_.end()) return;
    if (per_node) {
      // * model world (static nodes); skinned nodes keep identity.
      const Matrix node = slot.skinned ? Matrix::identity() : to_matrix(slot.node_world);
      dev.set_transform(ts::WORLD, node * world_);
    } else {
      dev.set_transform(ts::WORLD, world_);
    }
    const i3d::MeshNode& mesh = slot.res->model().meshes[slot.mesh];
    {
      const std::size_t gi = static_cast<std::size_t>(group_index);
      const i3d::Group& g = mesh.groups[gi];
      const ModelResource::GroupBuffers& gb = slot.res->group(slot.mesh, static_cast<int>(gi));
      if (!gb.ib.valid()) return;
      const VertexBuffer* vb = slot.skinned ? slot.skinned_vb[gi].get() : &gb.vb;
      if (!vb || !vb->valid()) return;
      // CULLMODE: two-sided groups draw with D3DCULL_NONE, others CCW. The
      // original skips the call when its cache already holds the flag; we always set
      // it (ASSUMPTION A-R2-04).
      dev.set_render_state(rs::CULLMODE, g.material.two_sided() ? cull::NONE : cull::CCW);
      const bool blend = g.has_material && g.material.alpha_blend();
      const ManagedTexture* tex = nullptr;
      if (!g.has_material) {
        dev.set_texture(0, nullptr);
      } else {
        if (blend) {  // texture1 named
          dev.set_render_state(rs::ALPHABLENDENABLE, 1);
          dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
          dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
        }
        tex = slot.res->group_texture(slot.mesh, static_cast<int>(gi));
        if (tex && tex->color_keyed) {
          dev.set_render_state(rs::ALPHABLENDENABLE, 1);
          dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
          dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
          dev.set_render_state(rs::ALPHATESTENABLE, 1);
          dev.set_render_state(rs::ALPHAREF, alpha_ref);
          dev.set_render_state(rs::ALPHAFUNC, cmp::GREATER);
        }
        dev.set_texture(0, tex ? &tex->texture : nullptr);
      }
      dev.set_stream_source(0, vb, 0, kModelStride);
      dev.set_fvf(kModelFvf);
      dev.set_indices(&gb.ib);
      dev.draw_indexed_primitive(pt::TRIANGLELIST, 0, 0, g.vertex_count(), 0, g.triangle_count());
      if (blend) dev.set_render_state(rs::ALPHABLENDENABLE, 0);
      if (tex && tex->color_keyed) {
        dev.set_render_state(rs::ALPHABLENDENABLE, 0);
        dev.set_render_state(rs::ALPHATESTENABLE, 0);
      }
    }
  }
}

bool ModelInstance::bounds(Bounds& inout) const {
  if (!visible_) return false;
  const bool per_node = has_animation_set();
  bool any = false;
  for (const MeshSlot& slot : meshes_) {
    if (std::find(hidden_.begin(), hidden_.end(), slot.res.get()) != hidden_.end()) continue;
    const Matrix m = slot.skinned || !per_node ? world_ : to_matrix(slot.node_world) * world_;
    const auto& groups = slot.res->model().meshes[slot.mesh].groups;
    for (std::size_t gi = 0; gi < groups.size(); ++gi) {
      const auto& verts = slot.skinned ? slot.skinned_vertices[gi]
                                       : slot.res->group(slot.mesh, static_cast<int>(gi)).vertices;
      for (const ModelVertex& v : verts) {
        inout.add(v.x * m.m[0][0] + v.y * m.m[1][0] + v.z * m.m[2][0] + m.m[3][0],
                  v.x * m.m[0][1] + v.y * m.m[1][1] + v.z * m.m[2][1] + m.m[3][1],
                  v.x * m.m[0][2] + v.y * m.m[1][2] + v.z * m.m[2][2] + m.m[3][2]);
        any = true;
      }
    }
  }
  return any;
}

// ---------------------------------------------------------------- scene lighting

SceneLighting char_select_lighting() {
  SceneLighting s;
  s.material.diffuse = {1, 1, 1, 1};
  s.material.ambient = {1, 1, 1, 1};
  // AMBIENT = ftol(c * 255) per channel.
  s.ambient = 0x00B2B2B2;
  Light l;  // defaults: DIRECTIONAL, diffuse (1, 1, 1)
  l.type = light::DIRECTIONAL;
  l.diffuse = {1, 1, 1, 0};
  const float inv = 1.0f / std::sqrt(2.0f);  // (0, -1, 1), normalised
  l.direction[0] = 0;
  l.direction[1] = -inv;
  l.direction[2] = inv;
  s.lights.push_back(l);
  return s;
}

// (the per-frame scene state of the D3D application object).
void apply_scene_lighting(FfpDevice& dev, const SceneLighting& lighting) {
  dev.set_material(lighting.material);
  for (std::size_t i = 0; i < lighting.lights.size(); ++i) {
    dev.set_light(static_cast<std::uint32_t>(i), lighting.lights[i]);
    dev.light_enable(static_cast<std::uint32_t>(i), true);
  }
  dev.set_render_state(rs::AMBIENT, lighting.ambient);
  dev.set_render_state(rs::LIGHTING, 1);
  dev.set_texture_stage_state(0, tss::COLOROP, top::MODULATE);
  dev.set_texture_stage_state(0, tss::COLORARG1, ta::TEXTURE);
  dev.set_texture_stage_state(0, tss::COLORARG2, ta::CURRENT);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
}

}  // namespace fc::render
