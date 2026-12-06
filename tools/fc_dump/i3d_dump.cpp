#include "tools/fc_dump/i3d_dump.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <vector>

#include "engine/assets/i3d.h"
#include "engine/assets/vfs.h"
#include "engine/core/text.h"

namespace fc_dump {

namespace {

namespace i3d = fc::assets::i3d;
using json = nlohmann::json;

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;

std::string u8(const std::string& cp949) { return fc::text::cp949_to_utf8(cp949); }

bool read_file(const std::filesystem::path& file, std::vector<std::uint8_t>& data) {
  std::ifstream f(file, std::ios::binary);
  if (!f) return false;
  data.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  return !f.bad();
}

// An existing path wins; otherwise a VFS path. The original loader reads through
// CIGDFile, so archive entries such as "Aquarium.IGD/AQ_A01E_BASE_01.I3D" work too.
bool read_model_file(const std::filesystem::path& game, const std::string& arg,
                     std::vector<std::uint8_t>& data, std::string& error) {
  const std::filesystem::path file(fc::text::utf8_to_wide(arg));
  std::error_code ec;
  if (std::filesystem::is_regular_file(file, ec)) {
    if (read_file(file, data)) return true;
    error = "cannot read " + arg;
    return false;
  }
  fc::assets::Vfs vfs;
  vfs.set_root(game);
  if (fc::assets::igd_upper(arg).find(".IGD") != std::string::npos && !vfs.mount(game, error)) {
    return false;
  }
  return vfs.read(arg, data, error);
}

json material_json(const i3d::Material& m) {
  return json{{"name", u8(m.name)},
              {"flags", m.flags},
              {"two_sided", m.two_sided()},
              {"alpha_blend", m.alpha_blend()},
              {"uv_scale", m.uv_scale},
              {"texture0", u8(m.texture0)},
              {"texture0_index", m.texture0_index},
              {"texture1", u8(m.texture1)},
              {"texture1_index", m.texture1_index}};
}

struct GroupStats {
  std::uint32_t max_index = 0;
  bool indices_ok = true;
  double min_weight_sum = 0, max_weight_sum = 0;
  int max_influences = 0;
};

GroupStats group_stats(const i3d::Group& g) {
  GroupStats s;
  for (std::uint32_t idx : g.indices) {
    s.max_index = std::max(s.max_index, idx);
    if (idx >= g.vertex_count()) s.indices_ok = false;
  }
  bool first = true;
  for (const i3d::SkinWeights& w : g.skin) {
    double sum = 0;
    int used = 0;
    for (int k = 0; k < 4; ++k) {
      sum += w.weight[k];
      if (w.weight[k] != 0.0f) used = k + 1;
    }
    s.max_influences = std::max(s.max_influences, used);
    if (first || sum < s.min_weight_sum) s.min_weight_sum = sum;
    if (first || sum > s.max_weight_sum) s.max_weight_sum = sum;
    first = false;
  }
  return s;
}

json textures_json(const i3d::Model& m) {
  json tex = json::array();
  for (std::size_t i = 0; i < m.textures.size(); ++i) {
    const auto& t = m.textures[i];
    json j{{"index", i},         {"key", u8(t.key)},  {"path", u8(t.path)},
           {"offset", t.data_offset}, {"size", t.data_size}, {"decoded", t.decoded}};
    if (t.decoded) {
      j["width"] = t.image.width;
      j["height"] = t.image.height;
      j["format"] = t.image.source_format == fc::assets::ImageFormat::Tga ? "tga" : "bmp";
      j["bpp"] = t.image.source_bpp;
      j["alpha"] = t.image.source_alpha;
      j["fnv1a64"] = std::format("{:016x}", fc::assets::fnv1a64(t.image.bgra));
    } else if (!t.decode_error.empty()) {
      j["error"] = t.decode_error;
    }
    tex.push_back(std::move(j));
  }
  return tex;
}

json meshes_json(const i3d::Model& m, bool verts) {
  json meshes = json::array();
  for (const auto& mn : m.meshes) {
    json groups = json::array();
    for (const auto& g : mn.groups) {
      const GroupStats s = group_stats(g);
      json j{{"id", g.id},
             {"vertices", g.vertex_count()},
             {"triangles", g.triangle_count()},
             {"max_index", s.max_index},
             {"indices_ok", s.indices_ok}};
      if (g.has_material) j["material"] = material_json(g.material);
      if (!g.skin.empty()) {
        j["skin"] = json{{"min_weight_sum", s.min_weight_sum},
                         {"max_weight_sum", s.max_weight_sum},
                         {"max_influences", s.max_influences}};
      }
      if (verts) {
        j["positions"] = g.positions;
        j["normals"] = g.normals;
        j["uvs"] = g.uvs;
        j["indices"] = g.indices;
        if (!g.skin.empty()) {
          json skin = json::array();
          for (const auto& w : g.skin) skin.push_back(json{{"bone", w.bone}, {"weight", w.weight}});
          j["skin_weights"] = skin;
        }
      }
      groups.push_back(std::move(j));
    }
    meshes.push_back(json{{"kind", mn.skinned ? "skinned" : "static"},
                          {"node_id", mn.node_id},
                          {"name", u8(mn.name)},
                          {"groups", groups}});
  }
  return meshes;
}

json clips_json(const i3d::Model& m, bool keys) {
  json clips = json::array();
  for (std::size_t i = 0; i < m.clips.size(); ++i) {
    const auto& c = m.clips[i];
    std::size_t np = 0, nr = 0, ns = 0;
    json tracks = json::array();
    for (const auto& t : c.tracks) {
      np += t.pos.size();
      nr += t.rot.size();
      ns += t.scale.size();
      if (!keys) continue;
      json pk = json::array(), rk = json::array(), sk = json::array();
      for (const auto& k : t.pos) pk.push_back(json{k.frame, k.v[0], k.v[1], k.v[2]});
      for (const auto& k : t.rot) rk.push_back(json{k.frame, k.q[0], k.q[1], k.q[2], k.q[3]});
      for (const auto& k : t.scale) sk.push_back(json{k.frame, k.v[0], k.v[1], k.v[2]});
      tracks.push_back(json{{"node_id", t.node_id}, {"has_pos", t.has_pos}, {"has_rot", t.has_rot},
                            {"has_scale", t.has_scale}, {"pos", pk}, {"rot", rk}, {"scale", sk}});
    }
    json cj{{"index", i},
            {"name", u8(c.name)},
            {"path", u8(c.path)},
            {"start_frame", c.start_frame},
            {"end_frame", c.end_frame},
            {"tracks", c.tracks.size()},
            {"pos_keys", np},
            {"rot_keys", nr},
            {"scale_keys", ns}};
    if (keys) cj["track_keys"] = tracks;
    clips.push_back(std::move(cj));
  }
  return clips;
}

}  // namespace

int i3d_model(const std::filesystem::path& game, const std::string& arg, bool keys, bool verts) {
  std::vector<std::uint8_t> data;
  std::string error;
  if (!read_model_file(game, arg, data, error)) {
    std::cerr << "fc_dump: " << error << "\n";
    return kExitFail;
  }
  i3d::Model m;
  if (!i3d::parse_i3d(data, m, error)) {
    std::cerr << "fc_dump: " << arg << ": " << error << "\n";
    return kExitFail;
  }
  json notes = json::array();
  for (const auto& n : m.notes) notes.push_back(u8(n));
  json nodes = json::array();
  for (std::size_t i = 0; i < m.nodes.size(); ++i) {
    const auto& n = m.nodes[i];
    nodes.push_back(json{{"index", i}, {"id", n.id}, {"parent", n.parent}, {"name", u8(n.name)},
                         {"pos", n.pos}, {"quat", n.quat}});
  }
  const json out{{"file", arg},
                 {"file_size", data.size()},
                 {"version", std::format("0x{:08X}", m.version)},
                 {"scene_name", u8(m.scene_name)},
                 {"vertices", m.vertex_count()},
                 {"triangles", m.triangle_count()},
                 {"notes", notes},
                 {"textures", textures_json(m)},
                 {"nodes", nodes},
                 {"meshes", meshes_json(m, verts)},
                 {"clips", clips_json(m, keys)}};
  std::cout << out.dump(1) << "\n";
  return kExitOk;
}

int i3d_scan(const std::string& folder_arg) {
  const std::filesystem::path folder(fc::text::utf8_to_wide(folder_arg));
  std::vector<std::filesystem::path> files;
  std::error_code ec;
  for (auto it = std::filesystem::recursive_directory_iterator(folder, ec);
       !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    if (it->is_regular_file() && _wcsicmp(it->path().extension().c_str(), L".i3d") == 0) {
      files.push_back(it->path());
    }
  }
  if (ec || files.empty()) {
    std::cerr << "fc_dump: no .i3d files under " << folder_arg
              << (ec ? ": " + ec.message() : std::string()) << "\n";
    return kExitFail;
  }
  std::sort(files.begin(), files.end());
  std::uint64_t ok = 0, failed = 0, bad = 0, verts = 0, tris = 0, clips = 0, textures = 0,
                tex_failed = 0, notes = 0;
  std::string out;
  std::vector<std::uint8_t> data;
  for (const auto& f : files) {
    json j{{"file", fc::text::wide_to_utf8(f.lexically_relative(folder).generic_wstring())}};
    i3d::Model m;
    std::string error;
    if (!read_file(f, data)) {
      error = "cannot read the file";
    }
    if (!error.empty() || !i3d::parse_i3d(data, m, error)) {
      j["ok"] = false;
      j["error"] = error;
      ++failed;
      out += j.dump() + "\n";
      continue;
    }
    ++ok;
    bool indices_ok = true, weights_ok = true;
    std::uint64_t groups = 0, np = 0, nr = 0, ns = 0, tex_ok = 0;
    for (const auto& mn : m.meshes) {
      for (const auto& g : mn.groups) {
        ++groups;
        const GroupStats s = group_stats(g);
        indices_ok = indices_ok && s.indices_ok;
        if (!g.skin.empty() && (std::abs(s.min_weight_sum - 1.0) > 1e-4 ||
                                std::abs(s.max_weight_sum - 1.0) > 1e-4)) {
          weights_ok = false;
        }
      }
    }
    for (const auto& c : m.clips) {
      for (const auto& t : c.tracks) {
        np += t.pos.size();
        nr += t.rot.size();
        ns += t.scale.size();
      }
    }
    for (const auto& t : m.textures) tex_ok += t.decoded ? 1 : 0;
    j.update(json{{"ok", true},
                  {"nodes", m.nodes.size()},
                  {"meshes", m.meshes.size()},
                  {"groups", groups},
                  {"vertices", m.vertex_count()},
                  {"triangles", m.triangle_count()},
                  {"textures", m.textures.size()},
                  {"textures_decoded", tex_ok},
                  {"clips", m.clips.size()},
                  {"pos_keys", np},
                  {"rot_keys", nr},
                  {"scale_keys", ns},
                  {"indices_ok", indices_ok},
                  {"weights_ok", weights_ok},
                  {"notes", m.notes.size()}});
    if (!indices_ok || !weights_ok) ++bad;
    verts += m.vertex_count();
    tris += m.triangle_count();
    clips += m.clips.size();
    textures += m.textures.size();
    tex_failed += m.textures.size() - tex_ok;
    notes += m.notes.size();
    out += j.dump() + "\n";
  }
  out += json{{"totals", json{{"files", files.size()},
                              {"ok", ok},
                              {"failed", failed},
                              {"bad_geometry", bad},
                              {"vertices", verts},
                              {"triangles", tris},
                              {"clips", clips},
                              {"textures", textures},
                              {"textures_failed", tex_failed},
                              {"notes", notes}}}}
             .dump() +
         "\n";
  std::fwrite(out.data(), 1, out.size(), stdout);
  return failed == 0 && bad == 0 && tex_failed == 0 ? kExitOk : kExitFail;
}

}  // namespace fc_dump
