#include "fl_objects/aqua/aqua_tank.h"

#include <bit>
#include <cmath>
#include <format>

namespace fc::aqua {
namespace {

bool fail(std::string* error, std::string msg) {
  if (error) *error = std::move(msg);
  return false;
}

}  // namespace

// The tank fields of A6's AQU file (engine/assets/aqu, read order). A6 names the
// form fields after the setters: size_y is form (our depth z), size_z is form (our
// height y), form_80 / water_height the fish band, pairs/form_14/form_18 the floor grid.
AquTankFields tank_fields_from_aqu(const assets::AquFile& a) {
  AquTankFields f;
  f.size_x = a.size_x;
  f.size_z = a.size_y;
  f.size_y = a.size_z;
  f.fish_y_min = a.form_80;
  f.fish_y_max = a.water_height;
  f.wall_count = a.wall_count;
  f.wall_mode = a.wall_mode;
  f.grid_count = static_cast<std::int32_t>(a.pair_count);
  f.grid_w = static_cast<std::int32_t>(a.form_14);
  f.grid_h = static_cast<std::int32_t>(a.form_18);
  f.floor_heights.reserve(a.pairs.size());
  f.cell_words.reserve(a.pairs.size());
  for (const auto& p : a.pairs) {
    f.floor_heights.push_back(std::bit_cast<float>(p[0]));
    f.cell_words.push_back(p[1]);
  }
  f.light_count = static_cast<int>(a.views.size());
  f.object_count = static_cast<int>(a.objects.size());
  f.particle_count = static_cast<int>(a.particles.size());
  f.lamp_count = static_cast<int>(a.sprites.size());
  return f;
}

bool read_aqu_tank(std::span<const std::uint8_t> bytes, AquTankFields& out, std::string* error) {
  assets::AquFile file;
  std::string err;
  if (!assets::parse_aqu(bytes, file, err)) return fail(error, err);
  if (file.bytes_consumed != bytes.size())
    return fail(error, std::format("{} trailing bytes", bytes.size() - file.bytes_consumed));
  out = tank_fields_from_aqu(file);
  return true;
}

namespace {

// (mode 0, n = 4): the floor corners of a box tank, hx = size x / 2,
// hz = size z / 2 (both computed as size * 0.5).
std::vector<Vec3> rect_corners(float hx, float hz) {
  return {Vec3{-hx, 0.0f, hz}, Vec3{hx, 0.0f, hz}, Vec3{hx, 0.0f, -hz}, Vec3{-hx, 0.0f, -hz}};
}

// (mode 0, n = 6): a hexagon (corners read back from the vertex stores; the
// x halves are hx * 0.5).
std::vector<Vec3> hex_corners(float hx, float hz) {
  const float qx = hx * 0.5f;
  return {Vec3{-qx, 0.0f, hz}, Vec3{qx, 0.0f, hz},  Vec3{hx, 0.0f, 0.0f},
          Vec3{qx, 0.0f, -hz}, Vec3{-qx, 0.0f, -hz}, Vec3{-hx, 0.0f, 0.0f}};
}

}  // namespace

// (wall build) + the stores makes into the form before it.
bool AquaTank::init(const AquTankFields& f, std::string* error) {
  size_[0] = f.size_x;
  size_[1] = f.size_z;
  size_[2] = f.size_y;
  fish_y_min_ = f.fish_y_min;
  fish_y_max_ = f.fish_y_max;
  grid_w_ = f.grid_w;
  grid_h_ = f.grid_h;
  heights_ = f.floor_heights;
  corners_.clear();
  planes_.clear();
  // on each size: "Uninitialized Aquarium Size!" (FLAquaForm.cpp line 0x273).
  if (size_[0] == 0.0f || size_[1] == 0.0f || size_[2] == 0.0f)
    return fail(error, "Uninitialized Aquarium Size!");
  const float hx = size_[0] * 0.5f;
  const float hz = size_[1] * 0.5f;
  // Builder tables: mode 0 -> [+ 4n] (n 4, 5, 6
  // 7, 8); mode != 0 -> [+ 4n]. Only mode 0 with n 4 and 6 occur.
  if (f.wall_mode == 0 && f.wall_count == 4) {
    corners_ = rect_corners(hx, hz);
  } else if (f.wall_mode == 0 && f.wall_count == 6) {
    corners_ = hex_corners(hx, hz);
  } else {
    return fail(error, std::format("wall builder mode {} n {} not ported (A-L1-02)", f.wall_mode, f.wall_count));
  }
  // The builders write wall i as the quad {A, A + (0, size y, 0), B, B + (0, size y, 0)} with
  // A = corner[(n - i) % n] and B = corner[n - 1 - i] (vertex buffer + n*0x14 + i*0x50).
  // then makes plane i from the quad vertices 0, 1 and 2.
  const int n = static_cast<int>(corners_.size());
  for (int i = 0; i < n; ++i) {
    const Vec3 a = corners_[static_cast<std::size_t>((n - i) % n)];
    const Vec3 b = corners_[static_cast<std::size_t>(n - 1 - i)];
    const Vec3 a_top{a.x, size_[2], a.z};
    planes_.push_back(plane_from_points(a, a_top, b));
  }
  return true;
}

int AquaTank::grid_index(float x, float z) const {
  // floor() through, then _ftol (truncation); w/2 and h/2 truncate.
  const int ix = static_cast<int>(std::floor(static_cast<double>(x)));
  const int iz = static_cast<int>(std::floor(static_cast<double>(z)));
  return (iz + grid_h_ / 2) * grid_w_ + ix + grid_w_ / 2;
}

float AquaTank::cell_height(int index) const {
  if (index < 0 || index >= grid_w_ * grid_h_ || static_cast<std::size_t>(index) >= heights_.size()) return -1.0f;
  return heights_[static_cast<std::size_t>(index)];
}

// (returns outside the grid).
float AquaTank::floor_height_at(const Vec3& p) const { return cell_height(grid_index(p.x, p.z)); }

bool AquaTank::inside_walls(const Vec3& p, float margin) const {
  for (const Plane& pl : planes_) {
    if (pl.distance(p) > margin) return false;
  }
  return true;
}

}  // namespace fc::aqua
