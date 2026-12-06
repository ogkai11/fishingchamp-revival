// The placed objects of a map at draw time: the model instances LoadMap creates ReadObjectList
// the per-frame object pass of LeHMap render queue
//
// Load: objects in file order; a model already loaded under the same
// file NAME (case-insensitive, any sub-folder) is shared; otherwise the texture manager's colour-key
// flag is set to the object's byte and Models\Map\MapObj\<subdir><model> is
// loaded. World matrix = the record's matrix.
// Per frame, for every object of the visible part of the map within
// sqrt(7000) of the eye (distance to the bounding-sphere centre):
//   * role lists (chair 0x1 / cook 0x1000 / bait 0x400 / animated NPC 0x4000 / cooker 0x10000 /
//     height mesh 0x10 / NPC 0x80000); animated NPCs advance their clip by dt * 30 frames;
//   * flag 0x40 ("tall"): tests whether it hides the avatar (the segment eye -> avatar
//     hits its bounding sphere and box before the avatar). If so it is drawn later, faded
//     (texture factor alpha 0x7F, or 0x33 when the segment passes within 0.2 * radius of the
//     centre), in the MainGame's back-to-front list;
//   * otherwise each group goes to the render queue, which is sorted by texture and
//     drawn group by group.
// (MainGame update): an animated NPC that is not playing picks IA001/IA002/IA003 at
// random (rand() % clip count), not looping.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "engine/assets/flm.h"
#include "engine/assets/vfs.h"
#include "engine/core/msvc_rand.h"
#include "engine/render/model.h"
#include "fl_objects/le3d_math.h"

namespace fc::objects {

struct MapObject {
  int index = 0;              // FLM object index
  std::uint32_t flags = 0;
  std::unique_ptr<render::ModelInstance> inst;  // null when the model did not load
  render::Bounds bounds;      // world AABB
  Vec3 centre;                // bounding-sphere centre
  float radius = 0;
  Vec3 position;              // world matrix translation
  bool anim_npc = false;      // flag 0x4000
  std::string model;          // file name (record), for probes
  int clip_starts = 0;        // FIX7 probe: clips started on this NPC
  float frames_played = 0;    // FIX7 probe: frames advanced (dt * 30 each frame)
  bool visible = false;       // this frame
  int fade = 0;               // result: 0, 3 or 5
};

// One entry of the MainGame's back-to-front list (entries).
struct FadedObject {
  const MapObject* object = nullptr;
  float distance_sq = 0;
  int fade = 0;
};

class MapObjects {
 public:
  // Missing model files are logged like the original and counted.
  bool create(ID3D11Device* device, render::TextureCache& cache, const assets::Vfs& vfs,
              const assets::FlmMap& map, std::string& error);

  // (animated NPC clip choice) for the NPCs visible in the last frame.
  void update(MsvcRand& rng);
  // visibility, role lists, NPC animation, fade test, render queue + flush.
  // `dt` = frame time in seconds, `avatar`. Faded objects are returned in
  // `faded` for the MainGame's sorted pass. With `cull` false every object is drawn.
  void draw(render::FfpDevice& dev, const std::array<Plane, 6>& frustum, const Vec3& eye,
            const Vec3& avatar, float dt, bool cull, std::vector<FadedObject>& faded);
  // one faded object.
  static void draw_faded(render::FfpDevice& dev, const FadedObject& f);

  const std::vector<MapObject>& objects() const { return objects_; }
  int instance_count() const;                       // objects with a model
  int drawn_count() const { return drawn_; }        // instances drawn this frame (queue + faded)
  int queued_groups() const { return queued_groups_; }
  int missing_models() const { return missing_models_; }
  int distinct_models() const { return static_cast<int>(models_.size()); }
  const std::vector<std::string>& warnings() const { return warnings_; }
  // Indices into objects() of the cookers (flag 0x10000 role), for the cooker light.
  const std::vector<int>& cookers() const { return cookers_; }

 private:
  int fade_test(const MapObject& o, const Vec3& eye, const Vec3& avatar) const;

  std::vector<MapObject> objects_;
  std::map<std::string, std::shared_ptr<render::ModelResource>> models_;
  std::vector<int> anim_visible_;   // list of the last frame
  std::vector<int> cookers_;
  int drawn_ = 0;
  int queued_groups_ = 0;
  int missing_models_ = 0;
  std::vector<std::string> warnings_;
  struct QueueItem {
    std::uint32_t key;
    const MapObject* object;
    int slot, group;
  };
  std::vector<QueueItem> queue_;
};

}  // namespace fc::objects
