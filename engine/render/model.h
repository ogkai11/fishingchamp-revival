// I3D models on the fixed-function device (phase R2): the Le3D model object of the original,
// split into a shared GPU resource and a per-object instance.
//
//   ModelResource  one parsed .i3d (assets::i3d::Model) + its textures and per-group static
//                  vertex/index buffers. Shared by every object that shows the same file.
//   ModelInstance what the original allocates per object (0x8F4 bytes, ctor
//                  copy): world matrix, visible flag, the list of
//                  mesh nodes it draws, the animation set, current clip
//                  and its time, the node matrices and the skin palette.
//
// SKINNING IS DONE ON THE CPU, like the original: each frame the skinned
// positions are blended with the palette and written into the instance's own vertex buffer;
// normals stay in the bind pose (the original does not skin them). This keeps the R1 uber-shader
// untouched and reproduces the original's quirks exactly (first zero weight stops the blend,
// untracked nodes keep stale matrices, bones outside the palette contribute nothing).
// Characters have ~1,000 vertices, fish ~500: the CPU cost is negligible. See docs/formats/i3d.md §7.
//
// Draw (model render -> node render -> group render):
//   * an animated model (it has an animation set) sets WORLD = node matrix * model world per mesh
//     node; a static mesh node's node matrix is palette[node id], a skinned
//     node's stays identity (its vertices are already in model space);
//   * a model without an animation set sets WORLD = model world once;
//   * each group: CULLMODE = two-sided ? NONE : CCW; texture0 on stage 0; texture1 (any name)
//     turns on SRCALPHA/INVSRCALPHA blending for that group; FVF 0x112, stride 0x20,
//     DrawIndexedPrimitive(TRIANGLELIST).
// The caller sets lighting, material, the texture stage ops, view and projection (the scene
// state; see apply_scene_lighting).
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "engine/assets/i3d.h"
#include "engine/assets/i3d_anim.h"
#include "engine/render/buffers.h"
#include "engine/render/ffp_state.h"
#include "engine/render/texture.h"

namespace fc::render {

class FfpDevice;

// FVF of every Le3D mesh: XYZ | NORMAL | TEX1 (SetFVF(0x112)), 32 bytes.
inline constexpr std::uint32_t kModelFvf = 0x112;
inline constexpr std::uint32_t kModelStride = 0x20;
struct ModelVertex {
  float x, y, z;
  float nx, ny, nz;
  float u, v;
};
static_assert(sizeof(ModelVertex) == kModelStride);

// assets::Mat4 (D3D layout) <-> render::Matrix (same layout).
Matrix to_matrix(const assets::Mat4& m);
assets::Mat4 to_mat4(const Matrix& m);

// D3DXMatrixLookAtLH / D3DXMatrixPerspectiveFovLH (row vectors).
Matrix look_at_lh(const float eye[3], const float at[3], const float up[3]);
Matrix perspective_fov_lh(float fov_y, float aspect, float zn, float zf);

// Axis-aligned bounds (world space).
struct Bounds {
  float min[3] = {1e30f, 1e30f, 1e30f};
  float max[3] = {-1e30f, -1e30f, -1e30f};
  bool empty() const { return min[0] > max[0]; }
  void add(float x, float y, float z);
};

// A camera that looks at the centre of `b` from direction (yaw, pitch) in degrees (yaw 0 = from
// -Z, the front of the characters; yaw 90 = from +X) at the distance where the bounding sphere
// fills the vertical FOV, with the original projection (FOV pi/4, near 0.1, far 150
// R02 §2.5; the near plane shrinks for models smaller than it).
void frame_bounds(const Bounds& b, float yaw_deg, float pitch_deg, float aspect, float zoom,
                  Matrix& view, Matrix& proj);

// One texture of the global texture manager (runtime object 0x348 bytes, ctor).
struct ManagedTexture {
  std::string key;            // "<fname><ext>"
  Texture texture;
  bool color_keyed = false;   // magenta keyed out at load, drawn with alpha blend + test
  // Creation order in the manager (R3: the render queue sorts group draws by a
  // texture; we sort by this serial, ASSUMPTION A-R3-06).
  std::uint32_t serial = 0;
};

// The global texture manager of Le3D (ctor; lookup; register an
// embedded file). Textures are shared by key across every model, byte-exact and
// case-sensitive: a model whose texture key is already registered uses the existing texture
// (its own embedded copy is ignored). The entry lives while a model uses it (the original
// refcounts).
//
// THE "KC_" RULE (corrects docs/formats/i3d.md section 2): registering a texture first looks its
// key up; when the lookup misses and the key contains "KC_" (string) the manager's
// flag is set, and it is never cleared (only the constructor writes 0).
// Every texture created while the flag is set - the KC_ one and every later one - is colour keyed
// (key 0x00FF00FF, 1 mip level, D3DX filter NONE), and the group draw turns on
// alpha blending + alpha test (GREATER) for it.
// D3DX compares the key in the source format, so the alpha-less BMP magenta 0xFF00FF matches the
// alpha-0 key and becomes transparent black (ASSUMPTION A-R2-05, from D3DX/Wine semantics).
class TextureCache {
 public:
  // the texture registered under `key`, or nullptr. A miss on a "KC_" key sets
  // the colour-key mode, exactly like the original.
  std::shared_ptr<const ManagedTexture> find(std::string_view key);
  // find, else create from the decoded embedded image.
  std::shared_ptr<const ManagedTexture> register_texture(ID3D11Device* device,
                                                         const assets::i3d::Texture& tex,
                                                         std::string& error);
  bool color_key_mode() const { return color_key_mode_; }
  // (R3): the manager's setter. LoadMap's ReadObjectList calls it with 0
  // at its start and with the object's byte before loading each new map model
  // so the "KC_" flag is NOT sticky across those calls (see A-R3-05).
  void set_color_key_mode(bool on) { color_key_mode_ = on; }
  static constexpr std::uint32_t kAlphaRef = 0xB0;
  // Number of textures alive now.
  std::size_t size();

 private:
  std::map<std::string, std::weak_ptr<const ManagedTexture>> textures_;
  bool color_key_mode_ = false;
  std::uint32_t next_serial_ = 0;
};

class ModelResource {
 public:
  // Registers the model's textures in `cache` (file order) and uploads the vertex/index buffers
  // of every group. Materials take their texture0 from the cache by key, like the original.
  // `name` is used in log lines. Material textures that do not resolve are reported in
  // `warnings` as "missing texture <key> (<name>)" (none in the shipped files).
  bool create(ID3D11Device* device, TextureCache& cache,
              std::shared_ptr<const assets::i3d::Model> model, std::string name, std::string& error);

  const assets::i3d::Model& model() const { return *model_; }
  const std::shared_ptr<const assets::i3d::Model>& model_ptr() const { return model_; }
  const std::string& name() const { return name_; }
  const std::vector<std::string>& warnings() const { return warnings_; }

  // The texture group (mesh, group) draws with, from the cache (nullptr: none / not found).
  const ManagedTexture* group_texture(int mesh, int group) const;

  struct GroupBuffers {
    VertexBuffer vb;  // bind-pose vertices (static groups are drawn from here)
    IndexBuffer ib;   // 32-bit indices
    std::vector<ModelVertex> vertices;  // CPU copy (skinned instances start from it)
    std::shared_ptr<const ManagedTexture> texture0;
  };
  const GroupBuffers& group(int mesh, int group) const { return groups_[mesh][group]; }

 private:
  std::shared_ptr<const assets::i3d::Model> model_;
  std::string name_;
  std::vector<std::shared_ptr<const ManagedTexture>> textures_;  // keeps registrations alive
  std::vector<std::vector<GroupBuffers>> groups_;  // [mesh][group]
  std::vector<std::string> warnings_;
};

class ModelInstance {
 public:
  // An instance of `res` (copies the loaded model): every mesh node of the file,
  // in file order, own animation set = the file's clips.
  bool create(ID3D11Device* device, std::shared_ptr<const ModelResource> res, std::string& error);

  const ModelResource& resource() const { return *res_; }
  const assets::i3d::Model& model() const { return res_->model(); }

  // play the clips of another model (the rod model C0x_FL### plays the
  // C0x_FB000 clips) with this instance's own clip time.
  void share_animation_from(std::shared_ptr<const ModelResource> anim_source);
  bool has_animation_set() const;
  const assets::i3d::Model* animation_model() const;

  // SetAnimation: case-insensitive clip name; restarts at the start frame; on a
  // miss the current clip becomes none and false is returned. `loop`.
  bool set_animation(std::string_view clip_name, bool loop);
  bool set_animation_index(int clip_index, bool loop);
  void set_loop(bool loop) { loop_ = loop; }
  int clip_index() const { return clip_; }
  const assets::i3d::Clip* clip() const;
  const assets::i3d::ClipTime& clip_time() const { return time_; }
  bool playing() const { return clip_ >= 0 && time_.playing; }
  // Jumps to a frame without advancing (viewer scrubbing) and re-samples.
  void set_frame(float frame);

  // advance the clip by `delta_frames` (the game passes seconds * 30), sample
  // every track into the node matrices, build the palette, then update every mesh node
  // (static: node matrix = palette[node id]; skinned: CPU skinning). No clip: nothing changes.
  void advance(float delta_frames);
  // Convenience: advance(seconds * kFramesPerSecond).
  void advance_seconds(float seconds) { advance(seconds * assets::i3d::kFramesPerSecond); }
  // The bind pose (palette = identity), used by viewers and tests.
  void apply_bind_pose();

  // the model-space matrix of node `id` written by the last sample (zero before the
  // first sample, stale for nodes the current clip does not track). Attachment points.
  const assets::Mat4& node_matrix(std::uint32_t id) const;
  const std::vector<assets::Mat4>& palette() const { return palette_; }

  void set_world(const Matrix& world) { world_ = world; }
  const Matrix& world() const { return world_; }
  void set_visible(bool v) { visible_ = v; }
  bool visible() const { return visible_; }

  // swap loop (FLBaseAvatar wear coat/pants/gloves/shoes):
  // every mesh node of `part` replaces the mesh node of the same name (case-insensitive) in this
  // instance. The part's skin bone ids and mesh node ids are remapped to this instance's node ids
  // by node name first. The replaced node is dropped; the part node is appended at the end.
  // Returns the number of mesh nodes moved; part nodes with no namesake are reported in `error`
  // and skipped (the original would loop forever).
  int replace_meshes_from(const ModelInstance& part, std::string& error);

  // Draws every mesh node. Does nothing when not visible. `alpha_ref` is the
  // texture manager's used for colour-keyed textures 0xB0; 0x32 while a faded map object
  void draw(FfpDevice& dev, std::uint32_t alpha_ref = TextureCache::kAlphaRef) const;
  // One group of one mesh slot with its WORLD matrix: the render
  // queue of the map objects draws groups one by one.
  void draw_group(FfpDevice& dev, int slot, int group,
                  std::uint32_t alpha_ref = TextureCache::kAlphaRef) const;
  int group_count(int slot) const;
  // World-space bounds of what draw() shows now (viewers, tests). False when nothing is drawn.
  bool bounds(Bounds& inout) const;

  struct MeshSlot {
    std::shared_ptr<const ModelResource> res;  // owner of the mesh data, textures, buffers
    int mesh = 0;                               // index into res->model().meshes
    std::uint16_t node_id = 0;                  // runtime (remapped for worn parts)
    bool skinned = false;
    std::vector<std::vector<assets::i3d::SkinWeights>> skin;  // per group (remapped copy)
    std::vector<std::unique_ptr<VertexBuffer>> skinned_vb;   // per group, CPU-skinned
    std::vector<std::vector<ModelVertex>> skinned_vertices;  // per group, CPU copy
    assets::Mat4 node_world = assets::Mat4::identity();
    std::string name() const;
  };
  const std::vector<MeshSlot>& meshes() const { return meshes_; }
  // Mesh slots whose data comes from `res` (tests: "did this part get worn?").
  int count_meshes_from(const ModelResource* res) const;
  // Hides/shows mesh slots of one resource (tests only; the original has no such switch).
  void set_resource_hidden(const ModelResource* res, bool hidden);

 private:
  bool init_slot(MeshSlot& slot, std::string& error);
  void update_meshes();
  void sample_current();

  ID3D11Device* device_ = nullptr;
  ID3D11DeviceContext* context_ = nullptr;
  std::shared_ptr<const ModelResource> res_;
  std::shared_ptr<const ModelResource> anim_res_;  // shared animation set (nullptr: own)
  std::vector<MeshSlot> meshes_;
  std::vector<const ModelResource*> hidden_;
  int clip_ = -1;
  bool loop_ = false;
  assets::i3d::ClipTime time_;
  std::vector<assets::Mat4> node_matrices_;
  std::vector<assets::Mat4> palette_;
  Matrix world_;
  bool visible_ = true;
};

// The scene state the original sets before drawing models: material,
// ambient, the lights, LIGHTING on, and stage 0 = TEXTURE * DIFFUSE (alpha = TEXTURE).
struct SceneLighting {
  Material material;            // (SetMaterial)
  std::uint32_t ambient = 0;    // D3DRS_AMBIENT
  std::vector<Light> lights;    // enabled, slots 0..n-1
};
// (CharChoice begin): ambient (0.7, 0.7, 0.7), one directional
// white light (defaults) pointing along normalize(0, -1, 1).
// The material is white (ASSUMPTION A-R2-02).
SceneLighting char_select_lighting();
void apply_scene_lighting(FfpDevice& dev, const SceneLighting& lighting);

}  // namespace fc::render
