// The aquarium tank the fish swim in: FLAquaForm (FL_OBJECTS\Aquarium\FLAquaForm.cpp,
// plus the wall builders), headless part only.
//
// The form object lives in the aquarium proc. The fish read from it:
//   tank size x (width), z (depth), y (height) (CC0/CD0)
//   n corner points of the floor polygon
//   lowest / highest fish height (CF0)
//   floor grid cell count, width, height
//   floor grid, 8 bytes per 1x1 cell, first float = floor height
//   n wall planes, normals pointing out of the tank
// The vertex buffers, textures and render code of the form are not part of L1a.
//
// The values come from the AQU scene file (FLAquariumProc::LoadAquarium), parsed by
// A6's loader (engine/assets/aqu); `tank_fields_from_aqu` takes the tank part of it.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "engine/assets/aqu.h"
#include "fl_objects/aqua/aqua_math.h"

namespace fc::aqua {

// The tank fields of an AQU file (the narrow interface the fish code needs).
struct AquTankFields {
  float size_x = 0.0f;
  float size_z = 0.0f;
  float size_y = 0.0f;
  float fish_y_min = 0.0f;
  float fish_y_max = 0.0f;
  std::int32_t wall_count = 0;
  std::int32_t wall_mode = 0;  // argument (selects the builder table)
  std::int32_t grid_count = 0;
  std::int32_t grid_w = 0;
  std::int32_t grid_h = 0;
  std::vector<float> floor_heights;      // first float of each 8-byte grid cell
  std::vector<std::uint32_t> cell_words; // second dword of each cell (always 0 in the 12 files)
  // Informational parts of the file walked over (counts only).
  int light_count = 0;
  int object_count = 0;
  int particle_count = 0;
  int lamp_count = 0;
};

// The tank part of A6's parsed AQU file.
AquTankFields tank_fields_from_aqu(const assets::AquFile& file);
// Parses an AQU file with A6's loader (assets::parse_aqu) and keeps the tank fields. False (with
// a reason) when the bytes do not hold exactly one scene.
bool read_aqu_tank(std::span<const std::uint8_t> bytes, AquTankFields& out, std::string* error);

class AquaTank {
 public:
  // Fills the form like does and builds the walls. False when the size is
  // zero ("Uninitialized Aquarium Size!") or the wall builder is not ported (only the n = 4
  // and n = 6 builders of mode 0 are used by the shipped files; A-L1-02).
  bool init(const AquTankFields& f, std::string* error = nullptr);

  float size_x() const { return size_[0]; }
  float size_z() const { return size_[1]; }
  float size_y() const { return size_[2]; }
  float fish_y_min() const { return fish_y_min_; }
  float fish_y_max() const { return fish_y_max_; }
  int wall_count() const { return static_cast<int>(corners_.size()); }
  const std::vector<Vec3>& corners() const { return corners_; }
  const std::vector<Plane>& wall_planes() const { return planes_; }
  int grid_w() const { return grid_w_; }
  int grid_h() const { return grid_h_; }
  const std::vector<float>& floor_heights() const { return heights_; }

  // (and the same formula): floor height of the 1x1 grid cell under
  // (p.x, p.z): idx = (ftol(floor(z)) + h/2) * w + ftol(floor(x)) + w/2; -1.0 outside the grid.
  float floor_height_at(const Vec3& p) const;
  // The grid index the same formula gives (may be outside [0, w*h)).
  int grid_index(float x, float z) const;
  float cell_height(int index) const;  // -1.0 outside the grid

  // True when the point is inside the floor polygon in XZ (all wall planes <= 0). Not an
  // original function: used by tests and tools.
  bool inside_walls(const Vec3& p, float margin = 0.0f) const;

 private:
  float size_[3]{};
  float fish_y_min_ = 0.0f, fish_y_max_ = 0.0f;
  std::vector<Vec3> corners_;
  std::vector<Plane> planes_;
  int grid_w_ = 0, grid_h_ = 0;
  std::vector<float> heights_;
};

}  // namespace fc::aqua
