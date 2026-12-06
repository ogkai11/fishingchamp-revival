#include "engine/assets/i3d_anim.h"

#include <cmath>

namespace fc::assets::i3d {

// matrix product (this * param).
Mat4 mul(const Mat4& a, const Mat4& b) {
  Mat4 r;
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) {
      r.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j] +
                  a.m[i][3] * b.m[3][j];
    }
  }
  return r;
}

// quaternion -> matrix (x, y, z, w in this order).
Mat4 quat_to_matrix(const Quat& q) {
  const float x = q[0], y = q[1], z = q[2], w = q[3];
  const float x2 = x + x, y2 = y + y, z2 = z + z;
  Mat4 r;
  r.m[0] = {1.0f - (z2 * z + y2 * y), y2 * x - z2 * w, z2 * x + y2 * w, 0.0f};
  r.m[1] = {y2 * x + z2 * w, 1.0f - (z2 * z + x2 * x), z2 * y - x2 * w, 0.0f};
  r.m[2] = {z2 * x - y2 * w, z2 * y + x2 * w, 1.0f - (y2 * y + x2 * x), 0.0f};
  r.m[3] = {0.0f, 0.0f, 0.0f, 1.0f};
  return r;
}

namespace {

// determinant of the 3x3 part, 0 when the matrix is not affine. The checks are
// one-sided (no fabs), as in the original. The original computes in x87 80-bit; double here.
double affine_determinant(const Mat4& m) {
  const float* f = &m.m[0][0];
  if (f[15] - 1.0f <= 1e-6f && f[3] <= 1e-6f && f[7] <= 1e-6f && f[11] <= 1e-6f) {
    const double a = f[0], b = f[1], c = f[2], d = f[4], e = f[5], g = f[6], h = f[8], i = f[9],
                 k = f[10];
    return (g * b - e * c) * h + ((e * k - g * i) * a - (k * b - i * c) * d);
  }
  return 0.0;
}

}  // namespace

// affine inverse (adjugate / determinant, then the translation row).
Mat4 inverse(const Mat4& m) {
  const double det = affine_determinant(m);
  if (det == 0.0) return Mat4::identity();
  const double inv = 1.0 / det;
  const float* f = &m.m[0][0];
  Mat4 r;
  r.m[0][0] = static_cast<float>((static_cast<double>(f[5]) * f[10] - static_cast<double>(f[6]) * f[9]) * inv);
  r.m[0][1] = static_cast<float>(-((static_cast<double>(f[1]) * f[10] - static_cast<double>(f[2]) * f[9]) * inv));
  r.m[0][2] = static_cast<float>((static_cast<double>(f[1]) * f[6] - static_cast<double>(f[5]) * f[2]) * inv);
  r.m[1][0] = static_cast<float>(-((static_cast<double>(f[10]) * f[4] - static_cast<double>(f[6]) * f[8]) * inv));
  r.m[1][1] = static_cast<float>((static_cast<double>(f[10]) * f[0] - static_cast<double>(f[2]) * f[8]) * inv);
  r.m[1][2] = static_cast<float>(-((static_cast<double>(f[6]) * f[0] - static_cast<double>(f[2]) * f[4]) * inv));
  r.m[2][0] = static_cast<float>((static_cast<double>(f[9]) * f[4] - static_cast<double>(f[5]) * f[8]) * inv);
  r.m[2][1] = static_cast<float>(-((static_cast<double>(f[9]) * f[0] - static_cast<double>(f[1]) * f[8]) * inv));
  r.m[2][2] = static_cast<float>((static_cast<double>(f[5]) * f[0] - static_cast<double>(f[1]) * f[4]) * inv);
  r.m[0][3] = r.m[1][3] = r.m[2][3] = 0.0f;
  r.m[3][0] = -(r.m[1][0] * f[13] + r.m[2][0] * f[14] + r.m[0][0] * f[12]);
  r.m[3][1] = -(r.m[1][1] * f[13] + r.m[2][1] * f[14] + r.m[0][1] * f[12]);
  r.m[3][2] = -(r.m[1][2] * f[13] + r.m[2][2] * f[14] + r.m[0][2] * f[12]);
  r.m[3][3] = 1.0f;
  return r;
}

Vec3 transform_point(const Vec3& v, const Mat4& m) {
  return {v[0] * m.m[0][0] + v[1] * m.m[1][0] + v[2] * m.m[2][0] + m.m[3][0],
          v[0] * m.m[0][1] + v[1] * m.m[1][1] + v[2] * m.m[2][1] + m.m[3][1],
          v[0] * m.m[0][2] + v[1] * m.m[1][2] + v[2] * m.m[2][2] + m.m[3][2]};
}

// (with negating the second quaternion on a negative dot product).
Quat slerp(const Quat& a, const Quat& b_in, float t) {
  Quat b = b_in;
  float cosom = a[0] * b[0] + a[3] * b[3] + a[1] * b[1] + a[2] * b[2];
  if (cosom < 0.0f) {
    cosom = -cosom;
    b = {-b[0], -b[1], -b[2], -b[3]};
  }
  double s0 = 1.0f - t;
  double s1 = t;
  if (1e-6f < 1.0f - cosom) {
    const double omega = std::acos(static_cast<double>(cosom));
    const double sinom = std::sin(omega);
    s0 = static_cast<float>(std::sin(omega * static_cast<float>(1.0f - t)) / static_cast<float>(sinom));
    s1 = std::sin(omega * t) / static_cast<float>(sinom);
  }
  return {static_cast<float>(b[0] * s1 + s0 * a[0]), static_cast<float>(b[1] * s1 + s0 * a[1]),
          static_cast<float>(b[2] * s1 + s0 * a[2]), static_cast<float>(s0 * a[3] + b[3] * s1)};
}

namespace {

// (key search from a cursor). For increasing key times the result is the
// segment k with keys[k].frame <= frame <= keys[k + 1].frame; at an exact key time either
// neighbour segment gives the same value. Caller guarantees first < frame < last.
template <class Key>
std::size_t find_segment(const std::vector<Key>& keys, float frame) {
  std::size_t lo = 0, hi = keys.size() - 1;  // keys[lo].frame < frame < keys[hi].frame
  while (hi - lo > 1) {
    const std::size_t mid = (lo + hi) / 2;
    if (keys[mid].frame < frame) {
      lo = mid;
    } else {
      hi = mid;
    }
  }
  return lo;
}

}  // namespace

Vec3 sample_vec3(const std::vector<KeyVec3>& keys, float frame) {
  if (keys.empty()) return {0.0f, 0.0f, 0.0f};
  if (frame <= keys.front().frame) return keys.front().v;
  if (keys.back().frame <= frame) return keys.back().v;
  const std::size_t k = find_segment(keys, frame);
  const KeyVec3& a = keys[k];
  const KeyVec3& b = keys[k + 1];
  const float f = (frame - a.frame) / (b.frame - a.frame);
  return {(b.v[0] - a.v[0]) * f + a.v[0], (b.v[1] - a.v[1]) * f + a.v[1],
          (b.v[2] - a.v[2]) * f + a.v[2]};
}

Quat sample_quat(const std::vector<KeyQuat>& keys, float frame) {
  if (keys.empty()) return {0.0f, 0.0f, 0.0f, 0.0f};
  if (frame <= keys.front().frame) return keys.front().q;
  if (keys.back().frame <= frame) return keys.back().q;
  const std::size_t k = find_segment(keys, frame);
  const KeyQuat& a = keys[k];
  const KeyQuat& b = keys[k + 1];
  return slerp(a.q, b.q, (frame - a.frame) / (b.frame - a.frame));
}

Mat4 track_matrix(const Track& track, float frame, const Vec3& fallback_translation) {
  Mat4 m;
  if (!track.has_scale) {
    m = quat_to_matrix(sample_quat(track.rot, frame));
  } else {
    const Vec3 s = sample_vec3(track.scale, frame);
    m = Mat4::identity();  // identity with the scale on the diagonal
    m.m[0][0] = s[0];
    m.m[1][1] = s[1];
    m.m[2][2] = s[2];
    if (track.has_rot) m = mul(m, quat_to_matrix(sample_quat(track.rot, frame)));
  }
  const Vec3 t = track.has_pos ? sample_vec3(track.pos, frame) : fallback_translation;
  m.m[3][0] = t[0];
  m.m[3][1] = t[1];
  m.m[3][2] = t[2];
  return m;
}

// (+ the track acceptance).
void sample_clip(const Model& model, const Clip& clip, float frame, std::vector<Mat4>& node_matrices) {
  const std::size_t n = model.nodes.size();
  if (node_matrices.size() != n) node_matrices.assign(n, Mat4{});  // zero, like
  for (const Track& track : clip.tracks) {
    const int entry = model.find_node(track.node_id);
    if (entry < 0 || model.nodes[static_cast<std::size_t>(entry)].parent == -999) continue;
    if (track.node_id >= n) continue;  // the original indexes its matrix array by node id
    const Node& node = model.nodes[static_cast<std::size_t>(entry)];
    node_matrices[track.node_id] = track_matrix(track, frame, node.pos);
  }
}

// palette[i] = node[i] inverse bind * animated[i].
void skin_palette(const Model& model, const std::vector<Mat4>& node_matrices,
                  std::vector<Mat4>& palette) {
  const std::size_t n = model.nodes.size();
  palette.resize(n);
  for (std::size_t i = 0; i < n; ++i) {
    palette[i] = i < node_matrices.size() ? mul(model.nodes[i].inv_bind, node_matrices[i])
                                          : Mat4::identity();
  }
}

void bind_palette(const Model& model, std::vector<Mat4>& palette) {
  std::vector<Mat4> bind(model.nodes.size());
  for (std::size_t i = 0; i < bind.size(); ++i) bind[i] = model.nodes[i].bind;
  skin_palette(model, bind, palette);
}

void skin_positions(const Group& group, const std::vector<Mat4>& palette, std::vector<float>& out) {
  skin_positions(group, group.skin, palette, out);
}

void skin_positions(const Group& group, const std::vector<SkinWeights>& skin,
                    const std::vector<Mat4>& palette, std::vector<float>& out) {
  const std::uint32_t count = group.vertex_count();
  out.assign(static_cast<std::size_t>(count) * 3, 0.0f);
  if (skin.size() != count) {
    out = group.positions;  // static group: nothing to blend
    return;
  }
  for (std::uint32_t v = 0; v < count; ++v) {
    const Vec3 p{group.positions[v * 3], group.positions[v * 3 + 1], group.positions[v * 3 + 2]};
    Vec3 acc{0.0f, 0.0f, 0.0f};
    const SkinWeights& sw = skin[v];
    for (int k = 0; k < 4; ++k) {
      const float w = sw.weight[k];
      if (w == 0.0f) break;
      if (sw.bone[k] >= palette.size()) continue;
      const Vec3 q = transform_point(p, palette[sw.bone[k]]);
      acc[0] += q[0] * w;
      acc[1] += q[1] * w;
      acc[2] += q[2] * w;
    }
    out[v * 3] = acc[0];
    out[v * 3 + 1] = acc[1];
    out[v * 3 + 2] = acc[2];
  }
}

ClipTime start_clip(const Clip& clip) { return ClipTime{clip.start_frame, true}; }

// (the instance-less path; the per-instance path has the same rules).
ClipTime advance_clip(const Clip& clip, ClipTime time, float delta_frames, bool loop) {
  const float t = time.frame + delta_frames;
  ClipTime r{t, true};
  if (t <= clip.end_frame) {
    if (t < clip.start_frame) {
      r.frame = clip.start_frame;
      r.playing = false;
    }
  } else if (!loop) {
    r.frame = clip.end_frame;
    r.playing = false;
  } else {
    r.frame = clip.start_frame;
  }
  return r;
}

}  // namespace fc::assets::i3d
