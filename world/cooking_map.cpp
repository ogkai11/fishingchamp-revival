#include "world/cooking_map.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <map>

#include "engine/assets/flm.h"
#include "engine/assets/i3d.h"
#include "engine/assets/vfs.h"
#include "engine/core/log.h"

namespace fc::world {

namespace fa = fc::assets;

namespace {

template <class... Args>
void clog(std::format_string<Args...> fmt, Args&&... args) {
  fc::log::line("[world] " + std::format(fmt, std::forward<Args>(args)...));
}

}  // namespace

bool CookMap::in_bait_spot(float x, float z, float margin) const {
  if (!has_bait_spot) return false;
  // the four corners (min x, min y, max z), (max x, min y, max z),
  // (max x, min y, min z), (min x, min y, min z) of the world box, then.
  const float x0 = bait_min[0] - margin, x1 = bait_max[0] + margin;
  const float z0 = bait_min[2] - margin, z1 = bait_max[2] + margin;
  const float y = bait_min[1];
  const std::array<fa::Vec3f, 4> quad = {fa::Vec3f{x0, y, z1}, fa::Vec3f{x1, y, z1}, fa::Vec3f{x1, y, z0},
                                         fa::Vec3f{x0, y, z0}};
  return fa::point_in_polygon_xz(fa::Vec3f{x, 0.0f, z}, quad);
}

int CookMap::attribute_at(float x, float z) const {
  // tile rule: tile = grid_x * floor(z) + floor(x), inside the grid.
  const double fx = std::floor(static_cast<double>(x)), fz = std::floor(static_cast<double>(z));
  if (fx < 0 || fz < 0 || fx >= grid_x || fz >= grid_z) return -1;
  const std::size_t tile = static_cast<std::size_t>(grid_x) * static_cast<std::size_t>(fz) + static_cast<std::size_t>(fx);
  return tile < tile_attribute.size() ? tile_attribute[tile] : -1;
}

bool CookMap::in_cooking_area(float x, float z) const {
  const int a = attribute_at(x, z);
  // attribute / 100 == 4 sets; x00 stops the step (fl_main::walk_sample).
  return a >= 0 && a / 100 == 4 && a % 100 != 0;
}

std::array<float, 2> CookMap::bait_spot_centre() const {
  return {(bait_min[0] + bait_max[0]) * 0.5f, (bait_min[2] + bait_max[2]) * 0.5f};
}

std::vector<std::array<float, 3>> CookMap::cooking_area_points() const {
  std::map<int, std::array<float, 3>> first;  // area attribute -> first tile centre
  for (int t = 0; t < static_cast<int>(tile_attribute.size()); ++t) {
    const int a = tile_attribute[static_cast<std::size_t>(t)];
    if (a / 100 != 4 || a % 100 == 0 || first.contains(a)) continue;
    first[a] = {static_cast<float>(t % grid_x) + 0.5f, static_cast<float>(t / grid_x) + 0.5f, static_cast<float>(a)};
  }
  std::vector<std::array<float, 3>> out;
  for (const auto& [a, p] : first) out.push_back(p);
  return out;
}

nlohmann::json CookMap::to_json() const {
  using nlohmann::json;
  json j;
  j["map"] = map;
  j["bait_spot"] = has_bait_spot ? json{{"object", bait_object}, {"model", bait_model}, {"min", bait_min}, {"max", bait_max}}
                                 : json(nullptr);
  json areas = json::array();
  for (const auto& p : cooking_area_points()) areas.push_back(json{{"x", p[0]}, {"z", p[1]}, {"attribute", static_cast<int>(p[2])}});
  j["cooking_areas"] = areas;
  j["cookers"] = cookers;
  j["cook_tiles"] = cook_tiles;
  return j;
}

bool build_cook_map(const fa::FlmMap& flm, int map, const ModelPositions& model, CookMap& out, std::string& error) {
  CookMap m;
  m.map = map;
  m.grid_x = flm.terrain.grid_x;
  m.grid_z = flm.terrain.grid_z;
  m.tile_attribute.reserve(flm.terrain.tiles.size());
  for (const fa::FlmTile& t : flm.terrain.tiles) m.tile_attribute.push_back(t.attribute());
  const fa::FlmObject* bait = nullptr;
  for (const fa::FlmObject& o : flm.objects) {
    if (o.bait_name) bait = &o;  // strncmp("Bait", model, 4), the last one wins
    if (o.role == fa::FlmObjectRole::Cooker) m.cookers.push_back({o.matrix[12], o.matrix[14]});
    if (o.role == fa::FlmObjectRole::CookTile) m.cook_tiles.push_back({o.matrix[12], o.matrix[14]});
  }
  if (bait != nullptr) {
    std::vector<float> xyz;
    if (!model(bait->relative_path(), xyz, error)) return false;
    if (xyz.size() < 3) {
      error = "bait spot model " + bait->model + " has no vertices";
      return false;
    }
    // World box of the transformed vertices (LeModel; R3 map_objects computes the
    // same box the same way). The model is static (no clips): vertex * object matrix (row vectors).
    const auto& w = bait->matrix;
    std::array<float, 3> lo{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
                            std::numeric_limits<float>::max()};
    std::array<float, 3> hi{-lo[0], -lo[1], -lo[2]};
    for (std::size_t i = 0; i + 2 < xyz.size(); i += 3) {
      const float x = xyz[i], y = xyz[i + 1], z = xyz[i + 2];
      const std::array<float, 3> p = {x * w[0] + y * w[4] + z * w[8] + w[12], x * w[1] + y * w[5] + z * w[9] + w[13],
                                      x * w[2] + y * w[6] + z * w[10] + w[14]};
      for (int k = 0; k < 3; ++k) {
        lo[static_cast<std::size_t>(k)] = std::min(lo[static_cast<std::size_t>(k)], p[static_cast<std::size_t>(k)]);
        hi[static_cast<std::size_t>(k)] = std::max(hi[static_cast<std::size_t>(k)], p[static_cast<std::size_t>(k)]);
      }
    }
    m.has_bait_spot = true;
    m.bait_object = bait->index;
    m.bait_model = bait->model;
    m.bait_min = lo;
    m.bait_max = hi;
  }
  out = std::move(m);
  return true;
}

CookMapSource flm_cook_map_source(const fa::Vfs& vfs) {
  return [&vfs](int map) -> std::optional<CookMap> {
    if (map < 0 || map >= fa::kMapCount) return std::nullopt;
    std::vector<std::uint8_t> bytes;
    std::string error;
    const std::string path = std::string(fa::kMapDir) + fa::kMapFiles[map];
    fa::FlmMap flm;
    if (!vfs.read_loose(path, bytes, error) || !fa::load_flm(bytes, flm, error)) {
      clog("cooking map {}: {}", map, error);
      return std::nullopt;
    }
    auto model = [&vfs](const std::string& rel, std::vector<float>& xyz, std::string& err) {
      std::vector<std::uint8_t> data;
      if (!vfs.read_loose(std::string(fa::kMapDir) + rel, data, err)) return false;
      fa::i3d::Model mdl;
      fa::i3d::ParseOptions opt;
      opt.keep_texture_bytes = false;
      opt.decode_textures = false;
      if (!fa::i3d::parse_i3d(data, mdl, err, opt)) return false;
      for (const auto& mesh : mdl.meshes) {
        for (const auto& g : mesh.groups) xyz.insert(xyz.end(), g.positions.begin(), g.positions.end());
      }
      return true;
    };
    CookMap m;
    if (!build_cook_map(flm, map, model, m, error)) {
      clog("cooking map {}: {}", map, error);
      return std::nullopt;
    }
    return m;
  };
}

}  // namespace fc::world
