// Virtual file system over the original install: the 6 IGD archives plus loose files.
//
// The original never searches across archives: every loader names the archive it wants
// FLApp keeps 6 CIGDFile objects, stride 0x2E4, picked by index through
// loose files are opened with plain fopen relative to the game folder.
// The VFS keeps that shape:
//   * read(ArchiveId, name)        -> one entry of one archive (IgdArchive::find rules)
//   * read_loose("Models/Map/...")  -> a file under the game folder
//   * read("<Archive>.IGD/<name>")  -> virtual path form of the first, anything else is loose
//
// Names and paths are UTF-8 (convert at the asset edge, engine/core/text.h); archive names are
// matched in cp949 like the original, loose paths go through the case-insensitive Windows file
// system. The VFS only ever reads: the install folder is read-only.
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "engine/assets/igd.h"
#include "engine/assets/igd_stream.h"

namespace fc::assets {

// Archive slots in the original order: name table (6 pointers), opened in this
// order by FLApp as "Models\%s.IGD" (format string); slot index =
// argument (e.g. ItemIcon = 3).
enum class ArchiveId : int { Aquarium = 0, Effect = 1, Interface = 2, ItemIcon = 3, NGR = 4, Misc = 5 };
inline constexpr int kArchiveCount = 6;
inline constexpr std::array<std::string_view, kArchiveCount> kArchiveNames = {
    "Aquarium", "Effect", "Interface", "ItemIcon", "NGR", "Misc"};

std::string_view archive_name(ArchiveId id);
// "NGR", "ngr", "NGR.IGD", "Models/NGR.IGD" -> ArchiveId::NGR (case-insensitive).
std::optional<ArchiveId> archive_from_name(std::string_view name);

class Vfs {
 public:
  // Opens Models\<name>.IGD for all 6 archives under `game_dir`. Like it stops at
  // the first archive that fails and reports it. Loose reads work even when this fails.
  bool mount(const std::filesystem::path& game_dir, std::string& error);
  // Only sets the game folder (loose files); archives can then be added one by one.
  void set_root(const std::filesystem::path& game_dir) { root_ = game_dir; }
  bool mount_archive(ArchiveId id, const std::filesystem::path& file, std::string& error);

  const std::filesystem::path& root() const { return root_; }
  const IgdArchive* archive(ArchiveId id) const;

  // One archive entry by name (UTF-8). nullptr when the archive is not mounted or has no such name.
  const IgdEntry* find(ArchiveId id, std::string_view name) const;
  bool read(ArchiveId id, std::string_view name, std::vector<std::uint8_t>& out,
            std::string& error) const;

  // CIGDFile::Open, as a stream: the entry's bytes with a cursor at 0 for
  // 1:1 ports of loaders that use CIGDFile::Read/GetC/Seek/GetString.
  bool open(ArchiveId id, std::string_view name, IgdStream& out, std::string& error) const;

  // A file below the game folder. '/' and '\' both work; absolute paths, drive letters and ".."
  // are rejected so nothing outside the install can be reached.
  bool read_loose(std::string_view relative, std::vector<std::uint8_t>& out,
                  std::string& error) const;
  bool exists_loose(std::string_view relative) const;
  // The full path a loose relative path maps to (empty when the path is rejected).
  std::filesystem::path loose_path(std::string_view relative) const;

  // Virtual path: "Interface.IGD/FIGHTINGDATA.TXT" or "Models/Interface.IGD/FIGHTINGDATA.TXT"
  // reads from an archive; any other path is a loose file.
  bool read(std::string_view vpath, std::vector<std::uint8_t>& out, std::string& error) const;
  bool exists(std::string_view vpath) const;

 private:
  struct Split {
    std::optional<ArchiveId> archive;
    std::string name;  // the entry name (archive) or the relative path (loose)
  };
  static Split split_vpath(std::string_view vpath);

  std::filesystem::path root_;
  std::array<IgdArchive, kArchiveCount> archives_;
};

}  // namespace fc::assets
