#include "engine/assets/vfs.h"

#include <algorithm>
#include <format>
#include <fstream>

#include "engine/core/text.h"

namespace fc::assets {
namespace {

bool is_ascii(std::string_view s) {
  return std::all_of(s.begin(), s.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

// Archive entry names are cp949 bytes; API names are UTF-8.
std::string to_archive_bytes(std::string_view utf8) {
  return is_ascii(utf8) ? std::string(utf8) : text::utf8_to_cp949(utf8);
}

bool iequals_ascii(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    char x = a[i], y = b[i];
    if (x >= 'a' && x <= 'z') x = static_cast<char>(x - 32);
    if (y >= 'a' && y <= 'z') y = static_cast<char>(y - 32);
    if (x != y) return false;
  }
  return true;
}

}  // namespace

std::string_view archive_name(ArchiveId id) {
  return kArchiveNames[static_cast<std::size_t>(id)];
}

std::optional<ArchiveId> archive_from_name(std::string_view name) {
  // Drop a leading folder ("Models/") and a trailing ".IGD".
  if (auto slash = name.find_last_of("/\\"); slash != std::string_view::npos) {
    name = name.substr(slash + 1);
  }
  if (name.size() > 4 && iequals_ascii(name.substr(name.size() - 4), ".IGD")) {
    name = name.substr(0, name.size() - 4);
  }
  for (int i = 0; i < kArchiveCount; ++i) {
    if (iequals_ascii(name, kArchiveNames[static_cast<std::size_t>(i)])) {
      return static_cast<ArchiveId>(i);
    }
  }
  return std::nullopt;
}

bool Vfs::mount_archive(ArchiveId id, const std::filesystem::path& file, std::string& error) {
  IgdArchive& a = archives_[static_cast<std::size_t>(id)];
  if (!a.open(file, error)) {
    error = std::format("{}: {}", text::wide_to_utf8(file.wstring()), error);
    return false;
  }
  return true;
}

bool Vfs::mount(const std::filesystem::path& game_dir, std::string& error) {
  root_ = game_dir;
  for (auto& a : archives_) a.close();
  // for each name in the table, sprintf "Models\%s.IGD" and IGDOpen;
  // the first failure logs an error and aborts.
  for (int i = 0; i < kArchiveCount; ++i) {
    const auto id = static_cast<ArchiveId>(i);
    const std::filesystem::path file =
        game_dir / L"Models" / (text::utf8_to_wide(archive_name(id)) + L".IGD");
    if (!mount_archive(id, file, error)) return false;
  }
  return true;
}

const IgdArchive* Vfs::archive(ArchiveId id) const {
  const IgdArchive& a = archives_[static_cast<std::size_t>(id)];
  return a.is_open() ? &a : nullptr;
}

const IgdEntry* Vfs::find(ArchiveId id, std::string_view name) const {
  const IgdArchive* a = archive(id);
  return a ? a->find(to_archive_bytes(name)) : nullptr;
}

bool Vfs::read(ArchiveId id, std::string_view name, std::vector<std::uint8_t>& out,
               std::string& error) const {
  const IgdArchive* a = archive(id);
  if (!a) {
    error = std::format("archive {}.IGD is not mounted", archive_name(id));
    return false;
  }
  const IgdEntry* e = a->find(to_archive_bytes(name));
  if (!e) {
    error = std::format("'{}' not found in {}.IGD", name, archive_name(id));
    return false;
  }
  return a->read(*e, out, error);
}

bool Vfs::open(ArchiveId id, std::string_view name, IgdStream& out, std::string& error) const {
  std::vector<std::uint8_t> bytes;
  if (!read(id, name, bytes, error)) return false;
  out = IgdStream(std::move(bytes));
  return true;
}

std::filesystem::path Vfs::loose_path(std::string_view relative) const {
  std::wstring rel = text::utf8_to_wide(relative);
  std::replace(rel.begin(), rel.end(), L'/', L'\\');
  if (rel.empty() || rel.front() == L'\\' || rel.find(L':') != std::wstring::npos) return {};
  // Reject any ".." component (and anything that would climb out of the game folder).
  std::size_t start = 0;
  while (start <= rel.size()) {
    const std::size_t end = std::min(rel.find(L'\\', start), rel.size());
    if (rel.compare(start, end - start, L"..") == 0) return {};
    start = end + 1;
  }
  return root_ / rel;
}

bool Vfs::exists_loose(std::string_view relative) const {
  const auto p = loose_path(relative);
  std::error_code ec;
  return !p.empty() && std::filesystem::is_regular_file(p, ec);
}

bool Vfs::read_loose(std::string_view relative, std::vector<std::uint8_t>& out,
                     std::string& error) const {
  const auto p = loose_path(relative);
  if (p.empty()) {
    error = std::format("rejected path '{}' (absolute or outside the game folder)", relative);
    return false;
  }
  std::ifstream in(p, std::ios::binary);
  if (!in) {
    error = std::format("cannot open '{}'", text::wide_to_utf8(p.wstring()));
    return false;
  }
  in.seekg(0, std::ios::end);
  const std::streamoff size = in.tellg();
  in.seekg(0, std::ios::beg);
  if (size < 0) {
    error = std::format("cannot size '{}'", text::wide_to_utf8(p.wstring()));
    return false;
  }
  out.resize(static_cast<std::size_t>(size));
  if (size > 0 && !in.read(reinterpret_cast<char*>(out.data()), size)) {
    error = std::format("short read of '{}'", text::wide_to_utf8(p.wstring()));
    out.clear();
    return false;
  }
  return true;
}

Vfs::Split Vfs::split_vpath(std::string_view vpath) {
  Split s;
  // Look for an "<Archive>.IGD" component; the rest after it is the entry name.
  std::size_t start = 0;
  while (start < vpath.size()) {
    std::size_t end = vpath.find_first_of("/\\", start);
    if (end == std::string_view::npos) break;  // the last component is never an archive
    const std::string_view comp = vpath.substr(start, end - start);
    if (comp.size() > 4 && iequals_ascii(comp.substr(comp.size() - 4), ".IGD")) {
      // Only "<Archive>.IGD/..." or "Models/<Archive>.IGD/..." count as archive paths.
      const std::string_view before = vpath.substr(0, start);
      const bool prefix_ok = before.empty() || iequals_ascii(before, "Models/") ||
                             iequals_ascii(before, "Models\\");
      if (auto id = archive_from_name(comp); id && prefix_ok) {
        s.archive = id;
        s.name = std::string(vpath.substr(end + 1));
        return s;
      }
    }
    start = end + 1;
  }
  s.name = std::string(vpath);
  return s;
}

bool Vfs::read(std::string_view vpath, std::vector<std::uint8_t>& out, std::string& error) const {
  const Split s = split_vpath(vpath);
  return s.archive ? read(*s.archive, s.name, out, error) : read_loose(s.name, out, error);
}

bool Vfs::exists(std::string_view vpath) const {
  const Split s = split_vpath(vpath);
  return s.archive ? find(*s.archive, s.name) != nullptr : exists_loose(s.name);
}

}  // namespace fc::assets
