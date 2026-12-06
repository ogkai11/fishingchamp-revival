#include "tools/fc_dump/effect_cmds.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <optional>

#include "engine/assets/aqu.h"
#include "engine/assets/i2e.h"
#include "engine/assets/igd.h"
#include "engine/assets/ptc.h"
#include "engine/assets/ref.h"
#include "engine/assets/vfs.h"
#include "engine/core/msvc_rand.h"
#include "engine/core/text.h"
#include "fl_sfx/core/particle_system.h"

namespace fc::tools {
namespace {

using json = nlohmann::ordered_json;
namespace fa = fc::assets;
using Bytes = std::vector<std::uint8_t>;

constexpr int kOk = 0, kFail = 1, kUsage = 2;

std::string u8(const std::string& cp949) { return fc::text::cp949_to_utf8(cp949); }
json v3(float x, float y, float z) { return json::array({x, y, z}); }
template <class V>
json v3(const V& v) {
  return v3(v.x, v.y, v.z);
}

bool read_file(const std::filesystem::path& p, Bytes& out) {
  std::ifstream f(p, std::ios::binary);
  if (!f) return false;
  out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  return !f.bad();
}

bool has_ext(const std::string& name, const char* ext) {
  return fa::igd_upper(name).ends_with(fa::igd_upper(ext));
}

// The archives a bare name of this kind is looked up in.
std::vector<fa::ArchiveId> archives_for(const std::string& kind) {
  if (kind == "ptc" || kind == "i2e") return {fa::ArchiveId::Effect, fa::ArchiveId::Aquarium};
  if (kind == "aqu") return {fa::ArchiveId::Aquarium};
  return {};
}
std::string ext_for(const std::string& kind) {
  return kind == "ref" ? ".ref" : "." + fa::igd_upper(kind);
}

// Resolves <file> (see the header) and reads it. `label` = the name printed in the output.
bool load(const std::filesystem::path& game, const std::string& kind, const std::string& arg,
          Bytes& out, std::string& label, std::string& error) {
  label = arg;
  std::error_code ec;
  const std::filesystem::path direct(fc::text::utf8_to_wide(arg));
  if (std::filesystem::is_regular_file(direct, ec)) {
    if (read_file(direct, out)) return true;
    error = "cannot read " + arg;
    return false;
  }
  fa::Vfs vfs;
  vfs.set_root(game);
  if (fa::igd_upper(arg).find(".IGD") != std::string::npos) {
    if (!vfs.mount(game, error)) return false;
    return vfs.read(arg, out, error);
  }
  if (kind == "ref") {
    std::string rel = arg;
    if (!has_ext(rel, ".ref")) rel += ".ref";
    if (vfs.exists_loose(rel)) return vfs.read_loose(rel, out, error);
    rel = "Models/Item/FishingRod/" + rel;
    label = rel;
    return vfs.read_loose(rel, out, error);
  }
  if (!vfs.mount(game, error)) return false;
  std::string name = arg;
  if (!has_ext(name, ext_for(kind).c_str())) name += ext_for(kind);
  for (const auto id : archives_for(kind)) {
    if (vfs.find(id, name) != nullptr) {
      label = std::string(fa::archive_name(id)) + ".IGD/" + name;
      return vfs.read(id, name, out, error);
    }
  }
  if (vfs.exists_loose(arg)) return vfs.read_loose(arg, out, error);
  error = "not found: " + arg;
  return false;
}

json ptc_json(const fa::PtcDef& d) {
  json colors = json::array();
  for (std::int32_t i = 0; i < d.color_count; ++i) {
    const auto& c = d.colors[static_cast<std::size_t>(i)];
    colors.push_back(json::array({c.b0, c.b1, c.b2}));
  }
  return json{{"layout", d.layout == fa::PtcLayout::kExe ? "exe" : "legacy"},
              {"type", d.type},
              {"bounds_min", v3(d.bounds_min)},
              {"bounds_max", v3(d.bounds_max)},
              {"count", d.count},
              {"spread_deg", d.spread_deg},
              {"gravity", d.gravity},
              {"life", json::array({d.life_min, d.life_range})},
              {"speed", json::array({d.speed_min, d.speed_range})},
              {"point_size", d.point_size},
              {"duration", d.duration},
              {"unused_48", d.unused_48},
              {"base_velocity", v3(d.base_velocity)},
              {"wobble", d.wobble},
              {"wobble_freq", json::array({d.wobble_freq_min, d.wobble_freq_range})},
              {"wobble_amp", json::array({d.wobble_amp_min, d.wobble_amp_range})},
              {"fade", json::array({d.fade_min, d.fade_range})},
              {"spread_xz", json::array({d.spread_x, d.spread_z})},
              {"color_count", d.color_count},
              {"colors", colors},
              {"loop", d.loop},
              {"texture", u8(d.texture)},
              {"bytes_consumed", d.bytes_consumed}};
}

json i2e_json(const fa::I2eFile& e) {
  json frames = json::array();
  for (const auto& f : e.frames) {
    json corners = json::array();
    for (const auto& c : f.corners) corners.push_back(v3(c));
    frames.push_back(json{{"corners", corners},
                          {"duration_ms", f.duration_ms},
                          {"unused_34", f.unused_34},
                          {"unused_38", f.unused_38},
                          {"u", f.u},
                          {"v", f.v},
                          {"unused_5c", f.unused_5c},
                          {"alpha", f.alpha}});
  }
  return json{{"texture", u8(e.texture)},
              {"frame_size", json::array({e.frame_width, e.frame_height})},
              {"texture_size", json::array({e.texture_width, e.texture_height})},
              {"frame_count", e.frame_count},
              {"grid", json::array({e.columns, e.rows})},
              {"screen_space", e.screen_space},
              {"loop", e.loop},
              {"frames", frames},
              {"bytes_consumed", e.bytes_consumed}};
}

json aqu_json(const fa::AquFile& a) {
  json views = json::array();
  for (const auto& v : a.views) views.push_back(json::array({v3(v.a), v3(v.b), v3(v.c)}));
  json walls = json::array();
  for (const auto& w : a.wall_textures) walls.push_back(u8(w));
  json objects = json::array();
  for (const auto& o : a.objects) {
    objects.push_back(json{{"model", u8(o.model)}, {"transform", o.transform}, {"matrix_tag", o.matrix_tag}, {"flags", o.flags}});
  }
  json pairs = json::array();
  for (const auto& p : a.pairs) pairs.push_back(json::array({p[0], p[1]}));
  json particles = json::array();
  for (const auto& p : a.particles) {
    particles.push_back(json{{"ptc", u8(p.ptc)}, {"position", v3(p.position)}});
  }
  json sprites = json::array();
  for (const auto& s : a.sprites) {
    float f = 0;
    std::memcpy(&f, &s.size_bits, 4);
    sprites.push_back(json{{"position", v3(s.position)},
                           {"size_bits", s.size_bits},
                           {"size_as_float", f},
                           {"texture", u8(s.texture)}});
  }
  return json{{"views", views},
              {"room_size", v3(a.size_x, a.size_y, a.size_z)},
              {"form_80", a.form_80},
              {"water_height", a.water_height},
              {"wall_count", a.wall_count},
              {"wall_mode", a.wall_mode},
              {"ambient", v3(a.ambient)},
              {"light_dir", v3(a.light_dir)},
              {"water_texture", u8(a.water_texture)},
              {"water_param", a.water_param},
              {"reflect_texture", u8(a.reflect_texture)},
              {"reflect_param", a.reflect_param},
              {"wall_textures", walls},
              {"objects", objects},
              {"pair_count", a.pair_count},
              {"form_14", a.form_14},
              {"form_18", a.form_18},
              {"pairs", pairs},
              {"particles", particles},
              {"sprites", sprites},
              {"bytes_consumed", a.bytes_consumed}};
}

json ref_json(const fa::RefFile& r) {
  json points = json::array();
  for (const auto& p : r.points) {
    points.push_back(json{{"submesh", p.submesh}, {"vertex", p.vertex}, {"node", u8(p.node)}});
  }
  json clips = json::array();
  for (const auto& c : r.clips) {
    clips.push_back(
        json{{"frame_start", c.frame_start}, {"frame_end", c.frame_end}, {"clip", u8(c.clip)}});
  }
  return json{{"points", points}, {"clips", clips}, {"bytes_consumed", r.bytes_consumed}};
}

// Parses `bytes` as `kind`; fills `doc` on success.
bool parse(const std::string& kind, const Bytes& bytes, json& doc, std::string& error) {
  if (kind == "ptc") {
    fa::PtcDef d;
    if (!fa::parse_ptc(bytes, d, error)) return false;
    doc = ptc_json(d);
  } else if (kind == "i2e") {
    fa::I2eFile e;
    if (!fa::parse_i2e(bytes, e, error)) return false;
    doc = i2e_json(e);
  } else if (kind == "aqu") {
    fa::AquFile a;
    if (!fa::parse_aqu(bytes, a, error)) return false;
    doc = aqu_json(a);
  } else {
    fa::RefFile r;
    if (!fa::parse_ref(bytes, r, error)) return false;
    doc = ref_json(r);
  }
  return true;
}

// `ptc <file> sim N [dt]`: the ported update from a fresh system at the origin, seed 1.
json simulate(const fa::PtcDef& def, const std::string& name, int steps, float dt) {
  using namespace fc::sfx;
  const EmitterKind kind = emitter_kind_for(name.c_str());
  ParticleSystem ps(kind);
  ps.load(def);
  ps.create();
  if (kind == EmitterKind::kExtended) {
    // Aquarium-style set-up 1 unit below a "water" plane (MONSTER uses kMonsterKillHeight).
    const bool monster = fa::igd_upper(name).find("MONSTER") != std::string::npos;
    if (monster) {
      ps.set_kill_height(kMonsterKillHeight);
    } else {
      setup_aquarium_emitter(ps, Vec3{0, 0, 0}, 1.0f);
    }
  }
  fc::MsvcRand rnd(1);
  ps.init_all(rnd);
  std::int32_t min_count = ps.count(), max_count = ps.count();
  bool finite = true;
  for (int s = 0; s < steps; ++s) {
    ps.update(dt, rnd);
    min_count = std::min(min_count, ps.count());
    max_count = std::max(max_count, ps.count());
    for (const auto& p : ps.particles()) {
      finite = finite && std::isfinite(p.position.x) && std::isfinite(p.position.y) &&
               std::isfinite(p.position.z) && std::isfinite(p.velocity.x) &&
               std::isfinite(p.velocity.y) && std::isfinite(p.velocity.z);
    }
  }
  Vec3 lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
  for (const auto& p : ps.particles()) {
    lo = {std::min(lo.x, p.position.x), std::min(lo.y, p.position.y), std::min(lo.z, p.position.z)};
    hi = {std::max(hi.x, p.position.x), std::max(hi.y, p.position.y), std::max(hi.z, p.position.z)};
  }
  const char* kname = kind == EmitterKind::kBasic ? "basic" : kind == EmitterKind::kSnow ? "snow"
                                                                                        : "extended";
  json out{{"kind", kname},     {"steps", steps},         {"dt", dt},
           {"count_file", def.count}, {"count_end", ps.count()}, {"count_min", min_count},
           {"count_max", max_count},  {"finite", finite},  {"rand_state", rnd.state()}};
  if (ps.count() > 0) {
    out["bbox_min"] = v3(lo);
    out["bbox_max"] = v3(hi);
  }
  return out;
}

int scan(const std::filesystem::path& game, const std::string& kind) {
  struct Item {
    std::string label;
    Bytes bytes;
  };
  std::vector<Item> items;
  std::string error;
  if (kind == "ref") {
    const auto root = game / L"Models" / L"Item";
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    for (const auto& e : std::filesystem::recursive_directory_iterator(root, ec)) {
      if (e.is_regular_file() && _wcsicmp(e.path().extension().c_str(), L".ref") == 0) {
        files.push_back(e.path());
      }
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files) {
      Item it;
      it.label = fc::text::wide_to_utf8(f.lexically_relative(game).generic_wstring());
      if (!read_file(f, it.bytes)) {
        std::cerr << "fc_dump: cannot read " << it.label << "\n";
        return kFail;
      }
      items.push_back(std::move(it));
    }
  } else {
    fa::Vfs vfs;
    if (!vfs.mount(game, error)) {
      std::cerr << "fc_dump: " << error << "\n";
      return kFail;
    }
    const std::string ext = ext_for(kind);
    for (const auto id : archives_for(kind)) {
      for (const auto& e : vfs.archive(id)->entries()) {
        if (!has_ext(e.name, ext.c_str())) continue;
        Item it;
        it.label = std::string(fa::archive_name(id)) + ".IGD/" + u8(e.name);
        if (!vfs.read(id, u8(e.name), it.bytes, error)) {
          std::cerr << "fc_dump: " << error << "\n";
          return kFail;
        }
        items.push_back(std::move(it));
      }
    }
  }
  int ok = 0, bad = 0;
  for (const auto& it : items) {
    json doc;
    std::string err;
    const bool parsed = parse(kind, it.bytes, doc, err);
    const std::size_t used = parsed ? doc["bytes_consumed"].get<std::size_t>() : 0;
    const bool full = parsed && used == it.bytes.size();
    (full ? ok : bad)++;
    json line{{"file", it.label}, {"size", it.bytes.size()}, {"ok", full}};
    if (parsed) line["bytes_consumed"] = used;
    if (!parsed) line["error"] = err;
    if (parsed && kind == "ptc") line["layout"] = doc["layout"];
    std::cout << line.dump() << "\n";
  }
  std::cout << json{{"kind", kind}, {"files", items.size()}, {"ok", ok}, {"failed", bad}}.dump()
            << "\n";
  return bad == 0 && !items.empty() ? kOk : kFail;
}

}  // namespace

int dump_effect(const std::filesystem::path& game, const std::vector<std::string>& pos) {
  const std::string& kind = pos[0];
  if (pos.size() < 2) return kUsage;
  if (pos[1] == "scan") return pos.size() == 2 ? scan(game, kind) : kUsage;
  std::optional<int> steps;
  float dt = 1.0f / 60.0f;
  if (pos.size() > 2) {
    if (kind != "ptc" || pos[2] != "sim" || pos.size() < 4 || pos.size() > 5) return kUsage;
    try {
      steps = std::stoi(pos[3]);
      if (pos.size() == 5) dt = std::stof(pos[4]);
    } catch (...) {
      return kUsage;
    }
  }
  Bytes bytes;
  std::string label, error;
  if (!load(game, kind, pos[1], bytes, label, error)) {
    std::cerr << "fc_dump: " << error << "\n";
    return kFail;
  }
  json doc;
  if (!parse(kind, bytes, doc, error)) {
    std::cerr << "fc_dump: " << label << ": " << error << "\n";
    return kFail;
  }
  json out{{"file", label}, {"size", bytes.size()}};
  for (auto it = doc.begin(); it != doc.end(); ++it) out[it.key()] = it.value();
  if (steps) {
    fa::PtcDef d;
    fa::parse_ptc(bytes, d, error);
    const auto slash = label.find_last_of("/\\");
    out["sim"] = simulate(d, slash == std::string::npos ? label : label.substr(slash + 1), *steps, dt);
  }
  // One top-level key per line, values compact (frame and object lists stay one line each).
  std::string text = "{\n";
  bool first = true;
  for (auto it = out.begin(); it != out.end(); ++it) {
    if (!first) text += ",\n";
    first = false;
    text += " " + json(it.key()).dump() + ": ";
    if (it.value().is_array() && !it.value().empty() && it.value().front().is_object()) {
      text += "[\n";
      for (std::size_t i = 0; i < it.value().size(); ++i) {
        text += "  " + it.value()[i].dump() + (i + 1 < it.value().size() ? ",\n" : "\n");
      }
      text += " ]";
    } else {
      text += it.value().dump();
    }
  }
  std::cout << text << "\n}\n";
  return out["bytes_consumed"].get<std::size_t>() == bytes.size() ? kOk : kFail;
}

}  // namespace fc::tools
