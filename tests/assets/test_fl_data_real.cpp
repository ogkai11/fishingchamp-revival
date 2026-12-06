// A2 acceptance on the REAL install (label "assets": fails, never skips, without the game).
// Small facts only (counts, a handful of values); no game content is copied into the repo.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <format>
#include <set>
#include <string>

#include "engine/assets/igd.h"
#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "fl_data/item_manager.h"

using Catch::Approx;
using fc::assets::ArchiveId;

namespace {

const fc::assets::Vfs& vfs() {
  static fc::assets::Vfs v;
  static bool mounted = false;
  if (!mounted) {
    std::string error;
    const auto dir = fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir()).path;
    mounted = v.mount(dir, error);
    INFO("mount " << fc::text::wide_to_utf8(dir.wstring()) << ": " << error);
    REQUIRE(mounted);
  }
  return v;
}

const fc::data::ItemManager& items() {
  static fc::data::ItemManager m;
  static bool loaded = false;
  if (!loaded) {
    fc::data::LoadLog log;
    const bool ok = fc::data::load_item_manager(vfs(), m, log);
    for (const auto& e : log.errors) UNSCOPED_INFO(e);
    REQUIRE(ok);
    // The original Log.txt order (VirtualStore Log.txt): ITEM prints nothing on success.
    REQUIRE(log.lines == std::vector<std::string>{"CHARACTER DATA READ OK!!", "FISH DATA READ OK!!",
                                                  "EFFECT DATA READ OK!!", "CORK DATA READ OK!!"});
    loaded = true;
  }
  return m;
}

}  // namespace

TEST_CASE("assets.fob.character", "[assets]") {
  const auto& t = items().characters;
  REQUIRE(t.declared_count == 6);
  REQUIRE(t.characters.size() == 6);
  REQUIRE(t.declared_part_count == 2);
  REQUIRE(t.parts.size() == 2);
  for (std::size_t i = 0; i < t.characters.size(); ++i) {
    const auto& c = t.characters[i];
    INFO("character " << i);
    REQUIRE(c.id == i + 1);
    const std::string code = std::format("C{:02}", i + 1);
    REQUIRE(c.code == code);
    REQUIRE(c.body == code + "_0001.i3d");
    REQUIRE(c.icon == code + "_image.bmp");
    // Characters 1..4 (the playable slots, R03 §6.8) have their part meshes under
    // Models\Character\<code>\; C05/C06 have no folder in the install.
    for (const std::string* m : {&c.body, &c.head, &c.top, &c.bottom, &c.gloves, &c.shoes}) {
      INFO(*m);
      REQUIRE(vfs().exists_loose("Models/Character/" + code + "/" + *m) == (c.id <= 4));
    }
  }
  REQUIRE(t.characters[0].head == "C01_h000.i3d");
  REQUIRE(t.characters[0].top == "C01_C000.i3d");
  REQUIRE(t.find(3) == &t.characters[2]);
  REQUIRE(t.find(7) == nullptr);
  REQUIRE(t.parts[0].value() == 90.0f);
  REQUIRE(t.parts[0].image == "ppp.bmp");
  REQUIRE(t.parts[1].value() == 80.0f);
  REQUIRE(t.parts[1].image == "mmm.bmp");
}

TEST_CASE("assets.fob.item", "[assets]") {
  const auto& t = items().items;
  REQUIRE(t.magic == 0x20040617u);
  REQUIRE(t.declared_count == 1309);
  REQUIRE(t.records.size() == 1309);
  // 8 + 1309 * 764 = 1,000,084 bytes: the whole entry is consumed.
  const auto* e = vfs().find(ArchiveId::NGR, "ITEM.FOB");
  REQUIRE(e != nullptr);
  REQUIRE(e->size == 8u + 1309u * 0x2FCu);
  REQUIRE(e->size == 1000084u);

  std::set<std::uint32_t> keys, codes;
  for (const auto& r : t.records) {
    keys.insert(r.key_value());
    codes.insert(r.code);
    REQUIRE(r.code == r.key_value());  // disk is the key bytes as an integer
    REQUIRE(!r.name.empty());
  }
  REQUIRE(keys.size() == 1309);  // the 3 key bytes are unique (R01 §2.4)
  const auto& first = t.records[0];
  REQUIRE(t.find_by_code(first.code) == 0);
  REQUIRE(t.find_by_code(0xFFFFFFFFu) == -1);
  REQUIRE(t.find_by_key(first.key[0], first.key[1], first.key[2]) == &first);
  // Category 10 (bait, R01 §2.4) has 38 rows; most stack to 100 (w60), a few rare ones do not.
  int bait = 0, bait100 = 0;
  for (const auto& r : t.records) {
    if (r.key[0] == 10) {
      ++bait;
      if (r.stack_size() == 100) ++bait100;
    }
  }
  REQUIRE(bait == 38);
  REQUIRE(bait100 == 31);
}

TEST_CASE("assets.fob.item_icons_resolve", "[assets]") {
  // Every ITEM icon name "L*.tga" resolves in ItemIcon.IGD; missing ones are listed and allowed
  // only below 1% (PLAN §3 A2). Other values are placeholders: "B" (aquarium items and feed)
  // and "no.tga" (a movie ticket).
  const auto& t = items().items;
  std::vector<std::string> missing;
  int named = 0;
  for (const auto& r : t.records) {
    const std::string up = fc::assets::igd_upper(r.icon);
    if (!up.starts_with("L") || !up.ends_with(".TGA")) continue;
    ++named;
    if (vfs().find(ArchiveId::ItemIcon, r.icon) == nullptr) missing.push_back(r.icon);
  }
  for (const auto& m : missing) UNSCOPED_INFO("missing icon: " << m);
  INFO(missing.size() << " of " << named << " icons missing");
  REQUIRE(named > 1200);
  REQUIRE(missing.size() * 100 < static_cast<std::size_t>(named));
}

TEST_CASE("assets.fob.fish", "[assets]") {
  const auto& t = items().fish;
  REQUIRE(t.declared_count == 95);
  REQUIRE(t.records.size() == 95);
  for (std::size_t i = 0; i < t.records.size(); ++i) REQUIRE(t.records[i].id == i);
  const auto& f0 = t.records[0];
  REQUIRE(f0.name == "Snakehead");
  REQUIRE(f0.fl5106() == 210.0f);
  REQUIRE(f0.length_scale() == 210.0f);
  REQUIRE(f0.fl5105() == 1.0f);
  REQUIRE(f0.fl5107() == 4.0f);
  REQUIRE(f0.model_code == "F000100");
  REQUIRE(f0.mesh == "F000100_H.i3d");
  const auto* boss = t.find(94);
  REQUIRE(boss != nullptr);
  REQUIRE(boss->name == "8thFishGod");
  REQUIRE(boss->category() == 1);
  REQUIRE(boss->enabled == 0);
  REQUIRE(boss->fl5107() == 5000.0f);
  REQUIRE(t.enabled_count == 85);  // (catalog numbers 1..85)
  // Every fish mesh exists under Models\Fishes except one: id 39 "Santa Carp" names
  // F005900_H.i3d, which the install does not ship (an event fish).
  for (const auto& f : t.records) {
    INFO(f.id << " " << f.mesh);
    REQUIRE(vfs().exists_loose("Models/Fishes/" + f.mesh) == (f.id != 39));
  }
}

TEST_CASE("assets.fob.effect_and_cork", "[assets]") {
  const auto& e = items().effects;
  REQUIRE(e.records.size() == 51);
  for (const auto& r : e.records) {
    INFO(r.file);
    REQUIRE(vfs().find(ArchiveId::Effect, r.file) != nullptr);
  }
  const auto& c = items().cork;
  REQUIRE(c.records.size() == 94);
  REQUIRE(c.pairs.size() == 14);
  REQUIRE(c.singles.size() == 29);
  REQUIRE(c.records[0][0] == 7);
  REQUIRE(c.pairs[3] == std::array<std::uint32_t, 2>{2, 8});
}
