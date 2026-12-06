// The aquarium room at draw time (phase L1c): what FLAquaForm (FL_OBJECTS\Aquarium\FLAquaForm.cpp)
// and the aquarium proc's render put on the screen for an AQU scene:
//
//   camera the AQU views case 0: up, direction, eye
//                 projection FOV pi/4, near 0.01, far 100
//   light ambient = the AQU colour, one white directional light along the AQU
//                 direction; material white (A-R2-02)
//   walls the n x 4 strip vertices of the wall builder (n = 4: XYZ|TEX1,
//                 stride 0x14), each wall with its AQU wall texture, alpha blended, no culling:
//                 the walls facing away from the camera before the room's objects
//                 the others after them
//   caustics      the AQU reflect ITF on texture stage 1 while the objects and fish draw
//                 (TEXCOORDINDEX camera-space position, COUNT2, COLOROP ADD, WRAP),
//                 projected from above: the light view (eye (0, 10, 0), looking
//                 down) with the ortho box -1..1, uv = clip * 0.5 + 0.5 (A-L1C-08)
//   water the top polygon at the water height (the fan after the walls):
//                 unlit, the AQU water ITF animated, uv = (x, z) / 2 tiling
//   objects       every AQU object model (Aquarium.IGD, "%s%s" dir + name), world = its matrix;
//                 flags bit 2 = the texture manager's colour-key mode while loading
//   fish          FLAquaFishMng's fish: "Models\Fishes\AquaFishes\<F......_A.i3d>", world =
//                 scale(length * 0.01) * pose, clip 0 swimming / 1 dead, advanced dt * 30
//   particles     the AQU emitters (LeParticleSys, kExtended) as camera-facing quads of the PTC's
//                 point size with its texture, additive (A-L1C-08: the original draws D3D point
//                 sprites)
#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "engine/assets/aqu.h"
#include "engine/core/msvc_rand.h"
#include "engine/render/model.h"
#include "engine/render/texture.h"
#include "fl_objects/aqua/aqua_fish_mng.h"
#include "fl_sfx/core/particle_system.h"

namespace fc::assets {
class Vfs;
}

namespace fc::aqua {

class AquaRoom {
 public:
  // Loads everything the AQU scene names. Missing pieces are reported in warnings() and skipped.
  bool load(ID3D11Device* device, const assets::Vfs& vfs, const assets::AquFile& file, std::string& error);
  // A fish model for a fish of the manager (index = the manager's list index).
  void set_fish_models(ID3D11Device* device, const assets::Vfs& vfs, const std::vector<std::string>& model_files);
  bool loaded() const { return loaded_; }
  const std::vector<std::string>& warnings() const { return warnings_; }
  int view_count() const { return static_cast<int>(file_.views.size()); }
  const assets::AquFile& file() const { return file_; }

  // Per frame: water animation, fish animation, particles.
  void update(float dt, std::uint64_t now_ms, MsvcRand& rng);
  // (tank modes): draws the room from camera preset `camera` with the fish.
  // `viewport` (null = the whole target) is the shop's preview window (mode 2).
  void draw(render::FfpDevice& dev, int camera, const AquaFishMng& fish, const render::Viewport* viewport) const;

  render::Matrix view_matrix(int camera) const;
  // Counters for tests and logs.
  int objects_drawn() const { return objects_drawn_; }
  int fish_drawn() const { return fish_drawn_; }

 private:
  struct WallVertex {
    float x, y, z, u, v;
  };
  void draw_walls(render::FfpDevice& dev, const render::Matrix& view, bool front) const;
  void draw_water(render::FfpDevice& dev) const;
  void draw_particles(render::FfpDevice& dev, const render::Matrix& view) const;

  bool loaded_ = false;
  assets::AquFile file_;
  std::vector<std::string> warnings_;
  render::TextureCache textures_;
  std::map<std::string, std::shared_ptr<const render::ModelResource>> resources_;
  std::vector<std::unique_ptr<render::ModelInstance>> objects_;
  std::vector<std::unique_ptr<render::ModelInstance>> fish_models_;
  std::vector<std::unique_ptr<render::Texture>> wall_textures_;
  std::vector<std::unique_ptr<render::Texture>> water_frames_;
  int water_frame_ = 0;
  std::uint64_t water_last_ms_ = 0;
  std::vector<std::unique_ptr<render::Texture>> reflect_frames_;  // form (Wreflect.itf)
  int reflect_frame_ = 0;
  std::uint64_t reflect_last_ms_ = 0;
  std::vector<WallVertex> walls_;  // n x 4 strip vertices
  std::vector<WallVertex> water_;  // the top polygon
  struct Emitter {
    sfx::ParticleSystem sys{sfx::EmitterKind::kExtended};
    std::unique_ptr<render::Texture> texture;
  };
  std::vector<std::unique_ptr<Emitter>> emitters_;
  mutable int objects_drawn_ = 0, fish_drawn_ = 0;
};

}  // namespace fc::aqua
