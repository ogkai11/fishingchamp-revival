// What bait collection and cooking need to know about a map (phase L3): the bait spot's box
// and the cooking-area tiles. Built from the real .flm (A4b object list + tile attributes) and
// the bait spot model (.i3d), like the client builds them at LoadMap.
//
//   bait spot: the last object whose model name starts with "Bait" is kept at
//               (Bait_collection_01.i3d, flag 0x400 on every shipped map that has
//               one). The idle state sends CollectBaitStartReq only while the avatar's
//               (x, z) is inside the quad built from that model's world box
//               = LeModel: min x, min y, min z, max x, -, max z, tested with
//               (point-in-polygon, engine/assets point_in_polygon_xz).
//   cooking tile walk attribute / 100 == 4 sets the avatar's cooking-area flag
//               (move step, fl_main::walk_sample); the keep-net panel offers
//               "Start cooking?" only with that flag set (@). Attribute 400 is
//               the blocked middle of a cooker (the step stops there); 401..406 surround the
//               cookers (am_cook_01.i3d, flag 0x10000) and cooking tiles (flag 0x1000).
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace fc::assets {
class Vfs;
struct FlmMap;
}  // namespace fc::assets

namespace fc::world {

struct CookMap {
  int map = -1;
  // The bait spot (none on Blue Dragon, Aquafarm, Bamboo Forest and Tournament).
  bool has_bait_spot = false;
  int bait_object = -1;               // FLM object index
  std::string bait_model;             // e.g. "Bait_collection_01.i3d"
  std::array<float, 3> bait_min{};    // world box of the model (x, y, z)
  std::array<float, 3> bait_max{};
  // Terrain tiles: attribute per tile, row-major grid_x * floor(z) + floor(x).
  int grid_x = 0, grid_z = 0;
  std::vector<std::int32_t> tile_attribute;
  // Object positions (x, z) of cookers (0x10000) and cooking tiles (0x1000), for state and docs.
  std::vector<std::array<float, 2>> cookers, cook_tiles;

  // is (x, z) inside the bait spot's quad? `margin` widens the box
  // (server tolerance, A-L3-02; the client tests with 0).
  bool in_bait_spot(float x, float z, float margin = 0.0f) const;
  // The tile's walk attribute at (x, z), or -1 outside the grid (tile rule).
  int attribute_at(float x, float z) const;
  // The cooking-area rule of the move step: attribute / 100 == 4 and not the blocked x00.
  bool in_cooking_area(float x, float z) const;
  // A point of the bait spot / of each cooking area that the rules accept (tests, scenarios):
  // the centre of the box, and the centre of the first tile of every area id 401..499.
  std::array<float, 2> bait_spot_centre() const;
  std::vector<std::array<float, 3>> cooking_area_points() const;  // (x, z, attribute)

  nlohmann::json to_json() const;
};

// Builds a CookMap from a loaded FLM and a model loader (relative path under Models\Map\, e.g.
// "MapObj\Artifact\Bait_collection_01.i3d" -> vertex positions of the static model). False
// with `error` when the bait model cannot be read.
using ModelPositions = std::function<bool(const std::string& relative, std::vector<float>& xyz, std::string& error)>;
bool build_cook_map(const assets::FlmMap& flm, int map, const ModelPositions& model, CookMap& out, std::string& error);

// The cook map of map `index` (0..10), or nullopt without data (then the server skips the range
// checks, A-L3-02).
using CookMapSource = std::function<std::optional<CookMap>(int map_index)>;
// From the real install: Models\Map\<file > + the bait spot model. The VFS must
// outlive the source.
CookMapSource flm_cook_map_source(const assets::Vfs& vfs);

}  // namespace fc::world
