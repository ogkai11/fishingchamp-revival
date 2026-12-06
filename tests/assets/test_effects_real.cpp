// A6 acceptance on the REAL install (label "assets": fails, never skips, without the game):
// every PTC / I2E in Effect.IGD and Aquarium.IGD, every AQU and every .ref parses with every
// byte consumed; every PTC runs through the ported particle update (finite values, the
// particle count the file declares); the names the client builds or reads resolve.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "engine/assets/aqu.h"
#include "engine/assets/i2e.h"
#include "engine/assets/i3d.h"
#include "engine/assets/igd.h"
#include "engine/assets/ptc.h"
#include "engine/assets/ref.h"
#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/msvc_rand.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "fl_data/item_manager.h"
#include "fl_sfx/core/particle_system.h"

using namespace fc::assets;
using fc::sfx::EmitterKind;
using fc::sfx::ParticleSystem;
using Bytes = std::vector<std::uint8_t>;

namespace {

std::filesystem::path game_dir() {
  return fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir()).path;
}

const Vfs& vfs() {
  static Vfs v;
  static bool mounted = false;
  if (!mounted) {
    std::string error;
    mounted = v.mount(game_dir(), error);
    INFO("mount: " << error);
    REQUIRE(mounted);
  }
  return v;
}

struct Entry {
  ArchiveId archive;
  std::string name;  // as stored (ASCII in every shipped name)
  Bytes bytes;
};

// Every entry of `ext` in the given archives, read once.
std::vector<Entry> entries(std::initializer_list<ArchiveId> archives, const char* ext) {
  std::vector<Entry> out;
  for (const auto id : archives) {
    for (const auto& e : vfs().archive(id)->entries()) {
      if (!igd_upper(e.name).ends_with(ext)) continue;
      Entry x{id, e.name, {}};
      std::string error;
      REQUIRE(vfs().read(id, e.name, x.bytes, error));
      out.push_back(std::move(x));
    }
  }
  return out;
}

Bytes read_file(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

bool all_finite(const ParticleSystem& ps) {
  for (const auto& p : ps.particles()) {
    for (float v : {p.position.x, p.position.y, p.position.z, p.velocity.x, p.velocity.y,
                    p.velocity.z, p.age, p.life}) {
      if (!std::isfinite(v)) return false;
    }
  }
  return true;
}

// Runs `steps` updates of 1/60 s; checks finiteness and the count rule every step:
// a looping system keeps exactly def.count particles while its duration has not run out
// (forever when duration <= 0); afterwards (or without loop) the count only goes down.
void simulate_and_check(ParticleSystem& ps, int steps, fc::MsvcRand& rnd) {
  const auto& d = ps.def();
  REQUIRE(ps.count() == d.count);
  std::int32_t prev = ps.count();
  for (int s = 0; s < steps; ++s) {
    ps.update(1.0f / 60.0f, rnd);
    INFO("step " << s << " elapsed " << ps.elapsed());
    REQUIRE(all_finite(ps));
    REQUIRE(ps.count() >= 0);
    REQUIRE(ps.count() <= d.count);
    const bool within = d.loop != 0 && ps.elapsed() <= d.duration;
    if (within) {
      REQUIRE(ps.count() == d.count);
    } else {
      REQUIRE(ps.count() <= prev);
    }
    prev = ps.count();
  }
}

}  // namespace

TEST_CASE("assets.effects: archive inventory (61 I2E + 19 PTC, 7 PTC + 12 AQU)", "[assets][a6]") {
  CHECK(entries({ArchiveId::Effect}, ".I2E").size() == 61);
  CHECK(entries({ArchiveId::Effect}, ".PTC").size() == 19);
  CHECK(entries({ArchiveId::Aquarium}, ".PTC").size() == 7);
  CHECK(entries({ArchiveId::Aquarium}, ".AQU").size() == 12);
  CHECK(entries({ArchiveId::Aquarium}, ".I2E").empty());
}

TEST_CASE("assets.effects: every PTC parses with every byte consumed", "[assets][a6]") {
  int legacy = 0;
  for (const auto& e : entries({ArchiveId::Effect, ArchiveId::Aquarium}, ".PTC")) {
    INFO(e.name);
    PtcDef d;
    std::string err;
    REQUIRE(parse_ptc(e.bytes, d, err));
    CHECK(d.bytes_consumed == e.bytes.size());
    CHECK(d.count >= 1);
    CHECK(d.count <= kPtcMaxParticles);
    CHECK(!d.texture.empty());
    const auto up = igd_upper(e.name);
    if (d.layout == PtcLayout::kLegacy) {
      ++legacy;
      CHECK((up == "FIRE.PTC" || up == "TWINKLE.PTC"));  // A-A6-01
    }
  }
  CHECK(legacy == 2);
}

TEST_CASE("assets.effects: the PTC names the client builds exist (FLParticleData, FL_SFX)",
          "[assets][a6]") {
  char name[32];
  std::vector<std::pair<ArchiveId, std::string>> wanted;
  for (int i = 0; i < kFightPtcCount; ++i) {  // "FIGHTPTC%03d.PTC"
    std::snprintf(name, sizeof name, "FIGHTPTC%03d.PTC", i);
    wanted.emplace_back(ArchiveId::Effect, name);
  }
  for (int i = 0; i < kCookerPtcCount; ++i) {  // "COOKER%03d.PTC"
    std::snprintf(name, sizeof name, "COOKER%03d.PTC", i);
    wanted.emplace_back(ArchiveId::Effect, name);
  }
  wanted.emplace_back(ArchiveId::Effect, "MONSTER000.PTC");  // FLMonsterFish
  wanted.emplace_back(ArchiveId::Effect, "SNOW.PTC");
  for (const auto& [id, n] : wanted) {
    INFO(n);
    Bytes b;
    std::string err;
    REQUIRE(vfs().read(id, n, b, err));
    PtcDef d;
    REQUIRE(parse_ptc(b, d, err));
    CHECK(d.layout == PtcLayout::kExe);
    // The texture the loader opens from the same archive (only for 0 and 10..13).
    const bool reads_texture = !n.starts_with("FIGHTPTC") || fight_ptc_reads_texture(std::stoi(n.substr(8, 3)));
    if (reads_texture) CHECK(vfs().find(id, d.texture) != nullptr);
  }
}

TEST_CASE("assets.effects: every PTC runs through the ported update", "[assets][a6]") {
  for (const auto& e : entries({ArchiveId::Effect, ArchiveId::Aquarium}, ".PTC")) {
    INFO(e.name);
    PtcDef d;
    std::string err;
    REQUIRE(parse_ptc(e.bytes, d, err));
    const EmitterKind kind = fc::sfx::emitter_kind_for(e.name.c_str());
    auto run = [&](std::uint32_t seed, std::vector<fc::sfx::Particle>& out_particles) {
      ParticleSystem ps(kind);
      ps.load(d);
      REQUIRE(ps.create());
      REQUIRE(ps.count() == d.count);  // SetCount: the count the file declares
      if (kind == EmitterKind::kExtended) {
        if (igd_upper(e.name).starts_with("MONSTER")) {
          ps.set_kill_height(fc::sfx::kMonsterKillHeight);
        } else {
          fc::sfx::setup_aquarium_emitter(ps, {0, 0, 0}, 1.0f);
        }
      }
      fc::MsvcRand rnd(seed);
      ps.init_all(rnd);
      REQUIRE(all_finite(ps));
      simulate_and_check(ps, 900, rnd);
      out_particles.assign(ps.particles().begin(), ps.particles().end());
      return ps.count();
    };
    std::vector<fc::sfx::Particle> a, b;
    const auto na = run(1, a);
    const auto nb = run(1, b);
    REQUIRE(na == nb);  // deterministic for a seed
    REQUIRE(std::memcmp(a.data(), b.data(), a.size() * sizeof(fc::sfx::Particle)) == 0);
    if (d.loop != 0 && d.duration <= 0.0f) CHECK(na == d.count);
    if (d.duration > 0.0f) CHECK(na == 0);  // MONSTER000: 5 s, then every particle is removed
  }
}

TEST_CASE("assets.effects: every I2E parses; EFFECT.FOB names are reachable", "[assets][a6]") {
  std::set<std::string> names;
  for (const auto& e : entries({ArchiveId::Effect}, ".I2E")) {
    INFO(e.name);
    I2eFile f;
    std::string err;
    REQUIRE(parse_i2e(e.bytes, f, err));
    CHECK(f.bytes_consumed == e.bytes.size());
    CHECK(f.frame_count >= 1);
    CHECK(f.columns >= 1);
    CHECK(f.rows >= 1);
    CHECK(vfs().find(ArchiveId::Effect, f.texture) != nullptr);  // Effect.IGD
    // Frame times are >= 0 (B0021_01 frame 7 is 0 ms: shown for one update). The alpha is
    // used as `alpha << 24 | 0xFFFFFF`, so only its low byte counts: B0021_01
    // frame 6 stores 0x3ECCCCCD (0.4f bits) -> 0xCD.
    for (const auto& fr : f.frames) CHECK(fr.duration_ms >= 0);
    names.insert(igd_upper(e.name));
  }
  fc::data::LoadLog log;
  fc::data::ItemManager items;
  REQUIRE(fc::data::load_item_manager(vfs(), items, log));
  REQUIRE(items.effects.records.size() == 51);
  for (const auto& r : items.effects.records) {
    INFO(r.file);
    CHECK(names.count(igd_upper(r.file)) == 1);
  }
}

TEST_CASE("assets.effects: every AQU parses; its models, textures and PTCs resolve", "[assets][a6]") {
  int rooms_with_particles = 0;
  for (const auto& e : entries({ArchiveId::Aquarium}, ".AQU")) {
    INFO(e.name);
    AquFile a;
    std::string err;
    REQUIRE(parse_aqu(e.bytes, a, err));
    CHECK(a.bytes_consumed == e.bytes.size());
    CHECK(a.views.size() == 6);  // normal mode copies 5, the viewer reads record 5
    CHECK(a.size_x != 0.0f);     // refuses a zero size
    CHECK(a.wall_textures.size() == static_cast<std::size_t>(a.wall_count) + 1);
    CHECK(vfs().find(ArchiveId::Aquarium, a.water_texture) != nullptr);
    CHECK(vfs().find(ArchiveId::Aquarium, a.reflect_texture) != nullptr);
    for (const auto& w : a.wall_textures) CHECK(vfs().find(ArchiveId::Aquarium, w) != nullptr);
    for (const auto& o : a.objects) {
      INFO(o.model);
      CHECK(o.matrix_tag == 1);
      CHECK(vfs().find(ArchiveId::Aquarium, i3d::path_key(o.model)) != nullptr);
    }
    for (const auto& s : a.sprites) CHECK(vfs().find(ArchiveId::Aquarium, s.texture) != nullptr);
    if (!a.particles.empty()) ++rooms_with_particles;
    for (const auto& p : a.particles) {
      INFO(p.ptc);
      Bytes b;
      REQUIRE(vfs().read(ArchiveId::Aquarium, p.ptc, b, err));
      PtcDef d;
      REQUIRE(parse_ptc(b, d, err));
      CHECK(vfs().find(ArchiveId::Aquarium, d.texture) != nullptr);
      // The room's own set-up: position, colour span and kill height from the water.
      ParticleSystem ps(EmitterKind::kExtended);
      ps.load(d);
      fc::sfx::setup_aquarium_emitter(ps, {p.position.x, p.position.y, p.position.z},
                                      a.water_height);
      REQUIRE(ps.particles().size() == static_cast<std::size_t>(d.count));
      fc::MsvcRand rnd(1);
      ps.init_all(rnd);
      simulate_and_check(ps, 900, rnd);
      for (const auto& q : ps.particles()) {
        CHECK(q.position.y <= a.water_height + 0.25f);  // killed at the surface (one step slack)
      }
    }
  }
  CHECK(rooms_with_particles == 4);  // AQ_A02_03/04/05 and AQ_A03_01
}

TEST_CASE("assets.effects: every .ref parses; its points exist on the matching rod model",
          "[assets][a6]") {
  const auto root = game_dir() / L"Models" / L"Item";
  std::vector<std::filesystem::path> files;
  for (const auto& e : std::filesystem::recursive_directory_iterator(root)) {
    if (e.is_regular_file() && _wcsicmp(e.path().extension().c_str(), L".ref") == 0) {
      files.push_back(e.path());
    }
  }
  REQUIRE(files.size() == 52);
  for (const auto& f : files) {
    INFO(fc::text::wide_to_utf8(f.wstring()));
    const Bytes bytes = read_file(f);
    REQUIRE(bytes.size() == kRefFileBytes);
    RefFile r;
    std::string err;
    REQUIRE(parse_ref(bytes, r, err));
    CHECK(r.bytes_consumed == bytes.size());
    // "%s%s.ref" next to the .i3d: the model must have the mesh node, the
    // sub-mesh id and the vertex index each point names.
    auto model_path = f;
    model_path.replace_extension(L".i3d");
    REQUIRE(std::filesystem::is_regular_file(model_path));
    i3d::Model m;
    i3d::ParseOptions opt;
    opt.keep_texture_bytes = false;
    opt.decode_textures = false;
    REQUIRE(i3d::parse_i3d(read_file(model_path), m, err, opt));
    for (const auto& p : r.points) {
      INFO(p.node << " sub " << p.submesh << " v " << p.vertex);
      bool found = false;
      for (const auto& mesh : m.meshes) {
        if (_stricmp(mesh.name.c_str(), p.node.c_str()) != 0) continue;
        for (const auto& g : mesh.groups) {
          if (g.id == p.submesh && p.vertex < g.vertex_count()) found = true;
        }
      }
      CHECK(found);
    }
    for (const auto& c : r.clips) {
      INFO(c.clip);
      CHECK(c.frame_start <= c.frame_end);
      CHECK(c.clip.starts_with("PC"));
    }
  }
}
