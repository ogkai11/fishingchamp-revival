// Matrix, key sampling and skinning math of the Le3D animation system, ported from the original
// so the renderer (R2) and the tests share one reference. Settled facts (docs/formats/i3d.md):
//
//  * Time unit = frames. Every caller converts elapsed seconds with * 30.0f (constant),
//    e.g. FLFish, the avatar Animate callers.
//  * Bind poses (node table) and animation keys are both MODEL space. There is no parent-chain
//    multiplication at runtime: node matrix = S * R(q) * T (row vectors), skin matrix of node i
//    = inverse(bind_i) * anim_i (with).
//  * R(q) is the formula, which is the TRANSPOSE of D3DXMatrixRotationQuaternion(q)
//    (i.e. D3DX applied to the conjugate quaternion). Keep it; the data was exported for it.
//
// Matrices are row-major with row vectors (v' = v * M), translation in row 3 (D3D9 layout).
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "engine/assets/i3d.h"

namespace fc::assets::i3d {

using Vec3 = std::array<float, 3>;
using Quat = std::array<float, 4>;  // x, y, z, w

// (float 30.0): seconds -> animation frames.
inline constexpr float kFramesPerSecond = 30.0f;

Mat4 mul(const Mat4& a, const Mat4& b);
// rotation matrix of a quaternion (transpose of the D3DX convention).
Mat4 quat_to_matrix(const Quat& q);
// inverse of an affine matrix. Non-affine or singular
// input returns identity, like the original.
Mat4 inverse(const Mat4& m);
// point transform (x, y, z, 1) * M.
Vec3 transform_point(const Vec3& v, const Mat4& m);

// shortest-path slerp (linear below 1e-6 of angle cosine distance).
Quat slerp(const Quat& a, const Quat& b, float t);
// (position) / (scale): linear between the two surrounding keys,
// clamped to the first / last key. Empty list -> (0, 0, 0).
Vec3 sample_vec3(const std::vector<KeyVec3>& keys, float frame);
// slerp between the surrounding keys, clamped. Empty list -> (0, 0, 0, 0)
// (which quat_to_matrix turns into identity, as in the original).
Quat sample_quat(const std::vector<KeyQuat>& keys, float frame);

// the model-space matrix of one track at `frame`:
//   no scale keys: R(q); with scale keys: Scale(s) * R(q); then translation row = position.
// `fallback_translation` is used when the track has no position keys (the original keeps the
// translation the track matrix already had; we pass the node's bind translation).
Mat4 track_matrix(const Track& track, float frame, const Vec3& fallback_translation = {});

// evaluates every track of `clip` at `frame` into `node_matrices`, indexed by
// node id. Tracks are accepted like: the id must exist in the node table and its
// parent must not be -999 (ids >= the node count are skipped; the original would write out of
// bounds). Like the original, only tracked nodes are written: when `node_matrices` does not have
// model.nodes.size() entries it is (re)created as ZERO matrices allocation with
// untracked nodes keep whatever an earlier clip wrote. 306 of 757 shipped clips
// leave nodes untracked (skinned mesh nodes such as "glove"/"FishingRod_L", whose palette entry
// no vertex uses, and Dum_rod_01 in 7 clips of C04_FB000.i3d): see docs/formats/i3d.md §5.
void sample_clip(const Model& model, const Clip& clip, float frame, std::vector<Mat4>& node_matrices);

// loop: palette[i] = nodes[i].inv_bind * node_matrices[i] (table index i).
// This is what skinned vertices blend and what static mesh nodes use as their world matrix
// (picks palette[node_id]). Size = model.nodes.size().
void skin_palette(const Model& model, const std::vector<Mat4>& node_matrices,
                  std::vector<Mat4>& palette);
// Bind-pose palette (every entry inverse(bind) * bind ~= identity).
void bind_palette(const Model& model, std::vector<Mat4>& palette);

// CPU skinning of one group: p' = sum_k (p * palette[bone_k]) * w_k, stopping at
// the first zero weight. Normals are NOT skinned by the original. `out` gets 3 floats per vertex.
// Bones outside the palette are ignored (the original would read out of bounds).
void skin_positions(const Group& group, const std::vector<Mat4>& palette, std::vector<float>& out);
// Same with replacement skin records (one per vertex): R2 blends worn clothing parts whose bone
// ids were remapped to the body skeleton.
void skin_positions(const Group& group, const std::vector<SkinWeights>& skin,
                    const std::vector<Mat4>& palette, std::vector<float>& out);

// Clip playback state (current frame, playing, loop flag).
struct ClipTime {
  float frame = 0;
  bool playing = false;
};
// (SetAnimation): restart at the clip's start frame.
ClipTime start_clip(const Clip& clip);
// frame += delta_frames, then
//   past the end:   loop -> jump to start_frame (not modulo); no loop -> clamp to end, stop;
//   before start:   clamp to start, stop.
ClipTime advance_clip(const Clip& clip, ClipTime time, float delta_frames, bool loop);

}  // namespace fc::assets::i3d
