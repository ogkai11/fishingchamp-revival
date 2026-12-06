// A3 acceptance on the REAL install (label "assets": fails, never skips, without the game).
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "engine/assets/i3d.h"
#include "engine/assets/i3d_anim.h"
#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"

using namespace fc::assets;
using namespace fc::assets::i3d;
using Bytes = std::vector<std::uint8_t>;

namespace {

std::filesystem::path game_dir() {
  return fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir()).path;
}
std::filesystem::path models_dir() { return game_dir() / L"Models"; }

Bytes read_file(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  return Bytes(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

struct Loaded {
  std::string rel;  // relative to Models, '/' separated
  Model model;
};

// Every .i3d under Models, parsed once for the whole run.
const std::vector<Loaded>& all_models() {
  static std::vector<Loaded> models;
  static bool done = false;
  if (!done) {
    done = true;
    const auto root = models_dir();
    REQUIRE(std::filesystem::is_directory(root));
    std::vector<std::filesystem::path> files;
    for (const auto& e : std::filesystem::recursive_directory_iterator(root)) {
      if (e.is_regular_file() && _wcsicmp(e.path().extension().c_str(), L".i3d") == 0) {
        files.push_back(e.path());
      }
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files) {
      Loaded l;
      l.rel = fc::text::wide_to_utf8(f.lexically_relative(root).generic_wstring());
      std::string error;
      INFO(l.rel);
      REQUIRE(parse_i3d(read_file(f), l.model, error));
      models.push_back(std::move(l));
    }
  }
  return models;
}

const Model& model(const std::string& rel) {
  for (const auto& l : all_models()) {
    if (l.rel == rel) return l.model;
  }
  FAIL("model not found: " << rel);
  static Model none;
  return none;
}

bool near_identity(const Mat4& m, float eps) {
  const Mat4 id = Mat4::identity();
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) {
      if (std::fabs(m.m[i][j] - id.m[i][j]) > eps) return false;
    }
  }
  return true;
}

}  // namespace

TEST_CASE("assets.i3d.all_files_parse_with_folder_totals", "[assets]") {
  const auto& models = all_models();
  REQUIRE(models.size() == 1276);
  struct T {
    int files = 0;
    std::uint64_t verts = 0, tris = 0;
  };
  std::map<std::string, T> by;
  std::uint64_t verts = 0, tris = 0, clips = 0;
  for (const auto& l : models) {
    std::string top = l.rel.substr(0, l.rel.find('/'));
    if (top == "Map") top = "Map/" + l.rel.substr(4, l.rel.find('/', 4) - 4);
    T& t = by[top];
    ++t.files;
    t.verts += l.model.vertex_count();
    t.tris += l.model.triangle_count();
    verts += l.model.vertex_count();
    tris += l.model.triangle_count();
    clips += l.model.clips.size();
    INFO(l.rel);
    CHECK(l.model.notes.empty());
  }
  CHECK(by["Fishes"].files == 181);
  CHECK(by["Fishes"].verts == 88112);
  CHECK(by["Fishes"].tris == 142146);
  CHECK(by["Character"].files == 591);
  CHECK(by["Character"].verts == 195615);
  CHECK(by["Character"].tris == 268727);
  CHECK(by["Item"].files == 228);
  CHECK(by["Map/MapObj"].files == 276);
  CHECK(verts == 385066);
  CHECK(tris == 521279);
  CHECK(clips == 757);
}

TEST_CASE("assets.i3d.indices_weights_textures", "[assets]") {
  std::uint64_t textures = 0, groups = 0, skinned_vertices = 0;
  for (const auto& l : all_models()) {
    INFO(l.rel);
    for (const auto& t : l.model.textures) {
      ++textures;
      INFO(t.key);
      CHECK(t.decoded);
    }
    for (const auto& mn : l.model.meshes) {
      for (const auto& g : mn.groups) {
        ++groups;
        const std::uint32_t n = g.vertex_count();
        bool idx_ok = std::all_of(g.indices.begin(), g.indices.end(),
                                  [n](std::uint32_t i) { return i < n; });
        CHECK(idx_ok);
        CHECK(g.normals.size() == g.positions.size());
        CHECK(g.uvs.size() == static_cast<std::size_t>(n) * 2);
        CHECK(g.skin.size() == (mn.skinned ? n : 0u));
        bool weights_ok = true;
        for (const auto& w : g.skin) {
          const double sum = static_cast<double>(w.weight[0]) + w.weight[1] + w.weight[2] + w.weight[3];
          if (std::fabs(sum - 1.0) > 1e-4) weights_ok = false;
          // No zero weight before a non-zero one, so the original's stop-at-first-zero blend
          // equals a plain 4-weight blend on shipped data (GPU-skinning safe).
          bool seen_zero = false;
          for (float x : w.weight) {
            if (x == 0.0f) seen_zero = true;
            else if (seen_zero) weights_ok = false;
          }
        }
        skinned_vertices += g.skin.size();
        CHECK(weights_ok);
        // Every material texture name resolves to an embedded texture (exact key match).
        if (g.has_material && !g.material.texture0.empty()) CHECK(g.material.texture0_index >= 0);
        if (g.has_material && !g.material.texture1.empty()) CHECK(g.material.texture1_index >= 0);
      }
    }
  }
  CHECK(textures == 1439);
  CHECK(groups == 1595 + 165);
  CHECK(skinned_vertices > 0);
}

TEST_CASE("assets.i3d.material_census", "[assets]") {
  // Facts the docs rely on (docs/formats/i3d.md §3).
  int two_sided = 0, alpha = 0, multi_group_nodes = 0;
  for (const auto& l : all_models()) {
    for (const auto& mn : l.model.meshes) {
      if (mn.groups.size() > 1) ++multi_group_nodes;
      for (const auto& g : mn.groups) {
        REQUIRE(g.has_material);
        CHECK(g.material.uv_scale[0] == 1.0f);
        CHECK(g.material.uv_scale[1] == 1.0f);
        if (g.material.two_sided()) ++two_sided;
        if (g.material.alpha_blend()) ++alpha;
      }
    }
  }
  CHECK(two_sided == 165);
  CHECK(alpha == 392);
  CHECK(multi_group_nodes == 154 + 20 + 5 + 1 + 1);
}

TEST_CASE("assets.i3d.fish_F000100", "[assets]") {
  const Model& m = model("Fishes/F000100_H.i3d");
  CHECK(m.nodes.size() == 18);
  REQUIRE(m.meshes.size() == 3);
  // The body (skinned node 0) is the 373-vertex / 674-triangle mesh of the plan; two static
  // eye meshes (nodes 16, 17) add 20 + 20.
  CHECK(m.meshes[0].skinned);
  CHECK(m.meshes[0].node_id == 0);
  REQUIRE(m.meshes[0].groups.size() == 1);
  CHECK(m.meshes[0].groups[0].vertex_count() == 373);
  CHECK(m.meshes[0].groups[0].triangle_count() == 674);
  CHECK(m.vertex_count() == 413);
  CHECK(m.triangle_count() == 714);
  REQUIRE(m.clips.size() == 3);
  CHECK(m.clips[0].name == "001");
  CHECK(m.clips[0].start_frame == 10.0f);
  CHECK(m.clips[0].end_frame == 50.0f);
  for (const auto& t : m.clips[0].tracks) CHECK(t.pos.size() == 41);

  // Keys are model space and equal the bind pose at the start frame: palette = identity.
  std::vector<Mat4> anim, palette;
  sample_clip(m, m.clips[0], m.clips[0].start_frame, anim);
  skin_palette(m, anim, palette);
  for (std::size_t i = 0; i < palette.size(); ++i) {
    INFO("node " << i);
    CHECK(near_identity(palette[i], 1e-3f));
  }
  // Mid-clip the body really moves, and stays finite.
  sample_clip(m, m.clips[0], 30.0f, anim);
  skin_palette(m, anim, palette);
  std::vector<float> skinned;
  skin_positions(m.meshes[0].groups[0], palette, skinned);
  double moved = 0;
  for (std::size_t i = 0; i < skinned.size(); ++i) {
    REQUIRE(std::isfinite(skinned[i]));
    moved = std::max(moved, static_cast<double>(std::fabs(skinned[i] - m.meshes[0].groups[0].positions[i])));
  }
  CHECK(moved > 1e-3);
}

TEST_CASE("assets.i3d.character_C01_0001", "[assets]") {
  const Model& m = model("Character/C01/C01_0001.i3d");
  CHECK(m.clips.size() == 57);
  CHECK(m.find_clip("FA001") >= 0);
  CHECK(m.find_clip("fb000") == 0);
}

TEST_CASE("assets.i3d.bind_pose_palette_is_identity_everywhere", "[assets]") {
  // inverse(bind) * bind must be identity for every node of every file (affine, invertible).
  for (const auto& l : all_models()) {
    std::vector<Mat4> palette;
    bind_palette(l.model, palette);
    for (std::size_t i = 0; i < palette.size(); ++i) {
      INFO(l.rel << " node " << i);
      CHECK(near_identity(palette[i], 2e-3f));
    }
  }
}

TEST_CASE("assets.i3d.archive_models_parse", "[assets]") {
  // The original loader reads through CIGDFile: Aquarium.IGD holds 95 models.
  Vfs vfs;
  std::string error;
  REQUIRE(vfs.mount(game_dir(), error));
  const IgdArchive* a = vfs.archive(ArchiveId::Aquarium);
  REQUIRE(a != nullptr);
  int count = 0;
  for (const IgdEntry& e : a->entries()) {
    if (!igd_upper(e.name).ends_with(".I3D")) continue;
    ++count;
    Bytes data;
    REQUIRE(a->read(e, data, error));
    Model m;
    INFO(e.name);
    CHECK(parse_i3d(data, m, error));
    CHECK(m.notes.empty());
  }
  CHECK(count == 95);
}
