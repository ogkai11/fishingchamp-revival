#include "tools/fc_dump/map_cmds.h"

#include <algorithm>
#include <cstdio>
#include <format>
#include <fstream>
#include <iostream>
#include <map>
#include <nlohmann/json.hpp>
#include <vector>

#include "engine/assets/flm.h"
#include "engine/assets/image.h"
#include "engine/assets/itc.h"
#include "engine/assets/itf.h"
#include "engine/core/text.h"

namespace fc::tools {
namespace {

using json = nlohmann::json;
namespace fa = fc::assets;

bool read_file(const std::filesystem::path& p, std::vector<std::uint8_t>& out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  return true;
}

std::filesystem::path wide(const std::string& utf8) {
  return std::filesystem::path(fc::text::utf8_to_wide(utf8));
}
std::string utf8(const std::filesystem::path& p) { return fc::text::wide_to_utf8(p.wstring()); }
std::string str(const std::string& cp949) { return fc::text::cp949_to_utf8(cp949); }

// An existing path wins; otherwise the path is taken relative to the game folder.
std::filesystem::path resolve(const std::filesystem::path& game, const std::string& arg) {
  std::error_code ec;
  const auto p = wide(arg);
  if (std::filesystem::is_regular_file(p, ec)) return p;
  return game / p;
}

json v3(const fa::Vec3f& v) { return json::array({v.x, v.y, v.z}); }
template <class A>
json arr(const A& a) {
  json j = json::array();
  for (const auto& x : a) j.push_back(x);
  return j;
}

// {"k": v, ..., "arr": [ one compact element per line ], ...}: arrays of objects go one per line.
void print_doc(const json& doc) {
  std::string out = "{\n";
  bool first = true;
  for (auto it = doc.begin(); it != doc.end(); ++it) {
    if (!first) out += ",\n";
    first = false;
    out += " " + json(it.key()).dump() + ": ";
    const json& v = it.value();
    if (v.is_array() && !v.empty() && (v.front().is_object() || v.front().is_array())) {
      out += "[\n";
      for (std::size_t i = 0; i < v.size(); ++i) {
        out += "  " + v[i].dump() + (i + 1 < v.size() ? ",\n" : "\n");
      }
      out += " ]";
    } else {
      out += v.dump();
    }
  }
  out += "\n}\n";
  std::fwrite(out.data(), 1, out.size(), stdout);
}

const char* role_name(fa::FlmObjectRole r) {
  switch (r) {
    case fa::FlmObjectRole::CookTile: return "cook_tile";
    case fa::FlmObjectRole::BaitSpot: return "bait_spot";
    case fa::FlmObjectRole::AnimNpc: return "anim_npc";
    case fa::FlmObjectRole::Cooker: return "cooker";
    default: return "";
  }
}

json terrain_json(const fa::FlmTerrain& t) {
  float hmin = 0, hmax = 0;
  if (!t.vertices.empty()) {
    hmin = hmax = t.vertices[0].pos[1];
    for (const auto& v : t.vertices) {
      hmin = std::min(hmin, v.pos[1]);
      hmax = std::max(hmax, v.pos[1]);
    }
  }
  std::map<int, int> attr, base_itf;
  int water_tiles = 0, lamp_tiles = 0;
  for (std::size_t i = 0; i < t.tiles.size(); ++i) {
    ++attr[t.tiles[i].attribute()];
    ++base_itf[t.tiles[i].base_itf()];
    if (t.tiles[i].lamp_lit()) ++lamp_tiles;
    if (i < t.water_flags.size() && t.water_flags[i] != 0) ++water_tiles;
  }
  json attr_j = json::object(), base_j = json::object();
  for (auto [k, n] : attr) attr_j[std::to_string(k)] = n;
  for (auto [k, n] : base_itf) base_j[std::to_string(k)] = n;
  json qt = json::object();
  if (!t.quadtree.empty()) {
    const auto& r = t.quadtree[0];
    long long refs = 0;
    for (const auto& n : t.quadtree) refs += n.object_count;
    qt = {{"nodes", t.quadtree.size()},
          {"levels", t.quadtree_levels},
          {"root", {{"object_count", r.object_count},
                    {"y_min", r.y_min},
                    {"y_max", r.y_max},
                    {"radius", r.radius},
                    {"centre", json::array({r.centre[0], r.centre[1], r.centre[2]})}}},
          {"total_object_refs", refs}};
  }
  json layer = json::array();
  for (const auto& g : t.tile_layer) {
    int nondefault = 0;
    for (const auto& e : g.entries) {
      if (!(e.a == 0xFFFFFFFFu && e.b == 0xFFFFFFFFu && e.c == 0 && e.d == 0 && e.corners_zero)) {
        ++nondefault;
      }
    }
    layer.push_back({{"entries", g.entries.size()}, {"non_default_entries", nondefault}});
  }
  return {{"scale", t.scale},
          {"has_map_id", t.has_map_id},
          {"editor_map_id", t.editor_map_id},
          {"grid_x", t.grid_x},
          {"grid_z", t.grid_z},
          {"tileset", str(t.tileset)},
          {"tiles", t.tile_count()},
          {"vertices", t.vertices.size()},
          {"has_vertices", t.has_vertices},
          {"has_tiles", t.has_tiles},
          {"has_water_flags", t.has_water_flags},
          {"height_min", hmin},
          {"height_max", hmax},
          {"water_tiles", water_tiles},
          {"lamp_lit_tiles", lamp_tiles},
          {"tile_attribute_histogram", attr_j},
          {"tile_base_itf_histogram", base_j},
          {"quadtree", qt},
          {"tile_layer_groups", layer}};
}

}  // namespace

int dump_flm(const std::filesystem::path& game, const std::string& map, bool tiles) {
  std::filesystem::path file;
  std::error_code ec;
  if (std::filesystem::is_regular_file(wide(map), ec)) {
    file = wide(map);
  } else if (!map.empty() && std::all_of(map.begin(), map.end(), [](char c) { return c >= '0' && c <= '9'; })) {
    const int idx = std::stoi(map);
    if (idx < 0 || idx >= fa::kMapCount) {
      std::cerr << "fc_dump: map index " << idx << " is not 0..10\n";
      return 1;
    }
    file = game / wide(fa::kMapDir) / wide(fa::kMapFiles[idx]);
  } else {
    file = game / wide(fa::kMapDir) / wide(map);
    if (!file.has_extension()) file += L".flm";
  }
  std::vector<std::uint8_t> bytes;
  if (!read_file(file, bytes)) {
    std::cerr << "fc_dump: cannot read " << utf8(file) << "\n";
    return 1;
  }
  fa::FlmMap m;
  std::string error;
  const bool ok = fa::load_flm(bytes, m, error);

  json doc;
  doc["file"] = utf8(file);
  doc["ok"] = ok;
  if (!ok) doc["error"] = error;
  doc["bytes_total"] = m.bytes_total;
  doc["bytes_consumed"] = m.bytes_consumed;
  doc["trailing_bytes"] = static_cast<long long>(m.bytes_total) - static_cast<long long>(m.bytes_consumed);
  doc["file_magic"] = std::format("0x{:08X}", m.file_magic);
  doc["file_version"] = std::format("0x{:08X}", m.file_version);
  doc["terrain"] = terrain_json(m.terrain);
  json counts = {{"objects", m.objects.size()},
                 {"chairs", m.chairs.size()},
                 {"npcs", std::count_if(m.objects.begin(), m.objects.end(), [](const auto& o) { return o.is_npc; })},
                 {"npc_list", m.npc_list.size()},
                 {"height_meshes", m.height_meshes.size()},
                 {"height_mesh_objects", m.height_mesh_object_count},
                 {"lights", m.lights.size()},
                 {"fish_groups", m.fish_groups.size()},
                 {"fish_paths", m.fish_paths.size()},
                 {"water_bodies", m.terrain.water.size()}};
  doc["counts"] = counts;
  doc["start_min"] = v3(m.start_min);
  doc["start_max"] = v3(m.start_max);
  json chunk_tags = json::array();
  for (const auto& c : m.chunks) chunk_tags.push_back(std::format("{:04x}", c.tag));
  doc["chunk_tags"] = chunk_tags;
  doc["warnings"] = m.warnings;

  json water = json::array();
  for (const auto& w : m.terrain.water) {
    json j = {{"has_params", w.has_params}, {"params", arr(w.params)},     {"has_anim", w.has_anim},
              {"anim", w.anim},             {"texture", str(w.texture)},   {"vertex_count", w.vertex_count_raw},
              {"has_vertex_count", w.has_vertex_count}};
    if (!w.vertices.empty()) {
      float mn[3], mx[3];
      for (int k = 0; k < 3; ++k) mn[k] = mx[k] = w.vertices[0].pos[k];
      for (const auto& v : w.vertices) {
        for (int k = 0; k < 3; ++k) {
          mn[k] = std::min(mn[k], v.pos[k]);
          mx[k] = std::max(mx[k], v.pos[k]);
        }
      }
      j["bbox_min"] = json::array({mn[0], mn[1], mn[2]});
      j["bbox_max"] = json::array({mx[0], mx[1], mx[2]});
    }
    water.push_back(j);
  }
  doc["water"] = water;

  json groups = json::array();
  for (const auto& g : m.fish_groups) groups.push_back({{"sorts", g.sorts}});
  doc["fish_groups"] = groups;
  json npcs = json::array();
  for (const auto& n : m.npc_list) npcs.push_back({{"name", str(n.name)}, {"matrix", arr(n.matrix)}});
  doc["npc_list"] = npcs;

  json objects = json::array();
  for (const auto& o : m.objects) {
    objects.push_back({{"index", o.index},
                       {"model", str(o.model)},
                       {"subdir", str(o.subdir)},
                       {"path", str(std::string(fa::kMapObjectDir) + o.subdir + o.model)},
                       {"flags", o.flags},
                       {"flags_hex", std::format("0x{:X}", o.flags)},
                       {"role", role_name(o.role)},
                       {"chair_number", o.chair_number},
                       {"is_npc", o.is_npc},
                       {"npc_kind", static_cast<int>(o.npc_kind)},
                       {"height_mesh", o.height_mesh},
                       {"bait_name", o.bait_name},
                       {"u100", o.u100},
                       {"matrix", arr(o.matrix)},
                       {"matrix_flag", o.matrix_flag},
                       {"b14c", o.b14c},
                       {"b14d", o.b14d},
                       {"b14e", o.b14e},
                       {"pad", o.pad}});
  }
  doc["objects"] = objects;
  json chairs = json::array();
  for (const auto& c : m.chairs) {
    chairs.push_back({{"seat", c.seat},
                      {"object_index", c.object_index},
                      {"position", v3(c.position)},
                      {"look", v3(c.look)},
                      {"look_yaw_deg", c.look_yaw_deg},
                      {"avatar_yaw_deg", c.avatar_yaw_deg}});
  }
  doc["chairs"] = chairs;
  json meshes = json::array();
  for (const auto& h : m.height_meshes) {
    json outline = json::array(), quads = json::array(), planes = json::array();
    for (const auto& p : h.outline) outline.push_back(v3(p));
    bool unused_zero = true;
    for (std::uint32_t q = 0; q < 10; ++q) {
      bool zero = true;
      for (const auto& p : h.quads[q]) zero = zero && p.x == 0 && p.y == 0 && p.z == 0;
      for (float x : h.planes[q]) zero = zero && x == 0;
      if (q < h.quad_count) {
        json quad = json::array();
        for (const auto& p : h.quads[q]) quad.push_back(v3(p));
        quads.push_back(quad);
        planes.push_back(arr(h.planes[q]));
      } else if (!zero) {
        unused_zero = false;
      }
    }
    meshes.push_back({{"object_index", h.object_index},
                      {"quad_count", h.quad_count},
                      {"outline", outline},
                      {"quads", quads},
                      {"planes", planes},
                      {"unused_quads_zero", unused_zero}});
  }
  doc["height_meshes"] = meshes;
  json lights = json::array();
  for (const auto& l : m.lights) {
    json cells = json::array();
    for (const auto& c : l.cells) {
      json cell = json::array({c.tile});
      for (float x : c.uv) cell.push_back(x);
      cells.push_back(cell);
    }
    lights.push_back({{"enabled", l.enabled},
                      {"position", v3(l.position)},
                      {"position2", v3(l.position2)},
                      {"matrix", arr(l.matrix)},
                      {"matrix_flag", l.matrix_flag},
                      {"cells", cells}});
  }
  doc["lights"] = lights;
  json paths = json::array();
  for (const auto& p : m.fish_paths) paths.push_back({{"points_xz", p.points}});
  doc["fish_paths"] = paths;
  if (tiles) {
    json t = json::array();
    for (const auto& tile : m.terrain.tiles) t.push_back(arr(tile.raw));
    doc["tile_records"] = t;
    json wf = json::array();
    for (auto x : m.terrain.water_flags) wf.push_back(x);
    doc["water_flags"] = wf;
  }
  print_doc(doc);
  if (!ok) std::cerr << "fc_dump: " << error << "\n";
  return ok ? 0 : 1;
}

int dump_itf(const std::filesystem::path& game, const std::string& file, bool water) {
  const auto path = resolve(game, file);
  std::vector<std::uint8_t> bytes;
  if (!read_file(path, bytes)) {
    std::cerr << "fc_dump: cannot read " << utf8(path) << "\n";
    return 1;
  }
  fa::ItfFile itf;
  std::string error;
  const bool ok = fa::parse_itf(bytes, water ? fa::ItfKind::Water : fa::ItfKind::Tile, itf, error);
  int failed = 0;
  auto list = [&](const std::vector<fa::ItfTexture>& ts) {
    json a = json::array();
    for (const auto& t : ts) {
      fa::Image img;
      std::string e;
      json j = {{"name", str(t.name)}, {"size", t.data.size()}};
      if (fa::decode_image(t.data, img, e, t.name)) {
        j["width"] = img.width;
        j["height"] = img.height;
        j["bpp"] = img.source_bpp;
        j["alpha"] = img.source_alpha;
        j["format"] = img.source_format == fa::ImageFormat::Tga ? "tga" : "bmp";
        j["fnv1a64"] = std::format("{:016x}", fa::fnv1a64(img.bgra));
      } else {
        j["decode_error"] = e;
        ++failed;
      }
      a.push_back(j);
    }
    return a;
  };
  json doc = {{"file", utf8(path)}, {"ok", ok}, {"kind", water ? "water" : "tile"}};
  if (!ok) doc["error"] = error;
  doc["base_count"] = itf.base_count;
  doc["blend"] = list(itf.blend);
  doc["base"] = list(itf.base);
  doc["decode_failures"] = failed;
  print_doc(doc);
  if (!ok) std::cerr << "fc_dump: " << error << "\n";
  return ok && failed == 0 ? 0 : 1;
}

int dump_itc(const std::filesystem::path& game, const std::string& file) {
  const auto path = resolve(game, file);
  std::vector<std::uint8_t> bytes;
  if (!read_file(path, bytes)) {
    std::cerr << "fc_dump: cannot read " << utf8(path) << "\n";
    return 1;
  }
  fa::ItcFile itc;
  std::string error;
  const bool ok = fa::parse_itc(bytes, itc, error);
  json names = json::array();
  for (const auto& n : itc.names) names.push_back(str(n));
  json doc = {{"file", utf8(path)}, {"ok", ok}, {"names", names}};
  if (!ok) doc["error"] = error;
  std::cout << doc.dump() << "\n";
  return ok ? 0 : 1;
}

}  // namespace fc::tools
