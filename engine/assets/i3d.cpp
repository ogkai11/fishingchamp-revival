#include "engine/assets/i3d.h"

#include <cstring>
#include <format>
#include <string>

#include "engine/assets/i3d_anim.h"
#include "engine/core/text.h"

namespace fc::assets::i3d {

namespace {

// Bounds-checked little-endian cursor over the file. Every read that would run past `end`
// fails (the original's CIGDFile::Read returns 0 there and the loader gives up).
class Reader {
 public:
  Reader(std::span<const std::uint8_t> data, std::string& error) : data_(data), error_(error) {}

  std::size_t pos() const { return pos_; }
  void seek(std::size_t p) { pos_ = p; }

  bool fail(const std::string& what) {
    if (error_.empty()) error_ = std::format("{} at offset {}", what, pos_);
    return false;
  }

  bool bytes(void* dst, std::size_t n, std::size_t limit) {
    if (n > limit || pos_ > limit - n) return fail(std::format("truncated read of {} bytes", n));
    std::memcpy(dst, data_.data() + pos_, n);
    pos_ += n;
    return true;
  }
  template <class T>
  bool value(T& out, std::size_t limit) {
    return bytes(&out, sizeof(T), limit);
  }

  // [u16 id][u32 size]. The size includes the header.
  struct Chunk {
    std::uint16_t id = 0;
    std::uint32_t size = 0;
    std::size_t start = 0;  // header offset
    std::size_t body() const { return start + 6; }
    std::size_t end() const { return start + size; }
  };
  bool chunk(Chunk& c, std::size_t limit) {
    c.start = pos_;
    if (!value(c.id, limit) || !value(c.size, limit)) return false;
    if (c.size < 6 || c.size > limit - c.start) {
      pos_ = c.start;
      return fail(std::format("chunk {:04X} has bad size {}", c.id, c.size));
    }
    return true;
  }
  // header without consuming it.
  bool peek(Chunk& c, std::size_t limit) {
    const std::size_t save = pos_;
    const bool ok = chunk(c, limit);
    pos_ = save;
    return ok;
  }

  // Fixed-size, NUL-padded string field.
  bool fixed_string(std::string& out, std::size_t n, std::size_t limit) {
    if (n > limit || pos_ > limit - n) return fail("truncated string");
    const char* p = reinterpret_cast<const char*>(data_.data() + pos_);
    out.assign(p, strnlen(p, n));
    pos_ += n;
    return true;
  }
  // NUL-terminated string.
  bool c_string(std::string& out, std::size_t limit) {
    const std::size_t start = pos_;
    while (pos_ < limit && data_[pos_] != 0) ++pos_;
    if (pos_ >= limit) return fail("unterminated string");
    out.assign(reinterpret_cast<const char*>(data_.data() + start), pos_ - start);
    ++pos_;
    return true;
  }

  std::span<const std::uint8_t> slice(std::size_t off, std::size_t n) const {
    return data_.subspan(off, n);
  }

 private:
  std::span<const std::uint8_t> data_;
  std::string& error_;
  std::size_t pos_ = 0;
};

using Chunk = Reader::Chunk;

class Loader {
 public:
  Loader(std::span<const std::uint8_t> data, Model& model, std::string& error,
         const ParseOptions& options)
      : r_(data, error), size_(data.size()), model_(model), options_(options), error_(error) {}

  bool run();

 private:
  bool expect_u32_chunk(std::uint16_t id, std::uint32_t value, const char* what, std::size_t limit);
  bool textures(const Chunk& c);
  bool scene(const Chunk& c);
  bool node_table(std::size_t limit);
  bool mesh_nodes(const Chunk& c);
  bool mesh_node(const Chunk& c);
  bool group(const Chunk& c, MeshNode& node);
  bool material(const Chunk& c, Group& g);
  bool geometry(const Chunk& c, Group& g, bool skinned);
  bool animations(const Chunk& c);
  bool animation(const Chunk& c);
  bool anim_data(const Chunk& c, Clip& clip);
  void note(std::string text) { model_.notes.push_back(std::move(text)); }
  void resolve_textures();

  Reader r_;
  std::size_t size_;
  Model& model_;
  const ParseOptions& options_;
  std::string& error_;
};

bool Loader::expect_u32_chunk(std::uint16_t id, std::uint32_t value, const char* what,
                              std::size_t limit) {
  Chunk c;
  if (!r_.chunk(c, limit)) return false;
  std::uint32_t v = 0;
  if (!r_.value(v, c.end())) return false;
  if (v != value) {
    return r_.fail(std::format("{} chunk {:04X}: value 0x{:08X}, expected 0x{:08X}", what, c.id, v,
                               value));
  }
  if (c.id != id) note(std::format("{} chunk has id {:04X} (expected {:04X})", what, c.id, id));
  r_.seek(c.end());
  return true;
}

// the fixed sequence of the six top-level readers.
bool Loader::run() {
  // marker and version (chunk ids are not checked, values are).
  if (!expect_u32_chunk(kChunkMarker, kMarker, "marker", size_)) return false;
  if (!expect_u32_chunk(kChunkVersion, kVersion, "version", size_)) return false;
  model_.version = kVersion;

  // one chunk; aa01 is walked, anything else is skipped.
  Chunk c;
  if (!r_.chunk(c, size_)) return false;
  if (c.id == kChunkTextures) {
    if (!textures(c)) return false;
  } else {
    note(std::format("top-level chunk {:04X} where aa01 was expected: skipped", c.id));
  }
  r_.seek(c.end());

  // bb00 is mandatory.
  if (!r_.chunk(c, size_)) return false;
  if (c.id != kChunkScene) return r_.fail(std::format("expected scene chunk BB00, got {:04X}", c.id));
  if (!scene(c)) return false;
  r_.seek(c.end());

  // cc00 is walked; anything else is skipped.
  if (!r_.chunk(c, size_)) return false;
  if (c.id == kChunkAnims) {
    if (!animations(c)) return false;
  } else {
    note(std::format("top-level chunk {:04X} where CC00 was expected: skipped", c.id));
  }
  r_.seek(c.end());

  // dd00. Its optional children (dd01..dd06: an alternative texture block)
  // never occur in the shipped files; they are skipped and noted.
  if (!r_.chunk(c, size_)) return false;
  if (c.id != kChunkEnd || c.size != 6) {
    note(std::format("end chunk {:04X} with {} body bytes: skipped", c.id, c.size - 6));
  }
  r_.seek(c.end());
  if (r_.pos() != size_) note(std::format("{} bytes after the end chunk", size_ - r_.pos()));

  resolve_textures();
  return true;
}

// (recursive): path + embedded file.
bool Loader::textures(const Chunk& c) {
  r_.seek(c.body());
  while (r_.pos() < c.end()) {
    Chunk t;
    if (!r_.chunk(t, c.end())) return false;
    if (t.id != kChunkTexture) {
      note(std::format("chunk {:04X} in the texture table: skipped", t.id));
      r_.seek(t.end());
      continue;
    }
    Texture tex;
    // reads the next chunk header and 512 bytes, whatever the id; reads the
    // next chunk header and its whole body as the file.
    Chunk p;
    if (!r_.chunk(p, t.end())) return false;
    if (p.id != kChunkTexturePath) note(std::format("texture path chunk has id {:04X}", p.id));
    if (!r_.fixed_string(tex.path, 0x200, p.end())) return false;
    r_.seek(p.end());
    Chunk d;
    if (!r_.chunk(d, t.end())) return false;
    if (d.id != kChunkTextureData) note(std::format("texture data chunk has id {:04X}", d.id));
    tex.data_offset = static_cast<std::uint32_t>(d.body());
    tex.data_size = d.size - 6;
    tex.key = path_key(tex.path);
    const auto bytes = r_.slice(d.body(), tex.data_size);
    if (options_.decode_textures) {
      tex.decoded = decode_image(bytes, tex.image, tex.decode_error, tex.key);
    }
    if (options_.keep_texture_bytes) tex.data.assign(bytes.begin(), bytes.end());
    model_.textures.push_back(std::move(tex));
    r_.seek(t.end());
  }
  return true;
}

// bb01 (256-byte name) must follow, then bb02 whose body is read in the fixed
// order: 1000 marker, 2000 version, 3000 node table, one 4000 chunk.
bool Loader::scene(const Chunk& c) {
  r_.seek(c.body());
  Chunk n;
  if (!r_.chunk(n, c.end())) return false;
  if (n.id != kChunkSceneName) return r_.fail(std::format("expected BB01, got {:04X}", n.id));
  if (!r_.fixed_string(model_.scene_name, 0x100, n.end())) return false;
  r_.seek(n.end());
  Chunk b;
  if (!r_.chunk(b, c.end())) return false;
  if (b.id != kChunkSceneBody) return r_.fail(std::format("expected BB02, got {:04X}", b.id));
  // returns 0 for an empty body.
  if (b.size == 6) return r_.fail("empty scene body");
  if (!expect_u32_chunk(kChunkBodyMarker, kSceneMarker, "scene marker", b.end())) return false;
  if (!expect_u32_chunk(kChunkBodyVersion, kBodyVersion, "scene version", b.end())) return false;
  if (!node_table(b.end())) return false;
  Chunk m;
  if (!r_.chunk(m, b.end())) return false;
  if (m.id == kChunkMeshNodes) {
    if (!mesh_nodes(m)) return false;
  } else {
    note(std::format("scene chunk {:04X} where 4000 was expected: ignored", m.id));
  }
  r_.seek(m.end());
  if (r_.pos() != b.end()) note(std::format("{} unread bytes in the scene body", b.end() - r_.pos()));
  if (b.end() != c.end()) note("extra chunks after BB02");
  return true;
}

// u32 count, count x 100-byte records. Builds bind and inverse bind matrices.
bool Loader::node_table(std::size_t limit) {
  Chunk c;
  if (!r_.chunk(c, limit)) return false;
  if (c.id != kChunkNodeTable) note(std::format("node table chunk has id {:04X}", c.id));
  std::uint32_t count = 0;
  if (!r_.value(count, c.end())) return false;
  if (count > (c.end() - r_.pos()) / 100) return r_.fail(std::format("node table count {} too big", count));
  model_.nodes.resize(count);
  for (Node& node : model_.nodes) {
    const std::size_t rec = r_.pos();
    if (!r_.value(node.id, c.end()) || !r_.value(node.parent, c.end())) return false;
    if (!r_.fixed_string(node.name, 64, c.end())) return false;  // +0x08
    for (float& f : node.pos) {
      if (!r_.value(f, c.end())) return false;  // +0x48
    }
    for (float& f : node.quat) {
      if (!r_.value(f, c.end())) return false;  // +0x54
    }
    r_.seek(rec + 100);
    node.bind = quat_to_matrix(node.quat);
    node.bind.m[3][0] = node.pos[0];
    node.bind.m[3][1] = node.pos[1];
    node.bind.m[3][2] = node.pos[2];
    node.inv_bind = inverse(node.bind);
  }
  if (r_.pos() != c.end()) note(std::format("{} bytes after the node records", c.end() - r_.pos()));
  r_.seek(c.end());
  return true;
}

// case 0x4000: 4100 / 4200 children, others skipped.
bool Loader::mesh_nodes(const Chunk& c) {
  r_.seek(c.body());
  while (r_.pos() < c.end()) {
    Chunk n;
    if (!r_.chunk(n, c.end())) return false;
    if (n.id == kChunkStaticNode || n.id == kChunkSkinnedNode) {
      if (!mesh_node(n)) return false;
    } else {
      note(std::format("chunk {:04X} in 4000: skipped", n.id));
    }
    r_.seek(n.end());
  }
  return true;
}

// case 0x4100/0x4200: u16 node id, NUL-terminated name, 5000 groups.
bool Loader::mesh_node(const Chunk& c) {
  MeshNode node;
  node.skinned = c.id == kChunkSkinnedNode;
  r_.seek(c.body());
  if (!r_.value(node.node_id, c.end())) return false;
  if (!r_.c_string(node.name, c.end())) return false;
  while (r_.pos() < c.end()) {
    Chunk g;
    if (!r_.chunk(g, c.end())) return false;
    if (g.id == kChunkGroup) {
      if (!group(g, node)) return false;
    } else {
      note(std::format("chunk {:04X} in mesh node: skipped", g.id));
    }
    r_.seek(g.end());
  }
  model_.meshes.push_back(std::move(node));
  return true;
}

// case 0x5000: u16 group id, then 5100 / 5400 children (others skipped).
// A group without positions or faces is deleted (validation).
bool Loader::group(const Chunk& c, MeshNode& node) {
  Group g;
  r_.seek(c.body());
  if (!r_.value(g.id, c.end())) return false;
  bool has_geometry = false;
  while (r_.pos() < c.end()) {
    Chunk s;
    if (!r_.chunk(s, c.end())) return false;
    if (s.id == kChunkMaterial) {
      if (!material(s, g)) return false;
    } else if (s.id == kChunkGeometry) {
      if (!geometry(s, g, node.skinned)) return false;
      has_geometry = true;
    } else {
      note(std::format("chunk {:04X} in group: skipped", s.id));
    }
    r_.seek(s.end());
  }
  if (!has_geometry) {
    note(std::format("group {} of node '{}' has no geometry: dropped", g.id, node.name));
    return true;
  }
  node.groups.push_back(std::move(g));
  return true;
}

// case 0x5100: 0x100-byte record.
bool Loader::material(const Chunk& c, Group& g) {
  r_.seek(c.body());
  Material& m = g.material;
  if (!r_.fixed_string(m.name, 0x74, c.end())) return false;
  if (!r_.value(m.flags, c.end())) return false;          // +0x74
  if (!r_.value(m.uv_scale[0], c.end())) return false;    // +0x78
  if (!r_.value(m.uv_scale[1], c.end())) return false;    // +0x7C
  if (!r_.fixed_string(m.texture0, 64, c.end())) return false;  // +0x80
  if (!r_.fixed_string(m.texture1, 64, c.end())) return false;  // +0xC0
  g.has_material = true;
  return true;
}

// case 0x5400: u32 N, N positions, N normals, N UVs (scaled by the material's
// uv scale as read so far: 0 before any 5100, like the original's zero-initialised group),
// N skin records when the node is 4200, u32 M, M triangles (3 x u32).
bool Loader::geometry(const Chunk& c, Group& g, bool skinned) {
  r_.seek(c.body());
  std::uint32_t n = 0;
  if (!r_.value(n, c.end())) return false;
  const std::size_t per_vertex = 12 + 12 + 8 + (skinned ? 24 : 0);
  if (n > (c.end() - r_.pos()) / per_vertex) return r_.fail(std::format("vertex count {} too big", n));
  g.positions.resize(static_cast<std::size_t>(n) * 3);
  g.normals.resize(static_cast<std::size_t>(n) * 3);
  g.uvs.resize(static_cast<std::size_t>(n) * 2);
  if (!r_.bytes(g.positions.data(), g.positions.size() * 4, c.end())) return false;
  if (!r_.bytes(g.normals.data(), g.normals.size() * 4, c.end())) return false;
  if (!r_.bytes(g.uvs.data(), g.uvs.size() * 4, c.end())) return false;
  const float su = g.has_material ? g.material.uv_scale[0] : 0.0f;
  const float sv = g.has_material ? g.material.uv_scale[1] : 0.0f;
  for (std::size_t i = 0; i < g.uvs.size(); i += 2) {
    g.uvs[i] = su * g.uvs[i];
    g.uvs[i + 1] = sv * g.uvs[i + 1];
  }
  if (skinned) {
    g.skin.resize(n);
    for (SkinWeights& s : g.skin) {
      for (auto& b : s.bone) {
        if (!r_.value(b, c.end())) return false;
      }
      for (auto& w : s.weight) {
        if (!r_.value(w, c.end())) return false;
      }
    }
  }
  std::uint32_t m = 0;
  if (!r_.value(m, c.end())) return false;
  if (m > (c.end() - r_.pos()) / 12) return r_.fail(std::format("triangle count {} too big", m));
  g.indices.resize(static_cast<std::size_t>(m) * 3);
  if (!r_.bytes(g.indices.data(), g.indices.size() * 4, c.end())) return false;
  if (r_.pos() != c.end()) note(std::format("{} bytes after the geometry", c.end() - r_.pos()));
  return true;
}

// (recursive): cc01 children, others skipped.
bool Loader::animations(const Chunk& c) {
  r_.seek(c.body());
  while (r_.pos() < c.end()) {
    Chunk a;
    if (!r_.chunk(a, c.end())) return false;
    if (a.id == kChunkAnim) {
      if (!animation(a)) return false;
    } else {
      note(std::format("chunk {:04X} in CC00: skipped", a.id));
    }
    r_.seek(a.end());
  }
  return true;
}

// (path chunk: header + 512 bytes) then (body chunk) ->
// in animation mode: 1000 marker, 2000 version, 6000 data.
bool Loader::animation(const Chunk& c) {
  Clip clip;
  r_.seek(c.body());
  Chunk p;
  if (!r_.chunk(p, c.end())) return false;
  if (p.id != kChunkAnimPath) note(std::format("clip path chunk has id {:04X}", p.id));
  if (!r_.fixed_string(clip.path, 0x200, p.end())) return false;
  clip.name = path_stem(clip.path);
  r_.seek(p.end());
  Chunk b;
  if (!r_.chunk(b, c.end())) return false;
  if (b.id != kChunkAnimBody) note(std::format("clip body chunk has id {:04X}", b.id));
  if (b.size == 6) return r_.fail("empty clip body");  // returns 0
  if (!expect_u32_chunk(kChunkBodyMarker, kAnimMarker, "clip marker", b.end())) return false;
  if (!expect_u32_chunk(kChunkBodyVersion, kBodyVersion, "clip version", b.end())) return false;
  Chunk d;
  if (!r_.chunk(d, b.end())) return false;
  if (d.id == kChunkAnimData) {
    if (!anim_data(d, clip)) return false;
  } else {
    note(std::format("clip chunk {:04X} where 6000 was expected: ignored", d.id));
  }
  model_.clips.push_back(std::move(clip));
  return true;
}

// f32 start, f32 end, u32 bone count, bone records (u32 node id, u8 has_pos,
// u8 has_rot, u8 has_scale, u8 pad), then u32 + pos keys (16 B), u32 + rot keys (20 B),
// [u32 + scale keys (16 B)], u32 + per-bone pos counts, u32 + per-bone rot counts,
// [u32 + per-bone scale counts]. The scale blocks exist iff the FIRST bone has has_scale.
// Keys are handed out in bone order: a bone with a flag takes the next count from its list and
// that many keys from its key array.
bool Loader::anim_data(const Chunk& c, Clip& clip) {
  r_.seek(c.body());
  const std::size_t end = c.end();
  std::uint32_t bones = 0;
  if (!r_.value(clip.start_frame, end) || !r_.value(clip.end_frame, end) || !r_.value(bones, end)) {
    return false;
  }
  if (bones > (end - r_.pos()) / 8) return r_.fail(std::format("bone count {} too big", bones));
  struct BoneRec {
    std::uint32_t id;
    std::uint8_t pos, rot, scale, pad;
  };
  std::vector<BoneRec> recs(bones);
  for (BoneRec& b : recs) {
    if (!r_.value(b.id, end) || !r_.value(b.pos, end) || !r_.value(b.rot, end) ||
        !r_.value(b.scale, end) || !r_.value(b.pad, end)) {
      return false;
    }
  }
  const bool scale_blocks = !recs.empty() && recs[0].scale != 0;

  auto read_count = [&](std::uint32_t& n, std::size_t elem) {
    if (!r_.value(n, end)) return false;
    if (n > (end - r_.pos()) / elem) return r_.fail(std::format("list count {} too big", n));
    return true;
  };
  auto read_vec_keys = [&](std::vector<KeyVec3>& keys) {
    std::uint32_t n = 0;
    if (!read_count(n, 16)) return false;
    keys.resize(n);
    for (KeyVec3& k : keys) {
      if (!r_.value(k.frame, end)) return false;
      for (float& f : k.v) {
        if (!r_.value(f, end)) return false;
      }
    }
    return true;
  };
  auto read_counts = [&](std::vector<std::uint32_t>& counts) {
    std::uint32_t n = 0;
    if (!read_count(n, 4)) return false;
    counts.resize(n);
    return n == 0 || r_.bytes(counts.data(), static_cast<std::size_t>(n) * 4, end);
  };

  std::vector<KeyVec3> pos_keys, scale_keys;
  std::vector<KeyQuat> rot_keys;
  std::vector<std::uint32_t> pos_counts, rot_counts, scale_counts;
  if (!read_vec_keys(pos_keys)) return false;
  {
    std::uint32_t n = 0;
    if (!read_count(n, 20)) return false;
    rot_keys.resize(n);
    for (KeyQuat& k : rot_keys) {
      if (!r_.value(k.frame, end)) return false;
      for (float& f : k.q) {
        if (!r_.value(f, end)) return false;
      }
    }
  }
  if (scale_blocks && !read_vec_keys(scale_keys)) return false;
  if (!read_counts(pos_counts) || !read_counts(rot_counts)) return false;
  if (scale_blocks && !read_counts(scale_counts)) return false;
  if (r_.pos() != end) note(std::format("{} bytes after the clip data", end - r_.pos()));

  std::size_t pc = 0, rc = 0, sc = 0;  // next count index per list
  std::size_t pk = 0, rk = 0, sk = 0;  // next key index per list
  auto take = [&](auto& dst, const auto& src, std::size_t& key_cursor,
                  const std::vector<std::uint32_t>& counts, std::size_t& count_cursor) {
    if (count_cursor >= counts.size()) return r_.fail("per-bone key count list too short");
    const std::uint32_t n = counts[count_cursor++];
    if (n > src.size() - key_cursor) return r_.fail("per-bone key count past the key list");
    dst.assign(src.begin() + static_cast<std::ptrdiff_t>(key_cursor),
               src.begin() + static_cast<std::ptrdiff_t>(key_cursor + n));
    key_cursor += n;
    return true;
  };
  clip.tracks.resize(bones);
  for (std::uint32_t i = 0; i < bones; ++i) {
    Track& t = clip.tracks[i];
    t.node_id = recs[i].id;
    t.has_pos = recs[i].pos != 0;
    t.has_rot = recs[i].rot != 0;
    t.has_scale = recs[i].scale != 0;
    if (t.has_pos && !take(t.pos, pos_keys, pk, pos_counts, pc)) return false;
    if (t.has_rot && !take(t.rot, rot_keys, rk, rot_counts, rc)) return false;
    if (t.has_scale) {
      if (!scale_blocks) return r_.fail("bone has scale keys but the first bone has none");
      if (!take(t.scale, scale_keys, sk, scale_counts, sc)) return false;
    }
  }
  if (pk != pos_keys.size() || rk != rot_keys.size() || sk != scale_keys.size()) {
    note(std::format("clip '{}': keys not handed to any bone", clip.name));
  }
  return true;
}

void Loader::resolve_textures() {
  for (MeshNode& node : model_.meshes) {
    for (Group& g : node.groups) {
      if (!g.has_material) continue;
      if (!g.material.texture0.empty()) g.material.texture0_index = model_.find_texture(path_key(g.material.texture0));
      if (!g.material.texture1.empty()) g.material.texture1_index = model_.find_texture(path_key(g.material.texture1));
    }
  }
}

// _splitpath parts of a Windows path: directory = up to the last '\' '/' or ':', extension =
// from the last '.' of the file part. cp949 trail bytes can equal '\\' (0x5C), so lead bytes
// skip their trail byte like the multibyte-aware CRT does.
void split_path(std::string_view path, std::string_view& fname, std::string_view& ext) {
  std::size_t file_start = 0;
  for (std::size_t i = 0; i < path.size(); ++i) {
    const auto ch = static_cast<unsigned char>(path[i]);
    if (fc::text::cp949_is_lead_byte(ch) && i + 1 < path.size()) {
      ++i;
      continue;
    }
    if (ch == '\\' || ch == '/' || ch == ':') file_start = i + 1;
  }
  const std::string_view file = path.substr(file_start);
  std::size_t dot = std::string_view::npos;
  for (std::size_t i = 0; i < file.size(); ++i) {
    const auto ch = static_cast<unsigned char>(file[i]);
    if (fc::text::cp949_is_lead_byte(ch) && i + 1 < file.size()) {
      ++i;
      continue;
    }
    if (ch == '.') dot = i;
  }
  fname = file.substr(0, dot);
  ext = dot == std::string_view::npos ? std::string_view{} : file.substr(dot);
}

}  // namespace

std::string path_key(std::string_view path) {
  std::string_view fname, ext;
  split_path(path, fname, ext);
  return std::string(fname) + std::string(ext);
}

std::string path_stem(std::string_view path) {
  std::string_view fname, ext;
  split_path(path, fname, ext);
  return std::string(fname);
}

int Model::find_texture(std::string_view key) const {
  for (std::size_t i = 0; i < textures.size(); ++i) {
    if (textures[i].key == key) return static_cast<int>(i);
  }
  return -1;
}

int Model::find_node(std::uint32_t id) const {
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    if (nodes[i].id == id) return static_cast<int>(i);
  }
  return -1;
}

int Model::find_clip(std::string_view name) const {
  auto lower = [](std::string_view s) {
    std::string r(s);
    for (char& ch : r) {
      if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return r;
  };
  const std::string want = lower(name);
  for (std::size_t i = 0; i < clips.size(); ++i) {
    if (lower(clips[i].name) == want) return static_cast<int>(i);
  }
  return -1;
}

std::uint32_t Model::vertex_count() const {
  std::uint32_t n = 0;
  for (const MeshNode& m : meshes) {
    for (const Group& g : m.groups) n += g.vertex_count();
  }
  return n;
}

std::uint32_t Model::triangle_count() const {
  std::uint32_t n = 0;
  for (const MeshNode& m : meshes) {
    for (const Group& g : m.groups) n += g.triangle_count();
  }
  return n;
}

bool parse_i3d(std::span<const std::uint8_t> data, Model& out, std::string& error,
               const ParseOptions& options) {
  out = Model{};
  error.clear();
  Loader loader(data, out, error, options);
  if (!loader.run()) {
    if (error.empty()) error = "malformed i3d";
    return false;
  }
  return true;
}

}  // namespace fc::assets::i3d
