// IGD reader and VFS tests on small archives built in a temp folder (layout of docs/formats/igd.md).
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "engine/assets/igd.h"
#include "engine/assets/vfs.h"
#include "test_support.h"

using fc::assets::ArchiveId;
using fc::assets::IgdArchive;
using Bytes = std::vector<std::uint8_t>;

namespace {

void put32(Bytes& b, std::size_t at, std::uint32_t v) {
  for (int i = 0; i < 4; ++i) b[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
}

// Builds an archive like the original packer: header, directory, data in directory order with
// each entry starting on a 4-byte boundary.
std::string make_igd(const std::string& archive_name,
                     const std::vector<std::pair<std::string, std::string>>& files) {
  const std::size_t n = files.size();
  Bytes b(0x8C + n * 0x94, 0);
  put32(b, 0x00, 0xFFAAFFAAu);
  put32(b, 0x04, 0x46CF76E0u);
  put32(b, 0x08, 1);
  put32(b, 0x0C, static_cast<std::uint32_t>(n));
  for (std::size_t i = 0; i < archive_name.size(); ++i) b[0x10 + i] = static_cast<std::uint8_t>(archive_name[i]);
  for (std::size_t i = 0; i < n; ++i) {
    while (b.size() % 4) b.push_back(0);
    const std::size_t e = 0x8C + i * 0x94;
    const auto& [name, data] = files[i];
    for (std::size_t k = 0; k < name.size(); ++k) b[e + k] = static_cast<std::uint8_t>(name[k]);
    put32(b, e + 0x78, 1000 + static_cast<std::uint32_t>(i));
    put32(b, e + 0x7C, static_cast<std::uint32_t>(data.size()));
    put32(b, e + 0x80, static_cast<std::uint32_t>(b.size()));
    b.insert(b.end(), data.begin(), data.end());
  }
  put32(b, 0x88, static_cast<std::uint32_t>(b.size()));
  return std::string(b.begin(), b.end());
}

std::string as_string(const Bytes& b) { return std::string(b.begin(), b.end()); }

}  // namespace

TEST_CASE("unit.igd.upper_is_strupr", "[unit]") {
  REQUIRE(fc::assets::igd_upper("FightingData.txt") == "FIGHTINGDATA.TXT");
  REQUIRE(fc::assets::igd_upper("a_z-09.{}") == "A_Z-09.{}");
  // Byte-wise like _strupr in the C locale: non-ASCII bytes are untouched.
  REQUIRE(fc::assets::igd_upper("\xB3\xAC" "b") == "\xB3\xAC" "B");
}

TEST_CASE("unit.igd.open_list_read", "[unit]") {
  fc::test::TempDir dir;
  const auto file = dir.path / L"T.IGD";
  fc::test::write_file(file, make_igd("T.IGD", {{"ONE.TXT", "abc"}, {"TWO.BIN", "0123456789"}}));
  IgdArchive a;
  std::string error;
  REQUIRE(a.open(file, error));
  REQUIRE(a.header().entry_count == 2);
  REQUIRE(a.header().name == "T.IGD");
  REQUIRE(a.header().version == 1);
  REQUIRE(a.header().total_size == a.file_size());
  REQUIRE(a.entries()[0].offset == 0x8C + 2 * 0x94);
  REQUIRE(a.entries()[1].offset % 4 == 0);  // 3-byte entry -> 1 byte of alignment padding
  REQUIRE(a.entries()[1].timestamp == 1001);

  Bytes data;
  REQUIRE(a.read(a.entries()[1], data, error));
  REQUIRE(as_string(data) == "0123456789");
  // read_at clamps to the entry, like CIGDFile::Read.
  char buf[16] = {};
  REQUIRE(a.read_at(a.entries()[1], 7, buf, sizeof(buf)) == 3);
  REQUIRE(std::string(buf, 3) == "789");
  REQUIRE(a.read_at(a.entries()[1], 10, buf, 1) == 0);
}

TEST_CASE("unit.igd.lookup_rules", "[unit]") {
  fc::test::TempDir dir;
  const auto file = dir.path / L"T.IGD";
  // Duplicate exact names (as in Interface/ItemIcon/Aquarium) plus a mixed-case pair (none ship).
  fc::test::write_file(file, make_igd("T.IGD", {{"DUP.BMP", "first"},
                                                {"ONE.TXT", "one"},
                                                {"DUP.BMP", "second"},
                                                {"Mixed.tga", "mixed"},
                                                {"MIXED.TGA", "upper"}}));
  IgdArchive a;
  std::string error;
  REQUIRE(a.open(file, error));

  // The original rule (CIGDFile::Open): byte-exact, the LAST duplicate wins.
  REQUIRE(a.find_exact("DUP.BMP")->index == 2);
  REQUIRE(a.find_exact("dup.bmp") == nullptr);
  REQUIRE(a.find_exact("Mixed.tga")->index == 3);
  // The game's effective rule: _strupr first, then byte-exact.
  REQUIRE(a.find("dup.bmp")->index == 2);
  REQUIRE(a.find("one.TXT")->index == 1);
  REQUIRE(a.find("mixed.TGA")->index == 4);  // -> "MIXED.TGA", exact hit
  REQUIRE(a.find("missing.txt") == nullptr);
  REQUIRE(a.find("") == nullptr);

  fc::test::TempDir dir2;
  const auto file2 = dir2.path / L"U.IGD";
  fc::test::write_file(file2, make_igd("U.IGD", {{"lower.txt", "x"}}));
  IgdArchive b;
  REQUIRE(b.open(file2, error));
  REQUIRE(b.find_exact("LOWER.TXT") == nullptr);
  REQUIRE(b.find("LOWER.TXT")->index == 0);  // case-insensitive fallback for non-upper names
}

TEST_CASE("unit.igd.rejects_bad_files", "[unit]") {
  fc::test::TempDir dir;
  std::string error;
  IgdArchive a;

  REQUIRE_FALSE(a.open(dir.path / L"missing.IGD", error));

  const std::string good = make_igd("T.IGD", {{"A", "abcd"}});
  auto bad_magic = good;
  bad_magic[0] = 'X';
  fc::test::write_file(dir.path / L"m.IGD", bad_magic);
  REQUIRE_FALSE(a.open(dir.path / L"m.IGD", error));
  REQUIRE(error.find("magic") != std::string::npos);

  fc::test::write_file(dir.path / L"s.IGD", good.substr(0, 0x8C + 0x50));
  REQUIRE_FALSE(a.open(dir.path / L"s.IGD", error));

  fc::test::write_file(dir.path / L"t.IGD", good.substr(0, good.size() - 1));
  REQUIRE_FALSE(a.open(dir.path / L"t.IGD", error));
  REQUIRE(error.find("past the file end") != std::string::npos);

  auto zero = good;
  zero[0x0C] = 0;
  fc::test::write_file(dir.path / L"z.IGD", zero);
  REQUIRE_FALSE(a.open(dir.path / L"z.IGD", error));
  REQUIRE_FALSE(a.is_open());
}

TEST_CASE("unit.vfs.archives_and_loose_files", "[unit]") {
  fc::test::TempDir game;
  for (int i = 0; i < fc::assets::kArchiveCount; ++i) {
    const std::string name(fc::assets::kArchiveNames[static_cast<std::size_t>(i)]);
    fc::test::write_file(game.path / L"Models" / (std::wstring(name.begin(), name.end()) + L".IGD"),
                         make_igd(name + ".IGD", {{"FILE.TXT", name}}));
  }
  fc::test::write_file(game.path / L"Models" / L"Map" / L"Obj.i3d", "loose");
  fc::test::write_file(game.path / L"secret.txt", "top");

  fc::assets::Vfs vfs;
  std::string error;
  REQUIRE(vfs.mount(game.path, error));
  Bytes data;
  REQUIRE(vfs.read(ArchiveId::ItemIcon, "file.txt", data, error));
  REQUIRE(as_string(data) == "ItemIcon");
  REQUIRE(vfs.read("NGR.IGD/File.Txt", data, error));
  REQUIRE(as_string(data) == "NGR");
  REQUIRE(vfs.read("models\\misc.igd\\FILE.TXT", data, error));
  REQUIRE(as_string(data) == "Misc");
  REQUIRE_FALSE(vfs.read("Interface.IGD/NOPE.TXT", data, error));
  REQUIRE(error.find("not found") != std::string::npos);

  // Loose files: either slash, any case (NTFS), never outside the game folder.
  REQUIRE(vfs.read("Models/Map/Obj.i3d", data, error));
  REQUIRE(as_string(data) == "loose");
  REQUIRE(vfs.read("MODELS\\MAP\\OBJ.I3D", data, error));
  REQUIRE(vfs.exists("models/map/obj.I3D"));
  REQUIRE(vfs.exists("Effect.IGD/FILE.TXT"));
  REQUIRE_FALSE(vfs.exists("Effect.IGD/NONE.TXT"));
  REQUIRE(vfs.read("secret.txt", data, error));  // inside the root: fine
  REQUIRE_FALSE(vfs.read("Models/../../x.txt", data, error));
  REQUIRE(error.find("rejected") != std::string::npos);
  REQUIRE_FALSE(vfs.read("C:/Windows/win.ini", data, error));
  REQUIRE_FALSE(vfs.read("/Windows/win.ini", data, error));
  REQUIRE_FALSE(vfs.read("..", data, error));
  // An "x.IGD" folder that is not one of the 6 archives is just a loose path.
  REQUIRE_FALSE(vfs.read("Other.IGD/FILE.TXT", data, error));
}

TEST_CASE("unit.vfs.mount_stops_at_first_missing_archive", "[unit]") {
  fc::test::TempDir game;
  fc::test::write_file(game.path / L"Models" / L"Aquarium.IGD", make_igd("Aquarium.IGD", {{"A", "a"}}));
  fc::assets::Vfs vfs;
  std::string error;
  REQUIRE_FALSE(vfs.mount(game.path, error));
  REQUIRE(error.find("Effect.IGD") != std::string::npos);
  REQUIRE(vfs.archive(ArchiveId::Aquarium) != nullptr);
  REQUIRE(vfs.archive(ArchiveId::Effect) == nullptr);
}

TEST_CASE("unit.vfs.archive_names", "[unit]") {
  using fc::assets::archive_from_name;
  REQUIRE(archive_from_name("NGR") == ArchiveId::NGR);
  REQUIRE(archive_from_name("ngr.igd") == ArchiveId::NGR);
  REQUIRE(archive_from_name("Models\\ItemIcon.IGD") == ArchiveId::ItemIcon);
  REQUIRE_FALSE(archive_from_name("Foo").has_value());
  REQUIRE(fc::assets::archive_name(ArchiveId::Misc) == "Misc");
  // Slot order of the original table (index).
  REQUIRE(static_cast<int>(ArchiveId::ItemIcon) == 3);
}

TEST_CASE("unit.igd_stream.read_seek_getc", "[unit]") {
  fc::assets::IgdStream s(Bytes{'a', 'b', 0xFF, 'd', 'e'});
  char buf[8] = {};
  REQUIRE(s.read(buf, 2) == 2);
  REQUIRE(std::string(buf, 2) == "ab");
  REQUIRE(s.getc() == -1);  // 0xFF sign-extends, like the original
  REQUIRE(s.getc() == 'd');
  REQUIRE(s.read(buf, 8) == 1);  // clamped at the entry end
  REQUIRE(s.getc() == -1);
  REQUIRE(s.eof());

  using S = fc::assets::IgdStream;
  s.seek(-3, S::kSet);
  REQUIRE(s.tell() == 0);
  s.seek(99, S::kSet);
  REQUIRE(s.tell() == 5);
  s.seek(2, S::kSet);
  s.seek(-10, S::kCur);
  REQUIRE(s.tell() == 0);
  s.seek(3, S::kCur);
  REQUIRE(s.tell() == 3);
  s.seek(7, S::kCur);
  REQUIRE(s.tell() == 5);
  s.seek(-2, S::kEnd);
  REQUIRE(s.tell() == 3);
  s.seek(4, S::kEnd);
  REQUIRE(s.tell() == 5);
  s.seek(-9, S::kEnd);
  REQUIRE(s.tell() == 0);
  s.seek(2, 7);  // unknown origin: no move
  REQUIRE(s.tell() == 0);

  s.seek(1, S::kSet);
  s.push();
  s.seek(4, S::kSet);
  s.pop();
  REQUIRE(s.tell() == 1);
  std::uint16_t v = 0;
  REQUIRE(s.read_value(v));
  REQUIRE(v == 0xFF62);
}

TEST_CASE("unit.igd_stream.get_string", "[unit]") {
  const std::string text = "a\tb\r\nsecond\nlast";
  fc::assets::IgdStream s(Bytes(text.begin(), text.end()));
  std::string line;
  REQUIRE(s.get_string(line, 0x400));
  REQUIRE(line == "a\tb\n");  // CRLF folded
  REQUIRE(s.tell() == 5);
  REQUIRE(s.get_string(line, 4));  // fgets: at most n-1 = 3 bytes
  REQUIRE(line == "sec");
  REQUIRE(s.get_string(line, 0x400));
  REQUIRE(line == "ond\n");
  REQUIRE(s.get_string(line, 0x400));
  REQUIRE(line == "last");  // no newline at the entry end
  REQUIRE_FALSE(s.get_string(line, 0x400));
  REQUIRE(line.empty());
}
