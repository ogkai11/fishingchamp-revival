#include "fl_main/load_map.h"

#include <cstdint>
#include <format>

#include "engine/core/log.h"

namespace fc::fl_main {
namespace {

namespace fa = fc::assets;

constexpr const char* kLoadMapCpp =
    "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_MAIN\\Procedure\\LoadMap.cpp";

// LeCLogger::PrintErrTag (PrintPos "%s(%ld): %s ") followed by Print(msg).
// The original writes the position and the message as two calls; we write one line.
void log_error(int line, const std::string& message) {
  fc::log::linef("{}({}): ERROR: {}", kLoadMapCpp, line, message);
}

std::string lower_ascii(std::string s) {
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return s;
}

// LeHMap: ITC = TSet\ + tileset + ".itc" (failure: "Load ITC FAILED!" -> terrain fails);
// then for every ITC name, LeTile on TBase\ + name + ".itf" (result not checked).
bool load_tile_textures(const fa::Vfs& vfs, LoadedMap& out, std::string& error) {
  out.tileset_path = std::string(fa::kTileSetDir) + out.flm.terrain.tileset + ".itc";
  std::vector<std::uint8_t> bytes;
  std::string e;
  if (!vfs.read_loose(out.tileset_path, bytes, e) || !fa::parse_itc(bytes, out.tileset, e)) {
    error = "Load ITC FAILED! " + out.tileset_path + ": " + e;
    return false;
  }
  for (const std::string& name : out.tileset.names) {
    TileTexturePack p;
    p.name = name;
    p.relative_path = std::string(fa::kTileTextureDir) + name + ".itf";
    std::string ie;
    p.loaded = vfs.read_loose(p.relative_path, bytes, ie) &&
               fa::parse_itf(bytes, fa::ItfKind::Tile, p.itf, ie);
    if (!p.loaded) fc::log::linef("LeTile: {} - {}", p.relative_path, ie);
    out.tile_textures.push_back(std::move(p));
  }
  // Water: -> LeWaterAni -> LeWaterBase (result ignored).
  for (const fa::FlmWater& w : out.flm.terrain.water) {
    WaterTexturePack p;
    p.relative_path = std::string(fa::kWaterDir) + w.texture;
    std::string we;
    p.loaded = vfs.read_loose(p.relative_path, bytes, we) &&
               fa::parse_itf(bytes, fa::ItfKind::Water, p.itf, we);
    if (!p.loaded) fc::log::linef("LeWaterBase: {} - {}", p.relative_path, we);
    out.water_textures.push_back(std::move(p));
  }
  return true;
}

// The object-list side: model cache and the role lists.
void build_object_lists(const fa::Vfs& vfs, LoadedMap& out) {
  for (const fa::FlmObject& o : out.flm.objects) {
    // _stricmp on the model name only (not the sub-folder).
    const std::string key = lower_ascii(o.model);
    MapModelRef* ref = nullptr;
    for (MapModelRef& m : out.models) {
      if (lower_ascii(m.name) == key) {
        ref = &m;
        break;
      }
    }
    if (ref == nullptr) {
      MapModelRef m;
      m.name = o.model;
      m.relative_path = std::string(fa::kMapObjectDir) + o.subdir + o.model;
      m.exists = vfs.exists_loose(m.relative_path);
      if (!m.exists) {
        // line 0x245; the original goes on without the object's model.
        log_error(0x245, m.relative_path + " - Load Object FAILED in ReadObjectList()");
      }
      out.models.push_back(std::move(m));
      ref = &out.models.back();
    }
    ref->objects.push_back(o.index);

    if (o.chair_number >= 0) out.chairs.push_back(o.index);
    switch (o.role) {
      case fa::FlmObjectRole::CookTile: out.cook_tiles.push_back(o.index); break;
      case fa::FlmObjectRole::BaitSpot: out.bait_spots.push_back(o.index); break;
      case fa::FlmObjectRole::AnimNpc: out.anim_npcs.push_back(o.index); break;
      case fa::FlmObjectRole::Cooker: out.cookers.push_back(o.index); break;
      default: break;
    }
    if (o.is_npc) out.npcs.push_back(o.index);
    if (o.bait_name) out.bait_name_object = o.index;
  }
  // Cookers present -> loads the cooker particle data (phase A6 / X1, not here).
}

}  // namespace

// LoadMap
bool load_map(const fa::Vfs& vfs, int map_index, LoadedMap& out, std::string& error) {
  out = LoadedMap{};
  if (map_index < 0 || map_index >= fa::kMapCount) {
    error = std::format("map index {} is not 0..{}", map_index, fa::kMapCount - 1);
    return false;
  }
  out.map_index = map_index;
  out.file_name = fa::kMapFiles[map_index];
  out.relative_path = std::string(fa::kMapDir) + out.file_name;  // sprintf("%s%s", ...)

  std::vector<std::uint8_t> bytes;
  std::string e;
  if (!vfs.read_loose(out.relative_path, bytes, e)) {
    error = out.relative_path + " - Map File Open FAILED!";
    log_error(0x65, error);
    return false;
  }

  fa::FlmReader r(bytes, out.flm);
  auto fail = [&](int line, const char* message, const std::string& inner) {
    if (!inner.empty()) fc::log::line(inner);
    log_error(line, message);
    r.finish();
    error = std::string(message) + (inner.empty() ? "" : " (" + inner + ")");
    return false;
  };

  if (!r.read_header(e)) return fail(0x6F, "Read Terrain File Header FAILED!", e);
  if (!r.read_terrain(e)) return fail(0x7E, "Load Terrain FAILED!", e);
  if (!load_tile_textures(vfs, out, e)) return fail(0x7E, "Load Terrain FAILED!", e);
  if (!r.read_fish_groups(e)) return fail(0x88, "Read Fish Group FAILED!", e);
  // loading-screen progress (FL_2DUI).
  if (!r.read_objects(e)) return fail(0x96, "Read Object List FAILED!", e);
  if (!r.read_start_range(e)) return fail(0x9E, "Read StartRange FAILED!", e);
  if (!r.read_npc_list(e)) return fail(0xA4, "Read Npc List FAILED!", e);
  if (!r.read_height_meshes(e)) return fail(0xAB, "Read HeightMesh List FAILED!", e);
  // Lights: FLStreetLamp sprites are created here in the original (X1).
  if (!r.read_lights(e)) return fail(0xB2, "Read Light List FAILED!", e);
  if (!r.read_fish_paths(e)) return fail(0xB9, "Read Fish Path List FAILED!", e);
  r.finish();
  for (const std::string& w : out.flm.warnings) fc::log::line("LoadMap: " + w);
  build_object_lists(vfs, out);
  // fclose; terrain extra texture (R3).
  return true;
}

// (avatar move step)
WalkSample walk_sample(const LoadedMap& map, float x, float y, float z) {
  WalkSample s;
  fa::Vec3f p{x, y, z};
  if (fa::height_mesh_height(map.flm, p)) {
    s.on_height_mesh = true;
    s.y = p.y;
    return s;
  }
  s.tile = fa::terrain_height_in_place(map.flm.terrain, p);
  s.y = p.y;
  if (s.tile < 0) {
    s.blocked = true;
    return s;
  }
  const std::int32_t attr = map.flm.terrain.tiles[static_cast<std::size_t>(s.tile)].attribute();
  if (attr / 100 == 4) {
    s.cooking_area = true;
    if (attr % 100 == 0) s.blocked = true;
  }
  if (attr == 1) s.blocked = true;
  return s;
}

}  // namespace fc::fl_main
