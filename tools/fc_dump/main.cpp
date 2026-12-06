// fc_dump: inspect the original game files from the command line (JSON on stdout).
//
//   fc_dump [--game-dir D] igd list    <archive>                 directory as JSON
//   fc_dump [--game-dir D] igd extract <archive> <name> <out>    copy one entry to a file
//   fc_dump [--game-dir D] igd images  <archive>                 decode every .tga/.bmp
//   fc_dump [--game-dir D] image <vpath> [--png out.png] [--color-key 0xAARRGGBB]
//   fc_dump [--game-dir D] fob <table> [--map N]                FOB table as JSON (A2)
//   fc_dump [--game-dir D] txt <table>                          TXT table as JSON (A2)
//   fc_dump [--game-dir D] i3d <file|vpath> [--keys] [--verts]  one model as JSON
//   fc_dump i3d scan <folder>        every .i3d below a folder: one JSON line each + totals
//   fc_dump [--game-dir D] flm <map> [--tiles]                     a whole .flm as JSON (A4)
//   fc_dump [--game-dir D] itf <file> [--water]                    an .itf texture pack (A4)
//   fc_dump [--game-dir D] itc <file>                              an .itc tile set (A4)
//   fc_dump [--game-dir D] ptc|i2e|aqu|ref <file|scan>            effect formats (A6, see
//                                                                  tools/fc_dump/effect_cmds.h)
//
// <map> is an .flm path, a map index 0..10 (LoadMap table) or a file name under
// <game>\Models\Map. <file> for itf/itc is a path, or a path relative to the game folder.
//   fc_dump [--game-dir D] mpd <file> [--json out.json] [--png-dir D] [--composite out.png
//                                    [--state Button=State]...]
//
// mpd: decodes a UI screen (A5); prints coverage + counts as JSON. <file> is an .mpd path or a
// name under <game>\Models\Menu ("MapSelect" or "MapSelect.mpd"). --json writes the tree in
// the shape of SH/tools/mpd_full.py --json; --png-dir writes every embedded image as
// NNN_<name>.png; --composite draws the screen on the CPU (A5 report §6).
// <archive> is a path to an .IGD file or an archive name (NGR, Interface, ...) under
// <game>\Models. <vpath> is "Interface.IGD/NAME.TGA" or a path relative to the game folder.
// Outputs go wherever you point them: never into the repository (no game content is committed).
// Exit codes: 0 ok, 1 an operation failed, 2 usage error.
#include <cstdio>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <vector>

#include "engine/assets/flm.h"
#include "engine/assets/igd.h"
#include "engine/assets/image.h"
#include "engine/assets/itc.h"
#include "engine/assets/itf.h"
#include "engine/assets/mpd.h"
#include "engine/assets/vfs.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"
#include "tools/fc_dump/tables.h"
#include "tools/fc_dump/i3d_dump.h"
#include "tools/fc_dump/map_cmds.h"
#include "tools/fc_dump/effect_cmds.h"

#include <windows.h>
#include <bcrypt.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#pragma warning(push, 0)
#include <stb_image_write.h>
#pragma warning(pop)

namespace {

using fc::assets::IgdArchive;
using fc::assets::IgdEntry;
using json = nlohmann::json;

constexpr int kExitOk = 0;
constexpr int kExitFail = 1;
constexpr int kExitUsage = 2;

int usage() {
  std::cerr << "usage:\n"
               "  fc_dump [--game-dir D] igd list    <archive>\n"
               "  fc_dump [--game-dir D] igd extract <archive> <name> <out-file>\n"
               "  fc_dump [--game-dir D] igd images  <archive>\n"
               "  fc_dump [--game-dir D] image <vpath> [--png out.png] [--color-key 0xAARRGGBB]\n"
               "  fc_dump [--game-dir D] fob <CHARACTER|ITEM|FISH|EFFECT|CORK|<ZONE>SHOP|"
               "<ZONE>CASHSHOP> [--map N]\n"
               "  fc_dump [--game-dir D] txt <GAMEINMESSAGE|GUIDEMESSAGE|FISHMENU|TXTDATA|"
               "STRINGDATA|FILTERINGMESSAGE|QUESTDATA|REWARDATA|SPEECHDATA|FIGHTINGDATA|SOUNDLOG|"
               "PARADISE|SOUTHFISH|BLUEDRAGON|FOREST>\n"
               "<ZONE>: EORI SOMI KINYO SENA (and AQUA for SHOP)\n"
               "  fc_dump [--game-dir D] i3d <file|vpath> [--keys] [--verts]\n"
               "  fc_dump i3d scan <folder>\n"
               "  fc_dump [--game-dir D] flm <map: path | index 0..10 | name> [--tiles]\n"
               "  fc_dump [--game-dir D] itf <file> [--water]\n"
               "  fc_dump [--game-dir D] itc <file>\n"
               "  fc_dump [--game-dir D] ptc|i2e|aqu|ref <file | scan>   (ptc <file> sim N [dt])\n"
               "  fc_dump [--game-dir D] mpd <file> [--json out.json] [--png-dir D] [--composite out.png "
               "[--state Button=State]...]\n"
               "<archive>: an .IGD path or a name (Aquarium Effect Interface ItemIcon NGR Misc)\n";
  return kExitUsage;
}

std::filesystem::path game_dir(const std::optional<std::filesystem::path>& cli) {
  return fc::config::resolve_game_dir(cli, fc::paths::exe_dir()).path;
}

// An existing file path wins; otherwise an archive name under <game>\Models.
bool open_archive(const std::string& arg, const std::filesystem::path& game, IgdArchive& archive) {
  std::filesystem::path file(fc::text::utf8_to_wide(arg));
  std::error_code ec;
  if (!std::filesystem::is_regular_file(file, ec)) {
    auto id = fc::assets::archive_from_name(arg);
    if (!id) {
      std::cerr << "fc_dump: '" << arg << "' is neither a file nor an archive name\n";
      return false;
    }
    file = game / L"Models" / (fc::text::utf8_to_wide(fc::assets::archive_name(*id)) + L".IGD");
  }
  std::string error;
  if (!archive.open(file, error)) {
    std::cerr << "fc_dump: " << fc::text::wide_to_utf8(file.wstring()) << ": " << error << "\n";
    return false;
  }
  return true;
}

std::string name_utf8(const std::string& raw) { return fc::text::cp949_to_utf8(raw); }

bool ends_with_icase(const std::string& s, const char* ext) {
  const std::size_t n = std::strlen(ext);
  if (s.size() < n) return false;
  return fc::assets::igd_upper(s.substr(s.size() - n)) == fc::assets::igd_upper(ext);
}

// SHA-256 (hex) of a byte buffer through Windows CNG; the parity scripts compare it with hashlib.
std::string sha256_hex(const std::vector<std::uint8_t>& bytes) {
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  unsigned char digest[32] = {};
  std::string hex;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0) {
    if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0) {
      if (BCryptHashData(hash, const_cast<PUCHAR>(bytes.data()), static_cast<ULONG>(bytes.size()),
                         0) == 0 &&
          BCryptFinishHash(hash, digest, sizeof(digest), 0) == 0) {
        for (unsigned char b : digest) hex += std::format("{:02x}", b);
      }
      BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
  }
  return hex;
}

json image_info(const fc::assets::Image& img) {
  return json{{"width", img.width},
              {"height", img.height},
              {"format", img.source_format == fc::assets::ImageFormat::Tga ? "tga" : "bmp"},
              {"bpp", img.source_bpp},
              {"alpha", img.source_alpha},
              {"rle", img.source_rle},
              {"top_down", img.source_top_down},
              {"fnv1a64", std::format("{:016x}", fc::assets::fnv1a64(img.bgra))},
              {"bgra_sha256", sha256_hex(img.bgra)}};
}

// Prints {"key": value, ..., "<array_key>": [ one compact element per line ]}.
void print_with_array(const json& head, const char* array_key, const std::vector<json>& items) {
  std::string out = "{";
  for (auto it = head.begin(); it != head.end(); ++it) {
    out += json(it.key()).dump() + ": " + it.value().dump() + ", ";
  }
  out += json(array_key).dump() + ": [\n";
  for (std::size_t i = 0; i < items.size(); ++i) {
    out += "  " + items[i].dump() + (i + 1 < items.size() ? ",\n" : "\n");
  }
  out += "]}\n";
  std::fwrite(out.data(), 1, out.size(), stdout);
}

json header_json(const IgdArchive& a) {
  const auto& h = a.header();
  return json{{"file", fc::text::wide_to_utf8(a.path().wstring())},
              {"file_size", a.file_size()},
              {"magic", std::format("0x{:08X}", h.magic)},
              {"timestamp", h.timestamp},
              {"version", h.version},
              {"count", h.entry_count},
              {"name", name_utf8(h.name)},
              {"total_size", h.total_size}};
}

int igd_list(const IgdArchive& a) {
  std::vector<json> items;
  items.reserve(a.entries().size());
  for (const IgdEntry& e : a.entries()) {
    items.push_back(json{{"index", e.index},
                         {"name", name_utf8(e.name)},
                         {"offset", e.offset},
                         {"size", e.size},
                         {"timestamp", e.timestamp},
                         {"reserved", e.reserved}});
  }
  print_with_array(json{{"header", header_json(a)}}, "entries", items);
  return kExitOk;
}

int igd_extract(const IgdArchive& a, const std::string& name, const std::string& out_file) {
  const IgdEntry* e = a.find(fc::text::utf8_to_cp949(name));
  if (!e) {
    std::cerr << "fc_dump: '" << name << "' not found\n";
    return kExitFail;
  }
  std::vector<std::uint8_t> data;
  std::string error;
  if (!a.read(*e, data, error)) {
    std::cerr << "fc_dump: " << error << "\n";
    return kExitFail;
  }
  const std::filesystem::path out(fc::text::utf8_to_wide(out_file));
  if (out.has_parent_path()) std::filesystem::create_directories(out.parent_path());
  std::ofstream f(out, std::ios::binary);
  f.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  if (!f) {
    std::cerr << "fc_dump: cannot write " << out_file << "\n";
    return kExitFail;
  }
  std::cout << json{{"name", name_utf8(e->name)}, {"index", e->index}, {"size", e->size},
                    {"out", out_file}}.dump()
            << "\n";
  return kExitOk;
}

int igd_images(const IgdArchive& a) {
  std::vector<json> items;
  int ok = 0, failed = 0;
  std::vector<std::uint8_t> data;
  for (const IgdEntry& e : a.entries()) {
    if (!ends_with_icase(e.name, ".TGA") && !ends_with_icase(e.name, ".BMP")) continue;
    json item{{"index", e.index}, {"name", name_utf8(e.name)}};
    std::string error;
    fc::assets::Image img;
    if (a.read(e, data, error) && fc::assets::decode_image(data, img, error)) {
      item["ok"] = true;
      item.update(image_info(img));
      ++ok;
    } else {
      item["ok"] = false;
      item["error"] = error;
      ++failed;
    }
    items.push_back(std::move(item));
  }
  print_with_array(json{{"archive", name_utf8(a.header().name)}, {"decoded", ok}, {"failed", failed}},
                   "images", items);
  return failed == 0 ? kExitOk : kExitFail;
}

void append_bytes(void* context, void* data, int size) {
  auto* out = static_cast<std::vector<unsigned char>*>(context);
  auto* bytes = static_cast<unsigned char*>(data);
  out->insert(out->end(), bytes, bytes + size);
}

int image_cmd(const std::filesystem::path& game, const std::string& vpath,
              const std::optional<std::string>& png, const std::optional<std::uint32_t>& key) {
  fc::assets::Vfs vfs;
  std::string error;
  // Mount only what the path needs: loose paths work without archives.
  vfs.set_root(game);
  if (vpath.find(".IGD") != std::string::npos || vpath.find(".igd") != std::string::npos) {
    if (!vfs.mount(game, error)) {
      std::cerr << "fc_dump: " << error << "\n";
      return kExitFail;
    }
  }
  std::vector<std::uint8_t> data;
  fc::assets::Image img;
  if (!vfs.read(vpath, data, error) || !fc::assets::decode_image(data, img, error, vpath)) {
    std::cerr << "fc_dump: " << error << "\n";
    return kExitFail;
  }
  json info = image_info(img);
  if (key) info["color_keyed_pixels"] = fc::assets::apply_color_key(img, *key);
  if (png) {
    std::vector<unsigned char> rgba(img.bgra.size());
    for (std::size_t i = 0; i < img.bgra.size(); i += 4) {
      rgba[i + 0] = img.bgra[i + 2];
      rgba[i + 1] = img.bgra[i + 1];
      rgba[i + 2] = img.bgra[i + 0];
      rgba[i + 3] = img.bgra[i + 3];
    }
    std::vector<unsigned char> bytes;
    if (!stbi_write_png_to_func(append_bytes, &bytes, img.width, img.height, 4, rgba.data(),
                                img.width * 4)) {
      std::cerr << "fc_dump: PNG encoding failed\n";
      return kExitFail;
    }
    const std::filesystem::path out(fc::text::utf8_to_wide(*png));
    if (out.has_parent_path()) std::filesystem::create_directories(out.parent_path());
    std::ofstream f(out, std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!f) {
      std::cerr << "fc_dump: cannot write " << *png << "\n";
      return kExitFail;
    }
    info["png"] = *png;
  }
  std::cout << info.dump() << "\n";
  return kExitOk;
}

bool write_png_rgba(const std::filesystem::path& out, const unsigned char* rgba, int w, int h) {
  std::vector<unsigned char> bytes;
  if (!stbi_write_png_to_func(append_bytes, &bytes, w, h, 4, rgba, w * 4)) return false;
  if (out.has_parent_path()) std::filesystem::create_directories(out.parent_path());
  std::ofstream f(out, std::ios::binary);
  f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  return static_cast<bool>(f);
}

// File name part like mpd_full.py: letters/digits (any script) and -_~ kept, the rest '_'.
std::wstring safe_name(const std::string& utf8) {
  std::wstring w = fc::text::utf8_to_wide(utf8.empty() ? std::string("img") : utf8);
  for (wchar_t& c : w) {
    const bool keep = (c < 0x80) ? (std::iswalnum(c) || c == L'-' || c == L'_' || c == L'~') : std::iswalnum(c) != 0;
    if (!keep) c = L'_';
  }
  return w;
}

struct MpdOptions {
  std::optional<std::string> json_out, png_dir, composite;
  std::vector<std::pair<std::string, std::string>> states;
};

int mpd_cmd(const std::filesystem::path& game, const std::string& arg, const MpdOptions& o) {
  namespace mpd = fc::assets::mpd;
  std::filesystem::path file(fc::text::utf8_to_wide(arg));
  std::error_code ec;
  if (!std::filesystem::is_regular_file(file, ec)) {
    std::wstring n = fc::text::utf8_to_wide(arg);
    if (!(n.size() > 4 && _wcsicmp(n.c_str() + n.size() - 4, L".mpd") == 0)) n += L".mpd";
    file = game / L"Models" / L"Menu" / n;
  }
  std::ifstream in(file, std::ios::binary);
  if (!in) {
    std::cerr << "fc_dump: cannot open " << fc::text::wide_to_utf8(file.wstring()) << "\n";
    return kExitFail;
  }
  std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  mpd::Document doc;
  std::string error;
  if (!mpd::parse(std::move(data), fc::text::wide_to_utf8(file.filename().wstring()), doc, error)) {
    std::cerr << "fc_dump: " << error << "\n";
    return kExitFail;
  }
  std::size_t controls = 0;
  auto count = [&](auto&& self, const mpd::Node& n) -> void {
    if (n.props.pos) ++controls;
    for (const mpd::Node& k : n.children) self(self, k);
  };
  count(count, *doc.root);
  json info{{"file", doc.file_name},
            {"size", doc.data.size()},
            {"known", doc.known_bytes},
            {"unknown_bytes", 0},
            {"span_gaps", doc.span_gaps},
            {"span_overlap", doc.span_overlap},
            {"images", doc.images.size()},
            {"fonts", doc.fonts.size()},
            {"controls", controls},
            {"fully_known", doc.fully_known()}};
  std::size_t unknown_bytes = 0;
  json unknown = json::array();
  for (const auto& u : doc.unknown) {
    unknown_bytes += u.length;
    unknown.push_back({{"offset", u.offset}, {"length", u.length}, {"reason", u.reason}});
  }
  info["unknown_bytes"] = unknown_bytes;
  info["unknown"] = unknown;
  int rc = kExitOk;
  if (o.json_out) {
    const std::filesystem::path out(fc::text::utf8_to_wide(*o.json_out));
    if (out.has_parent_path()) std::filesystem::create_directories(out.parent_path());
    std::ofstream f(out, std::ios::binary);
    f << mpd::to_json(*doc.root).dump(1) << "\n";
    if (!f) {
      std::cerr << "fc_dump: cannot write " << *o.json_out << "\n";
      return kExitFail;
    }
    info["json"] = *o.json_out;
  }
  if (o.png_dir) {
    const std::filesystem::path dir(fc::text::utf8_to_wide(*o.png_dir));
    std::size_t written = 0;
    for (std::size_t i = 0; i < doc.images.size(); ++i) {
      const mpd::Node* im = doc.images[i];
      if (!im->dib) continue;
      std::vector<std::uint8_t> px;
      if (!mpd::decode_bgra(doc, *im->dib, px, error)) {
        std::cerr << "fc_dump: image " << i << ": " << error << "\n";
        rc = kExitFail;
        continue;
      }
      for (std::size_t k = 0; k < px.size(); k += 4) std::swap(px[k], px[k + 2]);
      const std::wstring name = std::format(L"{:03}_", i) + safe_name(im->props.name.value_or("img")) + L".png";
      if (!write_png_rgba(dir / name, px.data(), im->dib->width, im->dib->height)) {
        std::cerr << "fc_dump: cannot write " << fc::text::wide_to_utf8((dir / name).wstring()) << "\n";
        rc = kExitFail;
        continue;
      }
      ++written;
    }
    info["png_written"] = written;
  }
  if (o.composite) {
    mpd::CompositeOptions co;
    co.state_override = o.states;
    std::vector<std::uint8_t> rgba;
    std::vector<mpd::CompositeDraw> drawn;
    if (!mpd::composite(doc, co, rgba, drawn, error)) {
      std::cerr << "fc_dump: composite: " << error << "\n";
      return kExitFail;
    }
    if (!write_png_rgba(std::filesystem::path(fc::text::utf8_to_wide(*o.composite)), rgba.data(), co.width,
                        co.height)) {
      std::cerr << "fc_dump: cannot write " << *o.composite << "\n";
      return kExitFail;
    }
    json d = json::array();
    for (const auto& c : drawn) d.push_back({c.control, c.image, c.x, c.y, c.w, c.h});
    info["composite"] = *o.composite;
    info["drawn"] = d;
  }
  std::cout << info.dump() << "\n";
  return doc.fully_known() ? rc : kExitFail;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  std::vector<std::string> args;
  for (int i = 1; i < argc; ++i) args.push_back(fc::text::wide_to_utf8(argv[i]));

  std::optional<std::filesystem::path> game_cli;
  std::optional<std::string> png;
  std::optional<std::uint32_t> color_key;
  int map_index = 0;
  bool keys = false, verts = false;
  bool flag_tiles = false, flag_water = false;  // flm --tiles, itf --water (A4)
  std::vector<std::string> pos;
  MpdOptions mpd_opt;
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& a = args[i];
    if (a == "--game-dir" && i + 1 < args.size()) {
      game_cli = std::filesystem::path(fc::text::utf8_to_wide(args[++i]));
    } else if (a == "--png" && i + 1 < args.size()) {
      png = args[++i];
    } else if (a == "--color-key" && i + 1 < args.size()) {
      try {
        color_key = static_cast<std::uint32_t>(std::stoul(args[++i], nullptr, 0));
      } catch (...) {
        return usage();
      }
    } else if (a == "--map" && i + 1 < args.size()) {
      try {
        map_index = std::stoi(args[++i]);
      } catch (...) {
        return usage();
      }
    } else if (a == "--keys") {
      keys = true;
    } else if (a == "--verts") {
      verts = true;
    } else if (a == "--tiles") {
      flag_tiles = true;
    } else if (a == "--water") {
      flag_water = true;
    } else if (a == "--json" && i + 1 < args.size()) {
      mpd_opt.json_out = args[++i];
    } else if (a == "--png-dir" && i + 1 < args.size()) {
      mpd_opt.png_dir = args[++i];
    } else if (a == "--composite" && i + 1 < args.size()) {
      mpd_opt.composite = args[++i];
    } else if (a == "--state" && i + 1 < args.size()) {
      const std::string& v = args[++i];
      const auto eq = v.find('=');
      if (eq == std::string::npos) return usage();
      mpd_opt.states.emplace_back(v.substr(0, eq), v.substr(eq + 1));
    } else if (a == "-h" || a == "--help") {
      usage();
      return kExitOk;
    } else if (a.starts_with("--")) {
      std::cerr << "fc_dump: unknown option " << a << "\n";
      return usage();
    } else {
      pos.push_back(a);
    }
  }
  if (pos.empty()) return usage();
  const auto game = game_dir(game_cli);

  try {
    if (pos[0] == "igd" && pos.size() >= 3) {
      IgdArchive archive;
      if (!open_archive(pos[2], game, archive)) return kExitFail;
      if (pos[1] == "list" && pos.size() == 3) return igd_list(archive);
      if (pos[1] == "images" && pos.size() == 3) return igd_images(archive);
      if (pos[1] == "extract" && pos.size() == 5) return igd_extract(archive, pos[3], pos[4]);
      return usage();
    }
    if (pos[0] == "image" && pos.size() == 2) return image_cmd(game, pos[1], png, color_key);
    if (pos[0] == "fob" && pos.size() == 2) {
      const int rc = fc::dump::fob_cmd(game, pos[1], map_index);
      return rc == kExitUsage ? usage() : rc;
    }
    if (pos[0] == "txt" && pos.size() == 2) {
      const int rc = fc::dump::txt_cmd(game, pos[1]);
      return rc == kExitUsage ? usage() : rc;
    }
    if (pos[0] == "i3d" && pos.size() == 3 && pos[1] == "scan") return fc_dump::i3d_scan(pos[2]);
    if (pos[0] == "i3d" && pos.size() == 2) return fc_dump::i3d_model(game, pos[1], keys, verts);
    if (pos[0] == "flm" && pos.size() == 2) return fc::tools::dump_flm(game, pos[1], flag_tiles);
    if (pos[0] == "itf" && pos.size() == 2) return fc::tools::dump_itf(game, pos[1], flag_water);
    if (pos[0] == "itc" && pos.size() == 2) return fc::tools::dump_itc(game, pos[1]);
    if (pos[0] == "mpd" && pos.size() == 2) return mpd_cmd(game, pos[1], mpd_opt);
    if (pos[0] == "ptc" || pos[0] == "i2e" || pos[0] == "aqu" || pos[0] == "ref") {
      const int rc = fc::tools::dump_effect(game, pos);  // A6
      return rc == kExitUsage ? usage() : rc;
    }
  } catch (const std::exception& e) {
    std::cerr << "fc_dump: " << e.what() << "\n";
    return kExitFail;
  }
  return usage();
}
