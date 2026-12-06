// A3 unit tests: the I3D parser on hand-built files and the ported animation math.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "engine/assets/i3d.h"
#include "engine/assets/i3d_anim.h"

using namespace fc::assets;
using namespace fc::assets::i3d;
using Bytes = std::vector<std::uint8_t>;
using Catch::Approx;

namespace {

// ---------------------------------------------------------------- tiny chunk writer
struct W {
  Bytes b;
  void u8(std::uint8_t v) { b.push_back(v); }
  void u16(std::uint16_t v) { put(&v, 2); }
  void u32(std::uint32_t v) { put(&v, 4); }
  void f32(float v) { put(&v, 4); }
  void put(const void* p, std::size_t n) {
    const auto* c = static_cast<const std::uint8_t*>(p);
    b.insert(b.end(), c, c + n);
  }
  void fixed(const std::string& s, std::size_t n) {
    Bytes f(n, 0);
    std::memcpy(f.data(), s.data(), std::min(n - 1, s.size()));
    b.insert(b.end(), f.begin(), f.end());
  }
  void cstr(const std::string& s) {
    put(s.data(), s.size());
    u8(0);
  }
  // Opens a chunk; returns the header offset for close().
  std::size_t open(std::uint16_t id) {
    const std::size_t at = b.size();
    u16(id);
    u32(0);
    return at;
  }
  void close(std::size_t at) {
    const auto size = static_cast<std::uint32_t>(b.size() - at);
    std::memcpy(&b[at + 2], &size, 4);
  }
  void u32_chunk(std::uint16_t id, std::uint32_t v) {
    const auto c = open(id);
    u32(v);
    close(c);
  }
};

// 2x1 TGA, 32 bpp, top-left origin.
Bytes tiny_tga() {
  W w;
  const std::uint8_t header[18] = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 1, 0, 32, 0x28};
  w.put(header, 18);
  const std::uint8_t px[8] = {255, 0, 0, 255, 0, 255, 0, 128};
  w.put(px, 8);
  return w.b;
}

void quat_from_axis_angle(float ax, float ay, float az, float angle, float q[4]) {
  const float s = std::sin(angle / 2);
  q[0] = ax * s;
  q[1] = ay * s;
  q[2] = az * s;
  q[3] = std::cos(angle / 2);
}

// Two nodes (root + a bone 1 unit up the Y axis), one skinned triangle, one clip of frames
// 10..20 that turns the bone 90 degrees about Z.
Bytes sample_file(bool with_scale = false, std::uint32_t marker = kMarker) {
  W w;
  w.u32_chunk(kChunkMarker, marker);
  w.u32_chunk(kChunkVersion, kVersion);
  {
    const auto t = w.open(kChunkTextures);
    const auto e = w.open(kChunkTexture);
    const auto p = w.open(kChunkTexturePath);
    w.fixed("D:\\work\\maps\\Skin_01.tga", 0x200);
    w.close(p);
    const auto d = w.open(kChunkTextureData);
    const Bytes tga = tiny_tga();
    w.put(tga.data(), tga.size());
    w.close(d);
    w.close(e);
    w.close(t);
  }
  {
    const auto sc = w.open(kChunkScene);
    const auto nm = w.open(kChunkSceneName);
    w.fixed("Scene Root", 0x100);
    w.close(nm);
    const auto body = w.open(kChunkSceneBody);
    w.u32_chunk(kChunkBodyMarker, kSceneMarker);
    w.u32_chunk(kChunkBodyVersion, kBodyVersion);
    const auto nt = w.open(kChunkNodeTable);
    w.u32(2);
    const struct {
      std::uint32_t id;
      std::int32_t parent;
      const char* name;
      float pos[3];
    } nodes[2] = {{0, -1, "Root", {0, 0, 0}}, {1, 0, "Bone01", {0, 1, 0}}};
    for (const auto& n : nodes) {
      w.u32(n.id);
      w.u32(static_cast<std::uint32_t>(n.parent));
      w.fixed(n.name, 64);
      for (float f : n.pos) w.f32(f);
      w.f32(0);
      w.f32(0);
      w.f32(0);
      w.f32(1);  // record = 0x48 + 12 + 16 = 100 bytes
    }
    w.close(nt);
    const auto mn = w.open(kChunkMeshNodes);
    const auto sk = w.open(kChunkSkinnedNode);
    w.u16(5);
    w.cstr("Body");
    const auto g = w.open(kChunkGroup);
    w.u16(0);
    const auto mat = w.open(kChunkMaterial);
    w.fixed("Mat #1", 0x74);
    w.u32(1);       // two-sided
    w.f32(2.0f);    // uv scale U
    w.f32(0.5f);    // uv scale V
    w.fixed("Skin_01.tga", 64);
    w.fixed("Skin_01.tga", 64);
    w.close(mat);
    const auto geo = w.open(kChunkGeometry);
    w.u32(3);
    const float pos[9] = {0, 1, 0, 1, 1, 0, 0, 0, 0};
    for (float f : pos) w.f32(f);
    for (int i = 0; i < 3; ++i) {
      w.f32(0);
      w.f32(0);
      w.f32(1);
    }
    const float uv[6] = {0.5f, 1, 1, 1, 0, 0};
    for (float f : uv) w.f32(f);
    const std::uint16_t bones[3][4] = {{1, 0, 0, 0}, {1, 0, 0, 0}, {0, 1, 0, 0}};
    const float weights[3][4] = {{1, 0, 0, 0}, {0.5f, 0, 0.5f, 0}, {0.75f, 0.25f, 0, 0}};
    for (int v = 0; v < 3; ++v) {
      for (int k = 0; k < 4; ++k) w.u16(bones[v][k]);
      for (int k = 0; k < 4; ++k) w.f32(weights[v][k]);
    }
    w.u32(1);
    w.u32(0);
    w.u32(1);
    w.u32(2);
    w.close(geo);
    w.close(g);
    w.close(sk);
    w.close(mn);
    w.close(body);
    w.close(sc);
  }
  {
    const auto all = w.open(kChunkAnims);
    const auto a = w.open(kChunkAnim);
    const auto p = w.open(kChunkAnimPath);
    w.fixed("D:\\anims\\C01\\FA001.isa", 0x200);
    w.close(p);
    const auto body = w.open(kChunkAnimBody);
    w.u32_chunk(kChunkBodyMarker, kAnimMarker);
    w.u32_chunk(kChunkBodyVersion, kBodyVersion);
    const auto d = w.open(kChunkAnimData);
    w.f32(10);
    w.f32(20);
    w.u32(2);
    for (std::uint32_t id = 0; id < 2; ++id) {
      w.u32(id);
      w.u8(1);
      w.u8(1);
      w.u8(with_scale ? 1 : 0);
      w.u8(0);
    }
    // positions: root 1 key, bone 2 keys
    w.u32(3);
    for (float f : {10.f, 0.f, 0.f, 0.f}) w.f32(f);
    for (float f : {10.f, 0.f, 1.f, 0.f}) w.f32(f);
    for (float f : {20.f, 0.f, 3.f, 0.f}) w.f32(f);
    // rotations: root 1 key, bone 2 keys (identity -> 90 deg about Z)
    w.u32(3);
    float q[4];
    for (float f : {10.f, 0.f, 0.f, 0.f, 1.f}) w.f32(f);
    for (float f : {10.f, 0.f, 0.f, 0.f, 1.f}) w.f32(f);
    quat_from_axis_angle(0, 0, 1, 3.14159265f / 2, q);
    w.f32(20);
    for (float f : q) w.f32(f);
    if (with_scale) {
      w.u32(2);
      for (float f : {10.f, 1.f, 1.f, 1.f}) w.f32(f);
      for (float f : {10.f, 2.f, 2.f, 2.f}) w.f32(f);
    }
    w.u32(2);
    w.u32(1);
    w.u32(2);
    w.u32(2);
    w.u32(1);
    w.u32(2);
    if (with_scale) {
      w.u32(2);
      w.u32(1);
      w.u32(1);
    }
    w.close(d);
    w.close(body);
    w.close(a);
    w.close(all);
  }
  w.close(w.open(kChunkEnd));
  return w.b;
}

bool near(const Mat4& a, const Mat4& b, float eps = 1e-5f) {
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) {
      if (std::fabs(a.m[i][j] - b.m[i][j]) > eps) return false;
    }
  }
  return true;
}

}  // namespace

TEST_CASE("i3d.parse.sample", "[unit]") {
  const Bytes file = sample_file();
  Model m;
  std::string error;
  REQUIRE(parse_i3d(file, m, error));
  CHECK(error.empty());
  CHECK(m.notes.empty());
  CHECK(m.scene_name == "Scene Root");

  REQUIRE(m.textures.size() == 1);
  CHECK(m.textures[0].key == "Skin_01.tga");
  CHECK(m.textures[0].decoded);
  CHECK(m.textures[0].image.width == 2);
  CHECK(m.textures[0].image.argb(1, 0) == 0x8000FF00u);

  REQUIRE(m.nodes.size() == 2);
  CHECK(m.nodes[1].name == "Bone01");
  CHECK(m.nodes[1].parent == 0);
  CHECK(m.nodes[1].bind.m[3][1] == 1.0f);
  CHECK(near(mul(m.nodes[1].bind, m.nodes[1].inv_bind), Mat4::identity()));

  REQUIRE(m.meshes.size() == 1);
  const MeshNode& mn = m.meshes[0];
  CHECK(mn.skinned);
  CHECK(mn.node_id == 5);
  CHECK(mn.name == "Body");
  REQUIRE(mn.groups.size() == 1);
  const Group& g = mn.groups[0];
  CHECK(g.vertex_count() == 3);
  CHECK(g.triangle_count() == 1);
  CHECK(g.indices == std::vector<std::uint32_t>{0, 1, 2});
  REQUIRE(g.skin.size() == 3);
  CHECK(g.skin[2].bone[1] == 1);
  CHECK(g.skin[2].weight[0] == 0.75f);
  // UVs are multiplied by the material's uv scale.
  CHECK(g.uvs[0] == 1.0f);
  CHECK(g.uvs[1] == 0.5f);
  CHECK(g.material.two_sided());
  CHECK(g.material.alpha_blend());
  CHECK(g.material.texture0_index == 0);
  CHECK(g.material.texture1_index == 0);

  REQUIRE(m.clips.size() == 1);
  const Clip& c = m.clips[0];
  CHECK(c.name == "FA001");
  CHECK(m.find_clip("fa001") == 0);
  CHECK(c.start_frame == 10.0f);
  CHECK(c.end_frame == 20.0f);
  REQUIRE(c.tracks.size() == 2);
  CHECK(c.tracks[0].pos.size() == 1);
  CHECK(c.tracks[1].pos.size() == 2);
  CHECK(c.tracks[1].rot.size() == 2);
  CHECK(c.tracks[1].pos[1].v[1] == 3.0f);
  CHECK(m.vertex_count() == 3);
  CHECK(m.triangle_count() == 1);
}

TEST_CASE("i3d.parse.scale_blocks_follow_first_bone", "[unit]") {
  Model m;
  std::string error;
  REQUIRE(parse_i3d(sample_file(true), m, error));
  REQUIRE(m.clips.size() == 1);
  CHECK(m.clips[0].tracks[0].scale.size() == 1);
  CHECK(m.clips[0].tracks[1].scale.size() == 1);
  CHECK(m.clips[0].tracks[1].scale[0].v[0] == 2.0f);
  // With scale: Scale(s) * R(q), translation from the position keys.
  const Mat4 t = track_matrix(m.clips[0].tracks[1], 10.0f);
  CHECK(t.m[0][0] == Approx(2.0f));
  CHECK(t.m[3][1] == Approx(1.0f));
}

TEST_CASE("i3d.parse.rejects_bad_input", "[unit]") {
  Model m;
  std::string error;
  CHECK_FALSE(parse_i3d(sample_file(false, 0x12345678), m, error));
  CHECK(error.find("marker") != std::string::npos);

  // Every truncation fails cleanly (no crash, no out-of-range read).
  const Bytes file = sample_file();
  for (std::size_t n = 0; n < file.size(); n += 7) {
    Model t;
    std::string e;
    INFO("prefix " << n);
    CHECK_FALSE(parse_i3d(std::span(file.data(), n), t, e));
    CHECK_FALSE(e.empty());
  }
}

TEST_CASE("i3d.path_rules", "[unit]") {
  CHECK(path_key("D:\\a\\b\\C01_H008.tga") == "C01_H008.tga");
  CHECK(path_key("C01_H008.tga") == "C01_H008.tga");
  CHECK(path_stem("D:\\x\\F000100_H\\001.isa") == "001");
  CHECK(path_stem("D:/x/FA001.isa") == "FA001");
  // cp949: 0x5C as a trail byte is not a separator (0xB0 0x5C is one character).
  CHECK(path_key(std::string("D:\\\xB0\x5C.bmp")) == std::string("\xB0\x5C.bmp"));
}

TEST_CASE("i3d.math.quat_matrix_is_transposed_d3dx", "[unit]") {
  float q[4];
  quat_from_axis_angle(0, 0, 1, 3.14159265f / 2, q);
  const Mat4 r = quat_to_matrix({q[0], q[1], q[2], q[3]});
  // D3DXMatrixRotationQuaternion would give m[0][1] = +1 for +90 deg about Z; the original's
  // formula gives the transpose.
  CHECK(r.m[0][1] == Approx(-1.0f).margin(1e-6));
  CHECK(r.m[1][0] == Approx(1.0f).margin(1e-6));
  const auto p = transform_point({1, 0, 0}, r);
  CHECK(p[1] == Approx(-1.0f).margin(1e-6));
  // Zero quaternion (empty rotation list) -> identity.
  CHECK(near(quat_to_matrix({0, 0, 0, 0}), Mat4::identity()));
}

TEST_CASE("i3d.math.inverse", "[unit]") {
  float q[4];
  quat_from_axis_angle(0.6f, 0.0f, 0.8f, 0.7f, q);
  Mat4 a = quat_to_matrix({q[0], q[1], q[2], q[3]});
  a.m[3] = {3.0f, -2.0f, 5.0f, 1.0f};
  CHECK(near(mul(a, inverse(a)), Mat4::identity()));
  CHECK(near(mul(inverse(a), a), Mat4::identity()));
  Mat4 projective = Mat4::identity();
  projective.m[0][3] = 0.5f;  // not affine -> identity, like returning 0
  CHECK(near(inverse(projective), Mat4::identity(), 0.0f));
}

TEST_CASE("i3d.math.sampling", "[unit]") {
  const std::vector<KeyVec3> keys = {{10, {0, 0, 0}}, {20, {10, 20, 30}}, {30, {10, 20, 30}}};
  CHECK(sample_vec3(keys, 5)[0] == 0.0f);        // clamped to the first key
  CHECK(sample_vec3(keys, 15)[1] == Approx(10));  // linear
  CHECK(sample_vec3(keys, 20)[2] == Approx(30));
  CHECK(sample_vec3(keys, 99)[0] == 10.0f);      // clamped to the last key
  CHECK(sample_vec3({}, 1)[0] == 0.0f);

  float q[4];
  quat_from_axis_angle(0, 1, 0, 1.0f, q);
  const std::vector<KeyQuat> rk = {{0, {0, 0, 0, 1}}, {10, {q[0], q[1], q[2], q[3]}}};
  const Quat half = sample_quat(rk, 5);
  CHECK(half[1] == Approx(std::sin(0.25f)).margin(1e-6));
  CHECK(half[3] == Approx(std::cos(0.25f)).margin(1e-6));
  // Shortest path: -q is the same rotation.
  const Quat s = slerp({0, 0, 0, 1}, {-q[0], -q[1], -q[2], -q[3]}, 0.5f);
  CHECK(s[1] == Approx(std::sin(0.25f)).margin(1e-6));
}

TEST_CASE("i3d.anim.clip_and_skin", "[unit]") {
  Model m;
  std::string error;
  REQUIRE(parse_i3d(sample_file(), m, error));
  const Clip& clip = m.clips[0];

  // At the start frame the keys equal the bind pose: palette = identity, skinning = no-op.
  std::vector<Mat4> anim, palette;
  sample_clip(m, clip, clip.start_frame, anim);
  skin_palette(m, anim, palette);
  REQUIRE(palette.size() == 2);
  CHECK(near(palette[0], Mat4::identity()));
  CHECK(near(palette[1], Mat4::identity()));
  std::vector<float> skinned;
  skin_positions(m.meshes[0].groups[0], palette, skinned);
  const auto& bind_pos = m.meshes[0].groups[0].positions;
  for (std::size_t i = 0; i < skinned.size(); ++i) {
    // Vertex 1 has weights {0.5, 0, 0.5, 0}: the blend stops at the zero weight, so only half
    // of its position survives even in the bind pose (original behaviour).
    const float want = (i / 3 == 1) ? 0.5f * bind_pos[i] : bind_pos[i];
    CHECK(skinned[i] == Approx(want).margin(1e-6));
  }

  // At the end the bone sits at y = 3, turned 90 deg about Z: vertex 0 at the bone (0,1,0)
  // moves with it to (0,3,0); vertex (1,1,0) -> bone-local (1,0,0) -> rotated (0,-1,0) + (0,3,0).
  sample_clip(m, clip, clip.end_frame, anim);
  skin_palette(m, anim, palette);
  skin_positions(m.meshes[0].groups[0], palette, skinned);
  CHECK(skinned[0] == Approx(0).margin(1e-5));
  CHECK(skinned[1] == Approx(3).margin(1e-5));
  // Vertex 1: weights 0.5 (bone 1) then 0 -> the blend stops at the zero weight
  // so only half of the bone-1 position is applied: (0, 2, 0) * 0.5.
  CHECK(skinned[3] == Approx(0).margin(1e-5));
  CHECK(skinned[4] == Approx(1).margin(1e-5));

  // Untracked nodes keep the previous value (zero on first use), like the original arrays.
  std::vector<Mat4> fresh;
  Clip partial = clip;
  partial.tracks.pop_back();
  sample_clip(m, partial, 10, fresh);
  CHECK(near(fresh[1], Mat4{}, 0.0f));
}

TEST_CASE("i3d.anim.timeline_30fps", "[unit]") {
  // PLAN R2 check: a clip of frames 10..50 lasts (41 - 1) / 30 seconds at the original rate.
  Clip c;
  c.start_frame = 10;
  c.end_frame = 50;
  ClipTime t = start_clip(c);
  CHECK(t.frame == 10.0f);
  const float delta = 0.5f;  // one 1/60 s frame at 30 animation frames per second
  CHECK(delta == Approx(kFramesPerSecond / 60.0f));
  int steps = 0;
  while (t.playing && steps < 1000) {
    t = advance_clip(c, t, delta, false);
    ++steps;
  }
  // 40 frames at 30 fps = 1.333 s = 80 steps of 1/60 s (+1 step to pass the end).
  CHECK(steps == 81);
  CHECK(t.frame == 50.0f);

  // Looping jumps back to the start frame (no modulo), playing stays on.
  ClipTime l{49.5f, true};
  l = advance_clip(c, l, 1.0f, true);
  CHECK(l.frame == 10.0f);
  CHECK(l.playing);
  // Before the start: clamp and stop.
  ClipTime b = advance_clip(c, ClipTime{10.0f, true}, -1.0f, true);
  CHECK(b.frame == 10.0f);
  CHECK_FALSE(b.playing);
}
