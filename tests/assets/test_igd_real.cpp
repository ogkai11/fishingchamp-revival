// A1 acceptance on the REAL install (label "assets": fails, never skips, without the game).
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "engine/assets/igd.h"
#include "engine/assets/image.h"
#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"

using fc::assets::ArchiveId;
using Bytes = std::vector<std::uint8_t>;

namespace {

std::filesystem::path game_dir() {
  return fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir()).path;
}

// One mounted VFS for the whole test run (the archives stay open, read-only).
const fc::assets::Vfs& vfs() {
  static fc::assets::Vfs v;
  static bool mounted = false;
  static std::string error;
  if (!mounted) {
    mounted = v.mount(game_dir(), error);
    INFO("mount " << fc::text::wide_to_utf8(game_dir().wstring()) << ": " << error);
    REQUIRE(mounted);
  }
  return v;
}

const fc::assets::IgdArchive& archive(ArchiveId id) {
  const auto* a = vfs().archive(id);
  REQUIRE(a != nullptr);
  return *a;
}

bool is_image(const std::string& name) {
  const std::string up = fc::assets::igd_upper(name);
  return up.ends_with(".TGA") || up.ends_with(".BMP");
}

}  // namespace

TEST_CASE("assets.igd.entry_counts", "[assets]") {
  const std::map<ArchiveId, std::uint32_t> expected = {
      {ArchiveId::NGR, 31},        {ArchiveId::Effect, 201},   {ArchiveId::Misc, 174},
      {ArchiveId::Interface, 80},  {ArchiveId::ItemIcon, 1713}, {ArchiveId::Aquarium, 123}};
  for (const auto& [id, count] : expected) {
    INFO(fc::assets::archive_name(id));
    const auto& a = archive(id);
    REQUIRE(a.header().entry_count == count);
    REQUIRE(a.entries().size() == count);
    REQUIRE(a.header().version == 1);
    REQUIRE(a.header().name == std::string(fc::assets::archive_name(id)) + ".IGD");
    // Every shipped archive: the header size field equals the file size.
    REQUIRE(a.header().total_size == a.file_size());
  }
}

TEST_CASE("assets.igd.ngr_header_and_first_entry", "[assets]") {
  const auto& ngr = archive(ArchiveId::NGR);
  REQUIRE(ngr.file_size() == 1670132u);
  REQUIRE(ngr.header().total_size == ngr.file_size());
  const auto& e0 = ngr.entries().at(0);
  REQUIRE(e0.name == "AQUASHOP.FOB");
  REQUIRE(e0.offset == 4728u);  // = 0x8C + 31 * 0x94: data starts right after the directory
  REQUIRE(e0.size == 1876u);
}

TEST_CASE("assets.igd.all_images_decode", "[assets]") {
  // Interface 79, ItemIcon 1713, Misc 170, Effect 120 image entries (+ Aquarium 6).
  const std::map<ArchiveId, int> expected = {{ArchiveId::Interface, 79},
                                             {ArchiveId::ItemIcon, 1713},
                                             {ArchiveId::Misc, 170},
                                             {ArchiveId::Effect, 120},
                                             {ArchiveId::Aquarium, 6}};
  for (const auto& [id, count] : expected) {
    const auto& a = archive(id);
    int decoded = 0;
    std::vector<std::string> failures;
    Bytes data;
    for (const auto& e : a.entries()) {
      if (!is_image(e.name)) continue;
      std::string error;
      fc::assets::Image img;
      if (a.read(e, data, error) && fc::assets::decode_image(data, img, error, e.name)) {
        ++decoded;
      } else {
        failures.push_back(error);
      }
    }
    INFO(fc::assets::archive_name(id) << " failures: " << failures.size()
                                      << (failures.empty() ? "" : " first: " + failures.front()));
    REQUIRE(failures.empty());
    REQUIRE(decoded == count);
  }
}

TEST_CASE("assets.igd.fightingdata_any_case", "[assets]") {
  // Loaded with the literal "FIGHTINGDATA.TXT"; 232 bytes.
  for (const char* name : {"FIGHTINGDATA.TXT", "fightingdata.txt", "FightingData.txt",
                           "fIgHtInGdAtA.tXt"}) {
    INFO(name);
    Bytes data;
    std::string error;
    REQUIRE(vfs().read(ArchiveId::Interface, name, data, error));
    REQUIRE(data.size() == 232u);
    REQUIRE(std::string(data.begin(), data.begin() + 12) == "Reply_Kebord");
    REQUIRE(vfs().read(std::string("Interface.IGD/") + name, data, error));
    REQUIRE(data.size() == 232u);
  }
  // The raw CIGDFile rule is byte-exact: only the game's _strupr makes this work.
  REQUIRE(archive(ArchiveId::Interface).find_exact("FightingData.txt") == nullptr);
  REQUIRE(archive(ArchiveId::Interface).find_exact("FIGHTINGDATA.TXT") != nullptr);
}

TEST_CASE("assets.igd.duplicate_names_last_wins", "[assets]") {
  // Aquarium has two different AQ_A01E_BASE_01.I3D entries (44 and 45): the last one wins.
  const auto& aq = archive(ArchiveId::Aquarium);
  const auto* hit = aq.find("aq_a01e_base_01.i3d");
  REQUIRE(hit != nullptr);
  REQUIRE(hit->index == 45u);
  Bytes first, last, via_vfs;
  std::string error;
  REQUIRE(aq.read(aq.entries().at(44), first, error));
  REQUIRE(aq.read(aq.entries().at(45), last, error));
  REQUIRE(first != last);
  REQUIRE(vfs().read("Aquarium.IGD/AQ_A01E_BASE_01.I3D", via_vfs, error));
  REQUIRE(via_vfs == last);
  // Interface MMAP01..10.BMP and ItemIcon's 5 duplicate pairs are byte-identical copies.
  REQUIRE(archive(ArchiveId::Interface).find("MMAP01.BMP")->index == 30u);
  REQUIRE(archive(ArchiveId::ItemIcon).find("C02_H204.TGA")->index == 301u);
}

TEST_CASE("assets.vfs.loose_terrain_texture", "[assets]") {
  Bytes data;
  std::string error;
  REQUIRE(vfs().read("models/map/tbase/b0101.TGA", data, error));
  fc::assets::Image img;
  REQUIRE(fc::assets::decode_image(data, img, error));
  REQUIRE(img.width == 256);
  REQUIRE(img.height == 128);
  REQUIRE(img.source_bpp == 32);
}

TEST_CASE("assets.igd.fightingdata_get_string", "[assets]") {
  // reads FIGHTINGDATA.TXT with two GetString(buf, 0x400) calls: header, values.
  fc::assets::IgdStream s;
  std::string error;
  REQUIRE(vfs().open(ArchiveId::Interface, "FIGHTINGDATA.TXT", s, error));
  std::string header, values;
  REQUIRE(s.get_string(header, 0x400));
  REQUIRE(s.get_string(values, 0x400));
  REQUIRE(header.starts_with("Reply_Kebord\tReply_Mouse\t"));
  REQUIRE(header.ends_with("Right_X\n"));
  REQUIRE(values == "43.96\t0.0004\t0.004\t1.9\t1\t200\t50\t70\t90\t50\t30\t120\t-1\t-3\t0.04\t0.003\t1\n");
  REQUIRE(s.eof());
}
