// .IGD archive reader (LeCommon.dll CIGDFile, read side).
//
// An IGD file is a flat, uncompressed, unencrypted archive:
//
//   0x00  u32  magic, bytes AA FF AA FF
//   0x04  u32  build timestamp (unix seconds)
//   0x08  u32  version (1 in every shipped archive)
//   0x0C  u32  entry count N
//   0x10  char archive name[0x78], NUL padded ("NGR.IGD")
//   0x88  u32  total archive size in bytes (equals the file size; never checked by the game)
//   0x8C  N x 0x94-byte directory entries:
//           0x00 char name[0x78] NUL padded   0x78 u32 timestamp   0x7C u32 size
//           0x80 u32 absolute data offset     0x84 4 x u32 reserved (always 0)
//   then the file data, in directory order.
//
// Name lookup, settled from the code (details and evidence in docs/formats/igd.md):
//   * CIGDFile itself compares names byte for byte (case-sensitive): std::map<std::string,int>
//     with a memcmp-style less-than (LeCommon), filled by ReadFileListHeader
//     searched by Open / FindFile.
//   * For a repeated name the LAST directory entry wins: the map value (entry index + 1) is
//     overwritten for every entry, in directory order.
//   * The game upper-cases names with _strupr before asking and every
//     stored name is upper case, so lookups behave case-insensitively in practice. find() reproduces
//     that: _strupr the name, match it byte for byte (the original rule), and only if that misses
//     compare against upper-cased stored names (never needed for the shipped archives).
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fc::assets {

inline constexpr std::uint32_t kIgdMagic = 0xFFAAFFAAu;  // bytes AA FF AA FF
inline constexpr std::size_t kIgdHeaderSize = 0x8C;      // ReadSummaryHeader: fread 0x8C
inline constexpr std::size_t kIgdEntrySize = 0x94;       // ReadFileListHeader: fread 0x94
inline constexpr std::size_t kIgdNameSize = 0x78;

struct IgdHeader {
  std::uint32_t magic = 0;
  std::uint32_t timestamp = 0;
  std::uint32_t version = 0;
  std::uint32_t entry_count = 0;
  std::string name;               // raw bytes (cp949/ASCII), e.g. "NGR.IGD"
  std::uint32_t total_size = 0;   // header field 0x88
};

struct IgdEntry {
  std::uint32_t index = 0;        // position in the directory (0-based)
  std::string name;               // raw bytes as stored (cp949/ASCII; all shipped names are ASCII)
  std::uint32_t timestamp = 0;    // +0x78
  std::uint32_t size = 0;         // +0x7C (CIGDFile::Read clamps reads to this)
  std::uint32_t offset = 0;       // +0x80 absolute file offset (CIGDFile::Open seeks here)
  std::array<std::uint32_t, 4> reserved{};  // +0x84
};

// MSVCRT _strupr in the "C" locale: only the bytes 'a'..'z' change (byte-wise, not MBCS-aware).
std::string igd_upper(std::string_view name);

// Parses a header + directory from memory (the first kIgdHeaderSize + N*kIgdEntrySize bytes,
// or the whole file). `file_size` is the real size of the archive, used for bounds checks.
// Returns false with a message when the data is not a valid IGD.
bool parse_igd_directory(std::span<const std::uint8_t> head, std::uint64_t file_size,
                         IgdHeader& header, std::vector<IgdEntry>& entries, std::string& error);

class IgdArchive {
 public:
  IgdArchive();
  ~IgdArchive();
  IgdArchive(IgdArchive&&) noexcept;
  IgdArchive& operator=(IgdArchive&&) noexcept;
  IgdArchive(const IgdArchive&) = delete;
  IgdArchive& operator=(const IgdArchive&) = delete;

  // CIGDFile::IGDOpen: open the file, read the 0x8C header and the directory,
  // keep the file open for later reads. Stricter than the original: also checks the magic, that
  // the directory fits and that every entry lies inside the file.
  bool open(const std::filesystem::path& file, std::string& error);
  void close();
  bool is_open() const;

  const std::filesystem::path& path() const { return path_; }
  std::uint64_t file_size() const { return file_size_; }
  const IgdHeader& header() const { return header_; }
  const std::vector<IgdEntry>& entries() const { return entries_; }

  // CIGDFile::Open / FindFile: byte-exact name, last duplicate wins.
  const IgdEntry* find_exact(std::string_view raw_name) const;
  // The game's effective lookup: find_exact(igd_upper(name)); if that misses, a case-insensitive
  // match against the stored names (last duplicate wins). nullptr when absent.
  const IgdEntry* find(std::string_view raw_name) const;

  // Reads a whole entry. Thread-safe (positional reads on a shared handle).
  bool read(const IgdEntry& entry, std::vector<std::uint8_t>& out, std::string& error) const;
  // Reads `count` bytes starting `offset` bytes into the entry (clamped to the entry like
  // CIGDFile::Read). Returns the number of bytes read, or -1 on an I/O error.
  std::int64_t read_at(const IgdEntry& entry, std::uint64_t offset, void* dst,
                       std::size_t count) const;

 private:
  struct Handle;
  std::unique_ptr<Handle> handle_;
  std::filesystem::path path_;
  std::uint64_t file_size_ = 0;
  IgdHeader header_;
  std::vector<IgdEntry> entries_;
  std::unordered_map<std::string, std::uint32_t> exact_;   // stored name -> last index
  std::unordered_map<std::string, std::uint32_t> folded_;  // igd_upper(stored name) -> last index
};

}  // namespace fc::assets
