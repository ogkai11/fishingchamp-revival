// LoadMap: the map loading sequence of FL_MAIN\Procedure\LoadMap.cpp, ported on
// top of the asset layer (engine/assets/flm.h, itc.h, itf.h). Phase A4.
//
// Order (each step logs the original failure line and stops the load, like the original):
//   open Models\Map\<file > "%s - Map File Open FAILED!" (line 0x65)
//   header "Read Terrain File Header FAILED!" (0x6F)
//   terrain (+ tile set / tile textures, "Load Terrain FAILED!" (0x7E)
//     water texture: LeHMap)
//   fish groups "Read Fish Group FAILED!" (0x88)
//   objects (+ model files) "Read Object List FAILED!" (0x96)
//   start range "Read StartRange FAILED!" (0x9E)
//   NPC list "Read Npc List FAILED!" (0xA4)
//   height meshes "Read HeightMesh List FAILED!" (0xAB)
//   lights "Read Light List FAILED!" (0xB2)
//   fish paths "Read Fish Path List FAILED!" (0xB9)
// Not done here (other phases): building GPU buffers (R3), loading the I3D models
// (A3/R2), cooker particles (A6), street-lamp sprites and the Misc.IGD terrain
// texture (R3/X1). The step that would do them is marked in load_map.cpp.
#pragma once

#include <string>
#include <vector>

#include "engine/assets/flm.h"
#include "engine/assets/itc.h"
#include "engine/assets/itf.h"
#include "engine/assets/vfs.h"

namespace fc::fl_main {

// One texture pack of the map's tile set (ITC name k -> Models\Map\TBase\<name>.itf).
struct TileTexturePack {
  std::string name;           // ITC entry, e.g. "B0101"
  std::string relative_path;  // "Models\Map\TBase\B0101.itf"
  bool loaded = false;        // LeTile result (a failure is logged, not fatal)
  fc::assets::ItfFile itf;
};

// The animated water texture of one water body (dd81 -> Models\Map\TWater\<name>).
struct WaterTexturePack {
  std::string relative_path;
  bool loaded = false;        // LeWaterBase result (ignored by the original)
  fc::assets::ItfFile itf;
};

// A distinct map model. The original shares a loaded model between objects whose model FILE
// NAME matches case-insensitively (searches its cache by name only).
struct MapModelRef {
  std::string name;           // object model name (first spelling seen)
  std::string relative_path;  // "Models\Map\MapObj\" + subdir + name of the first object using it
  bool exists = false;        // the file is there (the I3D itself is parsed by A3)
  std::vector<int> objects;   // object indices sharing it
};

struct LoadedMap {
  int map_index = -1;
  std::string file_name;      // "Forest.flm"
  std::string relative_path;  // "Models\Map\Forest.flm"
  fc::assets::FlmMap flm;
  std::string tileset_path;   // "Models\Map\TSet\B01.itc"
  fc::assets::ItcFile tileset;
  std::vector<TileTexturePack> tile_textures;
  std::vector<WaterTexturePack> water_textures;
  std::vector<MapModelRef> models;

  // Object lists as builds them (indices into flm.objects, file order).
  std::vector<int> chairs;      // seat number = position
  std::vector<int> cook_tiles;
  std::vector<int> bait_spots;
  std::vector<int> anim_npcs;
  std::vector<int> cookers;     // (non-empty -> cooker particle data)
  std::vector<int> npcs;        // (interactive: quest / repair / collection)
  int bait_name_object = -1;    // the last object whose model name starts with "Bait"
};

// Loads map `map_index` (0..10) from the game folder of `vfs` (loose files). Logs like the
// original and returns false with `error` = the LoadMap.cpp message on failure.
bool load_map(const fc::assets::Vfs& vfs, int map_index, LoadedMap& out, std::string& error);

// The height and walk state at (x, z), as the avatar move code does
// a height mesh wins; otherwise the terrain gives the height and the tile,
// and the tile attribute decides whether the step is allowed.
struct WalkSample {
  bool on_height_mesh = false;
  int tile = -1;               // terrain tile (-1 outside the grid or on a height mesh)
  float y = 0;                 // the walking height (unchanged input y when nothing applies)
  bool blocked = false;        // tile < 0, attribute 1, or attribute 400 (x00 of the cook range)
  bool cooking_area = false;   // attribute / 100 == 4
};
WalkSample walk_sample(const LoadedMap& map, float x, float y, float z);

}  // namespace fc::fl_main
