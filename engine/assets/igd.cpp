#include "engine/assets/igd.h"

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <format>

namespace fc::assets {
namespace {

std::uint32_t le32(const std::uint8_t* p) {
  return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
         (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

// A fixed char[n] field: the bytes up to the first NUL (all n bytes when there is none).
std::string fixed_string(const std::uint8_t* p, std::size_t n) {
  const auto* c = reinterpret_cast<const char*>(p);
  return std::string(c, strnlen(c, n));
}

}  // namespace

std::string igd_upper(std::string_view name) {
  std::string out(name);
  for (char& c : out) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  }
  return out;
}

bool parse_igd_directory(std::span<const std::uint8_t> head, std::uint64_t file_size,
                         IgdHeader& header, std::vector<IgdEntry>& entries, std::string& error) {
  entries.clear();
  if (head.size() < kIgdHeaderSize || file_size < kIgdHeaderSize) {
    error = std::format("file too small for an IGD header ({} bytes)", file_size);
    return false;
  }
  const std::uint8_t* h = head.data();
  header.magic = le32(h + 0x00);
  header.timestamp = le32(h + 0x04);
  header.version = le32(h + 0x08);
  header.entry_count = le32(h + 0x0C);
  header.name = fixed_string(h + 0x10, kIgdNameSize);
  header.total_size = le32(h + 0x88);
  if (header.magic != kIgdMagic) {
    error = std::format("bad IGD magic 0x{:08X} (expected bytes AA FF AA FF)", header.magic);
    return false;
  }
  // ReadFileListHeader fails when the count is < 1 (signed), so IGDOpen fails too.
  if (header.entry_count == 0 || header.entry_count > 0x7FFFFFFFu) {
    error = std::format("bad IGD entry count {}", header.entry_count);
    return false;
  }
  const std::uint64_t dir_end =
      kIgdHeaderSize + static_cast<std::uint64_t>(header.entry_count) * kIgdEntrySize;
  if (dir_end > file_size) {
    error = std::format("directory of {} entries ends at {} past the file end {}",
                        header.entry_count, dir_end, file_size);
    return false;
  }
  if (head.size() < dir_end) {
    error = std::format("directory needs {} bytes, only {} given", dir_end, head.size());
    return false;
  }
  entries.reserve(header.entry_count);
  for (std::uint32_t i = 0; i < header.entry_count; ++i) {
    const std::uint8_t* e = h + kIgdHeaderSize + static_cast<std::size_t>(i) * kIgdEntrySize;
    IgdEntry entry;
    entry.index = i;
    entry.name = fixed_string(e, kIgdNameSize);
    entry.timestamp = le32(e + 0x78);
    entry.size = le32(e + 0x7C);
    entry.offset = le32(e + 0x80);
    for (int k = 0; k < 4; ++k) entry.reserved[k] = le32(e + 0x84 + 4 * k);
    if (static_cast<std::uint64_t>(entry.offset) + entry.size > file_size) {
      error = std::format("entry {} '{}' (offset {}, size {}) runs past the file end {}", i,
                          entry.name, entry.offset, entry.size, file_size);
      entries.clear();
      return false;
    }
    entries.push_back(std::move(entry));
  }
  return true;
}

struct IgdArchive::Handle {
  HANDLE file = INVALID_HANDLE_VALUE;
  ~Handle() {
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
  }
};

IgdArchive::IgdArchive() = default;
IgdArchive::~IgdArchive() = default;
IgdArchive::IgdArchive(IgdArchive&&) noexcept = default;
IgdArchive& IgdArchive::operator=(IgdArchive&&) noexcept = default;

bool IgdArchive::is_open() const { return handle_ != nullptr; }

void IgdArchive::close() {
  handle_.reset();
  path_.clear();
  file_size_ = 0;
  header_ = {};
  entries_.clear();
  exact_.clear();
  folded_.clear();
}

bool IgdArchive::open(const std::filesystem::path& file, std::string& error) {
  close();
  auto handle = std::make_unique<Handle>();
  // Read-only, shared: the install folder is never written.
  handle->file = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                             FILE_ATTRIBUTE_NORMAL | FILE_FLAG_RANDOM_ACCESS, nullptr);
  if (handle->file == INVALID_HANDLE_VALUE) {
    error = std::format("cannot open archive (Win32 error {})", GetLastError());
    return false;
  }
  LARGE_INTEGER size{};
  if (!GetFileSizeEx(handle->file, &size)) {
    error = std::format("cannot get archive size (Win32 error {})", GetLastError());
    return false;
  }
  const auto file_size = static_cast<std::uint64_t>(size.QuadPart);
  if (file_size > 0xFFFFFFFFull) {
    error = "archive larger than 4 GiB (offsets are 32-bit)";
    return false;
  }

  // Header first, then the whole directory in one read.
  std::vector<std::uint8_t> head(kIgdHeaderSize);
  auto read_exact = [&](std::uint64_t offset, std::uint8_t* dst, std::size_t n) {
    OVERLAPPED ov{};
    ov.Offset = static_cast<DWORD>(offset);
    ov.OffsetHigh = static_cast<DWORD>(offset >> 32);
    DWORD got = 0;
    return ReadFile(handle->file, dst, static_cast<DWORD>(n), &got, &ov) && got == n;
  };
  if (file_size < kIgdHeaderSize || !read_exact(0, head.data(), head.size())) {
    error = std::format("file too small for an IGD header ({} bytes)", file_size);
    return false;
  }
  const std::uint32_t count = le32(head.data() + 0x0C);
  const std::uint64_t dir_end = kIgdHeaderSize + static_cast<std::uint64_t>(count) * kIgdEntrySize;
  if (count != 0 && count <= 0x7FFFFFFFu && dir_end <= file_size) {
    head.resize(static_cast<std::size_t>(dir_end));
    if (!read_exact(kIgdHeaderSize, head.data() + kIgdHeaderSize, head.size() - kIgdHeaderSize)) {
      error = "cannot read the IGD directory";
      return false;
    }
  }
  IgdHeader header;
  std::vector<IgdEntry> entries;
  if (!parse_igd_directory(head, file_size, header, entries, error)) return false;

  handle_ = std::move(handle);
  path_ = file;
  file_size_ = file_size;
  header_ = std::move(header);
  entries_ = std::move(entries);
  // ReadFileListHeader: map[name] = index + 1 for every entry in directory
  // order, overwriting earlier values, so a repeated name resolves to its LAST entry.
  exact_.reserve(entries_.size());
  folded_.reserve(entries_.size());
  for (const IgdEntry& e : entries_) {
    exact_[e.name] = e.index;
    folded_[igd_upper(e.name)] = e.index;
  }
  return true;
}

const IgdEntry* IgdArchive::find_exact(std::string_view raw_name) const {
  auto it = exact_.find(std::string(raw_name));
  return it == exact_.end() ? nullptr : &entries_[it->second];
}

const IgdEntry* IgdArchive::find(std::string_view raw_name) const {
  // The game _strupr's the name, then CIGDFile::Open matches it byte for byte.
  const std::string upper = igd_upper(raw_name);
  if (const IgdEntry* e = find_exact(upper)) return e;
  // Only reachable for stored names that are not upper case (none ship): case-insensitive.
  auto it = folded_.find(upper);
  return it == folded_.end() ? nullptr : &entries_[it->second];
}

std::int64_t IgdArchive::read_at(const IgdEntry& entry, std::uint64_t offset, void* dst,
                                 std::size_t count) const {
  if (!handle_) return -1;
  if (offset >= entry.size) return 0;
  // CIGDFile::Read: never reads past the end of the entry.
  const std::uint64_t left = entry.size - offset;
  std::size_t want = static_cast<std::size_t>(std::min<std::uint64_t>(count, left));
  auto* out = static_cast<std::uint8_t*>(dst);
  std::uint64_t pos = static_cast<std::uint64_t>(entry.offset) + offset;
  std::size_t done = 0;
  while (done < want) {
    const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(want - done, 1u << 30));
    OVERLAPPED ov{};
    ov.Offset = static_cast<DWORD>(pos);
    ov.OffsetHigh = static_cast<DWORD>(pos >> 32);
    DWORD got = 0;
    if (!ReadFile(handle_->file, out + done, chunk, &got, &ov)) return -1;
    if (got == 0) break;
    done += got;
    pos += got;
  }
  return static_cast<std::int64_t>(done);
}

bool IgdArchive::read(const IgdEntry& entry, std::vector<std::uint8_t>& out,
                      std::string& error) const {
  out.resize(entry.size);
  const std::int64_t got = read_at(entry, 0, out.data(), out.size());
  if (got != static_cast<std::int64_t>(entry.size)) {
    error = std::format("short read of '{}' ({} of {} bytes)", entry.name, got, entry.size);
    out.clear();
    return false;
  }
  return true;
}

}  // namespace fc::assets
