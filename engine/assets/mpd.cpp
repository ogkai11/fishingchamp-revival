// MPD loader: port of SH\tools\mpd_full.py (A5). See mpd.h for the format summary.
#include "engine/assets/mpd.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>
#include <unordered_map>

#include "engine/core/text.h"

namespace fc::assets::mpd {

namespace {

struct LibInfo {
  Lib lib;
  const char* name;
  Lib parent;
  bool has_parent;
};

// Library class -> parent (registration parent pointers; mpd_full.py PARENT).
constexpr LibInfo kLibs[] = {
    {Lib::MObject, "MObject", Lib::MObject, false},
    {Lib::MData, "MData", Lib::MObject, true},
    {Lib::MResource, "MResource", Lib::MObject, true},
    {Lib::MResourceCollection, "MResourceCollection", Lib::MResource, true},
    {Lib::MNodeCollection, "MNodeCollection", Lib::MObject, true},
    {Lib::MResourceSnd, "MResourceSnd", Lib::MResource, true},
    {Lib::MWave, "MWave", Lib::MResourceSnd, true},
    {Lib::MDib, "MDib", Lib::MObject, true},
    {Lib::MBase2D, "MBase2D", Lib::MObject, true},
    {Lib::MRectBaseVector, "MRectBaseVector", Lib::MBase2D, true},
    {Lib::MRectObject, "MRectObject", Lib::MRectBaseVector, true},
    {Lib::MControl, "MControl", Lib::MRectObject, true},
    {Lib::MStatic, "MStatic", Lib::MControl, true},
    {Lib::MFrame, "MFrame", Lib::MStatic, true},
    {Lib::MProgressBar, "MProgressBar", Lib::MStatic, true},
    {Lib::MButton, "MButton", Lib::MControl, true},
    {Lib::MCheckButton, "MCheckButton", Lib::MButton, true},
    {Lib::MRadioButton, "MRadioButton", Lib::MCheckButton, true},
    {Lib::MScrollBar, "MScrollBar", Lib::MControl, true},
    {Lib::MComboBox, "MComboBox", Lib::MControl, true},
    {Lib::MEditBox, "MEditBox", Lib::MControl, true},
    {Lib::MASCIIFilter, "MASCIIFilter", Lib::MObject, true},
    {Lib::MListBox, "MListBox", Lib::MControl, true},
    {Lib::MFrame2, "MFrame2", Lib::MControl, true},
    {Lib::MResourceInfo, "MResourceInfo", Lib::MObject, true},
    {Lib::MResource2DInfo, "MResource2DInfo", Lib::MResourceInfo, true},
    {Lib::MColumnInfo, "MColumnInfo", Lib::MResourceInfo, true},
    {Lib::MColumnImage, "MColumnImage", Lib::MColumnInfo, true},
    {Lib::MColumnText, "MColumnText", Lib::MColumnInfo, true},
    {Lib::MResource2D, "MResource2D", Lib::MResource, true},
    {Lib::MImage, "MImage", Lib::MResource2D, true},
    {Lib::MImageList, "MImageList", Lib::MResource2D, true},
    {Lib::MResource2DList, "MResource2DList", Lib::MResource2D, true},
    {Lib::MFont, "MFont", Lib::MResource, true},
    {Lib::MFontDx, "MFontDx", Lib::MFont, true},
    {Lib::MToonTextureDx, "MToonTextureDx", Lib::MObject, true},
};

const LibInfo& info(Lib lib) {
  for (const LibInfo& i : kLibs) {
    if (i.lib == lib) return i;
  }
  return kLibs[0];
}

// Library class tags. Exe registrations (name, parentInfo, factory, tag);
// MRenderDX9 registrations (info, name, parentInfo, factory, tag).
constexpr ClassEntry kBaseClasses[] = {
    {0x00100000, "MData", Lib::MData, 0xEBBB80, false},
    {0x01000000, "MResource", Lib::MResource, 0xEBBBC8, false},
    {0x01000100, "MResourceCollection", Lib::MResourceCollection, 0xEBBBE0, false},
    {0x01000200, "MNodeCollection", Lib::MNodeCollection, 0xEBBB98, false},
    {0x01030100, "MWave", Lib::MWave, 0xEBBC38, false},
    {0x00000020, "MDib", Lib::MDib, 0xEBBC18, false},
    {0x02010000, "MStatic", Lib::MStatic, 0xEBBAB8, false},
    {0x02010040, "MResource2DInfo", Lib::MResource2DInfo, 0xEBB9F8, false},
    {0x02020000, "MButton", Lib::MButton, 0xEBB998, false},
    {0x02020100, "MCheckButton", Lib::MCheckButton, 0xEBBA70, false},
    {0x02020200, "MRadioButton", Lib::MRadioButton, 0xEBBA28, false},
    {0x02030000, "MScrollBar", Lib::MScrollBar, 0, false},
    {0x02040000, "MProgressBar", Lib::MProgressBar, 0xEBB9B0, false},
    {0x02050000, "MComboBox", Lib::MComboBox, 0xEBB980, false},
    {0x02060000, "MEditBox", Lib::MEditBox, 0xEBB9C8, false},
    {0x02060100, "MASCIIFilter", Lib::MASCIIFilter, 0xEBB960, false},
    {0x02070000, "MListBox", Lib::MListBox, 0xEBBA10, false},
    {0x02070010, "MColumnImage", Lib::MColumnImage, 0xEBBA88, false},
    {0x02070011, "MColumnText", Lib::MColumnText, 0xEBBA40, false},
    {0x02080000, "MFrame", Lib::MFrame, 0xEBBAA0, false},
    {0x02090000, "MFrame2", Lib::MFrame2, 0xEBBB00, false},
    {0x01010100, "MResource2DList", Lib::MResource2DList, 0, false},
    {0x01010110, "MImageList", Lib::MImageList, 0, false},
    {0x01010200, "MImage", Lib::MImage, 0, false},
    {0x01010300, "MFontDx", Lib::MFontDx, 0, false},
    {0x36232C18, "MToonTextureDx", Lib::MToonTextureDx, 0, false},
};

constexpr ClassEntry kGameClasses[] = {
#include "engine/assets/mpd_classes.inc"
};

const std::unordered_map<std::uint32_t, const ClassEntry*>& class_map() {
  static const auto map = [] {
    std::unordered_map<std::uint32_t, const ClassEntry*> m;
    for (const ClassEntry& c : kBaseClasses) m[c.tag] = &c;
    for (const ClassEntry& c : kGameClasses) m.emplace(c.tag, &c);  // base classes win
    return m;
  }();
  return map;
}

// ---------------------------------------------------------------- property readers

enum class Kind : std::uint8_t { Str, RawStr, U32, I32x2, I32x4, RefK, Bytes };

struct PropDef {
  Lib owner;
  std::uint32_t tag;
  const char* name;
  Kind kind;
};

// ReadChunk handlers per class (mpd_full.py PROPS; addresses in the A5 report §4).
constexpr PropDef kProps[] = {
    // MBase2D load, save
    {Lib::MBase2D, 0x00000010, "name", Kind::Str},
    {Lib::MBase2D, 0x02000020, "pos", Kind::I32x2},
    {Lib::MBase2D, 0x02000010, "flags", Kind::U32},
    {Lib::MBase2D, 0x02000040, "control_id", Kind::U32},
    // MRectObject load, save
    {Lib::MRectObject, 0x02000030, "rect", Kind::I32x4},
    {Lib::MRectObject, 0x02000031, "line_color", Kind::U32},
    {Lib::MRectObject, 0x02000032, "fill_color", Kind::U32},
    // MStatic load
    {Lib::MStatic, 0x02010010, "image2", Kind::RefK},
    // MProgressBar load
    {Lib::MProgressBar, 0x02040010, "progress_value", Kind::U32},
    // MButton load
    {Lib::MButton, 0x02020010, "button_ref1", Kind::RefK},
    {Lib::MButton, 0x02020020, "button_ref2", Kind::RefK},
    {Lib::MButton, 0x02020030, "repeat_ms", Kind::U32},
    // MEditBox load
    {Lib::MEditBox, 0x02060010, "text", Kind::RawStr},
    {Lib::MEditBox, 0x02060020, "text_color", Kind::U32},
    {Lib::MEditBox, 0x02060030, "caret_color", Kind::U32},
    {Lib::MEditBox, 0x02060040, "limit", Kind::U32},
    {Lib::MEditBox, 0x02060050, "font_name", Kind::RawStr},
    {Lib::MEditBox, 0x02060060, "font", Kind::RefK},
    // MListBox load
    {Lib::MListBox, 0x02070020, "rows", Kind::I32x2},
    {Lib::MListBox, 0x02070030, "list_ref30", Kind::RefK},
    {Lib::MListBox, 0x02070040, "list_ref40", Kind::RefK},
    {Lib::MListBox, 0x02070051, "list_ref51", Kind::RefK},
    {Lib::MListBox, 0x02070052, "list_ref52", Kind::RefK},
    // MFrame2 save: 9 refs 0x2090010 + i
    {Lib::MFrame2, 0x02090010, "slice0", Kind::RefK},
    {Lib::MFrame2, 0x02090011, "slice1", Kind::RefK},
    {Lib::MFrame2, 0x02090012, "slice2", Kind::RefK},
    {Lib::MFrame2, 0x02090013, "slice3", Kind::RefK},
    {Lib::MFrame2, 0x02090014, "slice4", Kind::RefK},
    {Lib::MFrame2, 0x02090015, "slice5", Kind::RefK},
    {Lib::MFrame2, 0x02090016, "slice6", Kind::RefK},
    {Lib::MFrame2, 0x02090017, "slice7", Kind::RefK},
    {Lib::MFrame2, 0x02090018, "slice8", Kind::RefK},
    // resources
    {Lib::MResourceCollection, 0x00000010, "name", Kind::Str},
    {Lib::MResource2D, 0x00000010, "name", Kind::Str},
    {Lib::MWave, 0x00000010, "name", Kind::Str},
    {Lib::MWave, 0x01030110, "wave", Kind::Bytes},
};

const PropDef* find_prop(Lib lib, std::uint32_t tag) {
  Lib cur = lib;
  for (;;) {
    for (const PropDef& p : kProps) {
      if (p.owner == cur && p.tag == tag) return &p;
    }
    Lib parent;
    if (!lib_parent(cur, parent)) return nullptr;
    cur = parent;
  }
}

bool is_raw_load(Lib lib) {
  return lib == Lib::MResource2DInfo || lib == Lib::MColumnText || lib == Lib::MColumnImage ||
         lib == Lib::MDib || lib == Lib::MFontDx;
}

std::uint32_t rd_u32(const std::uint8_t* p) {
  return std::uint32_t(p[0]) | (std::uint32_t(p[1]) << 8) | (std::uint32_t(p[2]) << 16) |
         (std::uint32_t(p[3]) << 24);
}
std::int32_t rd_i32(const std::uint8_t* p) { return static_cast<std::int32_t>(rd_u32(p)); }

// NUL-terminated cp949 string at b[pos..len): (bytes, consumed). consumed includes the NUL;
// without a NUL it is the rest of the buffer (mpd_full cstr()).
std::size_t cstr(const std::uint8_t* b, std::size_t len, std::size_t pos, std::string& out) {
  const std::uint8_t* s = b + pos;
  const std::size_t n = len - pos;
  const void* z = std::memchr(s, 0, n);
  if (!z) {
    out.assign(reinterpret_cast<const char*>(s), n);
    return n;
  }
  const std::size_t l = static_cast<const std::uint8_t*>(z) - s;
  out.assign(reinterpret_cast<const char*>(s), l);
  return l + 1;
}

std::string hex(const std::uint8_t* p, std::size_t n) {
  static const char* d = "0123456789abcdef";
  std::string s;
  s.reserve(n * 2);
  for (std::size_t i = 0; i < n; ++i) {
    s.push_back(d[p[i] >> 4]);
    s.push_back(d[p[i] & 15]);
  }
  return s;
}

// Resource reference MResourceInfo base + MResource2DInfo / MColumnInfo
// u32 class, name, up to 4 i32 guarded by the remaining size.
std::size_t read_ref(const std::uint8_t* b, std::size_t len, Ref& r) {
  if (len < 4) {
    r.short_payload = true;
    r.raw.assign(b, b + len);
    return 0;
  }
  r.res_class = rd_u32(b);
  std::size_t pos = 4 + cstr(b, len, 4, r.name_cp949);
  r.name = text::cp949_to_utf8(r.name_cp949);
  while (pos + 4 <= len && r.fields.size() < 4) {
    r.fields.push_back(rd_i32(b + pos));
    pos += 4;
  }
  return pos;
}

class Decoder {
 public:
  Decoder(const std::vector<std::uint8_t>& d, Document& doc) : d_(d), doc_(doc) {}

  bool run(Node& root, std::string& error) {
    if (d_.size() < 8) {
      error = "file too small for an MData chunk";
      return false;
    }
    const std::uint32_t t = rd_u32(d_.data());
    const std::uint32_t s = rd_u32(d_.data() + 4);
    if (t != tag::MData || s != d_.size()) {
      error = std::format("not an MData archive: tag {:08x} size {} len {}", t, s, d_.size());
      return false;
    }
    return obj(t, 0, s, Lib::MData, "MData", find_class(t), root, error);
  }

  std::vector<std::pair<std::size_t, std::size_t>> spans;

 private:
  void take(std::size_t off, std::size_t n) {
    doc_.known_bytes += n;
    spans.emplace_back(off, n);
  }
  void unknown(std::size_t off, std::size_t n, std::string why) { doc_.unknown.push_back({off, n, std::move(why)}); }

  bool chunk(std::size_t p, std::size_t end, std::uint32_t& t, std::uint32_t& s, std::string& error) {
    if (p + 8 > end) {
      error = std::format("truncated chunk header @{}", p);
      return false;
    }
    t = rd_u32(d_.data() + p);
    s = rd_u32(d_.data() + p + 4);
    if (s < 8 || p + s > end) {
      error = std::format("bad chunk size @{} tag {:08x} size {}", p, t, s);
      return false;
    }
    return true;
  }

  // MDib::Load: 9 i32 header fields, colour key (bpp/8 bytes rounded to 4),
  // palette (u32 x count), pixels (stride x height).
  std::size_t load_dib(const std::uint8_t* b, std::size_t len, std::size_t base, Dib& dib) {
    if (len < 36) return 0;
    dib.width = rd_i32(b);
    dib.height = rd_i32(b + 4);
    dib.bpp = rd_i32(b + 8);
    dib.palette_count = rd_i32(b + 12);
    dib.format = rd_i32(b + 16);          // bpp -> format map (8->1, 16->3, 24->5, 32->6)
    dib.origin_x = rd_i32(b + 20);        // POINT set
    dib.origin_y = rd_i32(b + 24);
    dib.u1c = rd_i32(b + 28);             // ctor default 1000, meaning unknown
    dib.flags = rd_u32(b + 32);           // bit0/bit1 tested
    std::size_t pos = 36;
    const int bpp_bytes = dib.bpp / 8;
    const std::size_t keylen = static_cast<std::size_t>((bpp_bytes + 3) / 4 * 4);
    dib.colorkey_hex = hex(b + pos, std::min<std::size_t>(static_cast<std::size_t>(std::max(bpp_bytes, 0)), len - pos));
    pos += keylen;
    dib.palette_offset = base + pos;
    pos += static_cast<std::size_t>(dib.palette_count) * 4;
    dib.stride = static_cast<std::size_t>((dib.width * dib.bpp / 8 + 3) / 4 * 4);
    dib.pixel_offset = base + pos;
    dib.pixel_size = dib.stride * static_cast<std::size_t>(dib.height);
    pos += dib.pixel_size;
    return pos;
  }

  // MFontDx::Load: name, face, up to 5 i32.
  std::size_t load_font(const std::uint8_t* b, std::size_t len, Font& f) {
    std::string n, face;
    std::size_t pos = cstr(b, len, 0, n);
    pos += cstr(b, len, pos, face);
    f.name = text::cp949_to_utf8(n);
    f.face = text::cp949_to_utf8(face);
    while (pos + 4 <= len && f.values.size() < 5) {
      f.values.push_back(rd_i32(b + pos));
      pos += 4;
    }
    return pos;
  }

  bool read_prop(const PropDef& def, const std::uint8_t* b, std::size_t len, Props& pr, std::size_t& n,
                 std::string& error) {
    auto need = [&](std::size_t k) {
      if (len < k) {
        error = std::format("property {} needs {} bytes, has {}", def.name, k, len);
        return false;
      }
      return true;
    };
    const std::string_view name = def.name;
    switch (def.kind) {
      case Kind::Str:
      case Kind::RawStr: {
        std::string raw;
        n = cstr(b, len, 0, raw);
        std::string utf8 = text::cp949_to_utf8(raw);
        if (name == "name") {
          pr.name = std::move(utf8);
          pr.name_cp949 = std::move(raw);
        } else if (name == "text") {
          pr.text = std::move(utf8);
          pr.text_cp949 = std::move(raw);
        } else {
          pr.font_name = std::move(utf8);
        }
        return true;
      }
      case Kind::U32: {
        if (!need(4)) return false;
        const std::uint32_t v = rd_u32(b);
        n = 4;
        if (name == "flags") pr.flags = v;
        else if (name == "control_id") pr.control_id = v;
        else if (name == "line_color") pr.line_color = v;
        else if (name == "fill_color") pr.fill_color = v;
        else if (name == "progress_value") pr.progress_value = v;
        else if (name == "repeat_ms") pr.repeat_ms = v;
        else if (name == "text_color") pr.text_color = v;
        else if (name == "caret_color") pr.caret_color = v;
        else if (name == "limit") pr.limit = v;
        return true;
      }
      case Kind::I32x2: {
        if (!need(8)) return false;
        const std::array<std::int32_t, 2> v{rd_i32(b), rd_i32(b + 4)};
        n = 8;
        if (name == "pos") pr.pos = v;
        else pr.rows = v;
        return true;
      }
      case Kind::I32x4: {
        if (!need(16)) return false;
        pr.rect = std::array<std::int32_t, 4>{rd_i32(b), rd_i32(b + 4), rd_i32(b + 8), rd_i32(b + 12)};
        n = 16;
        return true;
      }
      case Kind::RefK: {
        Ref r;
        n = read_ref(b, len, r);
        if (name == "image2") pr.image2 = std::move(r);
        else if (name == "button_ref1") pr.button_ref1 = std::move(r);
        else if (name == "button_ref2") pr.button_ref2 = std::move(r);
        else if (name == "font") pr.font = std::move(r);
        else if (name == "list_ref30") pr.list_ref30 = std::move(r);
        else if (name == "list_ref40") pr.list_ref40 = std::move(r);
        else if (name == "list_ref51") pr.list_ref51 = std::move(r);
        else if (name == "list_ref52") pr.list_ref52 = std::move(r);
        else if (name.starts_with("slice")) pr.slices[static_cast<std::size_t>(name[5] - '0')] = std::move(r);
        return true;
      }
      case Kind::Bytes:
        pr.wave_len = len;
        n = len;
        return true;
    }
    return true;
  }

  bool obj(std::uint32_t t, std::size_t p, std::size_t size, Lib lib, std::string class_name, const ClassEntry* cls,
           Node& node, std::string& error) {
    node.tag = t;
    node.class_name = std::move(class_name);
    node.lib = lib;
    node.cls = cls;
    node.offset = p;
    node.size = size;
    take(p, 8);
    const std::uint8_t* body = d_.data() + p + 8;
    const std::size_t body_len = size - 8;
    if (is_raw_load(lib)) {
      std::size_t n = 0;
      if (lib == Lib::MDib) {
        Dib dib;
        n = load_dib(body, body_len, p + 8, dib);
        node.dib = std::move(dib);
      } else if (lib == Lib::MFontDx) {
        Font f;
        n = load_font(body, body_len, f);
        node.font = std::move(f);
      } else {
        Ref r;
        n = read_ref(body, body_len, r);
        node.ref = std::move(r);
      }
      take(p + 8, n);
      if (n < body_len) unknown(p + 8 + n, body_len - n, std::format("raw tail of {}", lib_name(lib)));
      return true;
    }
    std::size_t q = p + 8;
    const std::size_t e = p + size;
    while (q < e) {
      std::uint32_t ct = 0, cs = 0;
      if (!chunk(q, e, ct, cs, error)) return false;
      if (const ClassEntry* c = find_class(ct)) {
        Node& kid = node.children.emplace_back();
        if (!obj(ct, q, cs, c->lib, c->name, c, kid, error)) return false;
      } else if (const PropDef* def = find_prop(lib, ct)) {
        std::size_t n = 0;
        if (!read_prop(*def, d_.data() + q + 8, cs - 8, node.props, n, error)) return false;
        take(q, 8 + n);
        if (n < cs - 8) {
          unknown(q + 8 + n, cs - 8 - n, std::format("tail of prop {} in {}", def->name, lib_name(lib)));
        }
      } else if (const ClassEntry* base = find_class(ct & 0xFFFF0000u)) {
        Node& kid = node.children.emplace_back();
        if (!obj(ct, q, cs, base->lib, std::format("<unregistered {:08x} as {}>", ct, base->name), nullptr, kid,
                 error)) {
          return false;
        }
      } else {
        unknown(q, cs, std::format("unknown chunk {:08x} in {}", ct, lib_name(lib)));
      }
      q += cs;
    }
    if (lib == Lib::MImage) {
      for (Node& k : node.children) {
        if (k.lib == Lib::MDib && k.dib) node.dib = k.dib;
      }
      std::erase_if(node.children, [](const Node& k) { return k.lib == Lib::MDib; });
    }
    return true;
  }

  const std::vector<std::uint8_t>& d_;
  Document& doc_;
};

// Post-order walk: MImage nodes in the order mpd_full appends them (after their children).
void collect(const Node& n, Document& doc) {
  for (const Node& k : n.children) collect(k, doc);
  if (n.lib == Lib::MImage) doc.images.push_back(&n);
  if (n.lib == Lib::MFontDx) doc.fonts.push_back(&n);
}

nlohmann::ordered_json ref_json(const Ref& r) {
  nlohmann::ordered_json j;
  if (r.short_payload) {
    j["raw"] = hex(r.raw.data(), r.raw.size());
    return j;
  }
  j["res_type"] = std::format("{:08x}", r.res_class);
  const ClassEntry* c = nullptr;
  for (const ClassEntry& b : kBaseClasses) {
    if (b.tag == r.res_class) c = &b;
  }
  j["res_class"] = c ? c->name : "?";
  j["name"] = r.name;
  j["fields"] = r.fields;
  return j;
}

}  // namespace

const char* lib_name(Lib lib) { return info(lib).name; }

bool lib_parent(Lib lib, Lib& parent) {
  const LibInfo& i = info(lib);
  if (!i.has_parent) return false;
  parent = i.parent;
  return true;
}

bool lib_is(Lib lib, Lib base) {
  for (int guard = 0; guard < 16; ++guard) {
    if (lib == base) return true;
    Lib p;
    if (!lib_parent(lib, p)) return false;
    lib = p;
  }
  return false;
}

const ClassEntry* find_class(std::uint32_t t) {
  const auto& m = class_map();
  auto it = m.find(t);
  return it == m.end() ? nullptr : it->second;
}

const ClassEntry* find_class(std::string_view name) {
  for (const ClassEntry& c : kGameClasses) {
    if (name == c.name) return &c;
  }
  for (const ClassEntry& c : kBaseClasses) {
    if (name == c.name) return &c;
  }
  return nullptr;
}

std::span<const ClassEntry> game_classes() { return kGameClasses; }

const Ref* Node::image_ref() const {
  for (const Node& k : children) {
    if (k.lib == Lib::MResource2DInfo && k.ref) return &*k.ref;
  }
  return nullptr;
}

const Node* Document::find_image(std::string_view name) const {
  for (const Node* n : images) {
    if (n->dib && n->props.name && *n->props.name == name) return n;
  }
  return nullptr;
}

const Node* Document::find_resource_image(std::string_view name) const {
  for (const Node& coll : root->children) {
    if (coll.lib != Lib::MResourceCollection) continue;
    for (const Node& k : coll.children) {
      if (k.lib == Lib::MImage && k.dib && k.props.name && *k.props.name == name) return &k;
    }
  }
  return nullptr;
}

const Node* Document::find_image_list(std::string_view name) const {
  const Node* found = nullptr;
  auto walk = [&](auto&& self, const Node& n) -> void {
    if (found) return;
    if (n.lib == Lib::MResource2DList && n.props.name && *n.props.name == name) {
      found = &n;
      return;
    }
    if (n.is_control()) return;  // resources live under MResourceCollection
    for (const Node& k : n.children) self(self, k);
  };
  walk(walk, *root);
  return found;
}

const Font* Document::find_font(std::string_view name) const {
  for (const Node* n : fonts) {
    if (n->font && n->font->name == name) return &*n->font;
  }
  return nullptr;
}

std::vector<const Node*> Document::control_roots() const {
  std::vector<const Node*> r;
  for (const Node& k : root->children) {
    if (k.is_control()) r.push_back(&k);
  }
  return r;
}

bool parse(std::vector<std::uint8_t> data, std::string file_name, Document& out, std::string& error) {
  out = Document{};
  out.file_name = std::move(file_name);
  out.data = std::move(data);
  out.root = std::make_unique<Node>();
  Decoder dec(out.data, out);
  if (!dec.run(*out.root, error)) return false;
  collect(*out.root, out);
  // Exact coverage check: the consumed spans must tile the file with no gap and no overlap.
  auto spans = std::move(dec.spans);
  std::sort(spans.begin(), spans.end());
  std::size_t pos = 0;
  for (const auto& [off, n] : spans) {
    if (off < pos) out.span_overlap += pos - off;
    else if (off > pos) out.span_gaps += off - pos;
    pos = std::max(pos, off + n);
  }
  if (pos < out.data.size()) out.span_gaps += out.data.size() - pos;
  return true;
}

bool decode_bgra(const Document& doc, const Dib& dib, std::vector<std::uint8_t>& bgra, std::string& error) {
  const int w = dib.width, h = dib.height;
  if (w <= 0 || h <= 0 || dib.pixel_offset + dib.pixel_size > doc.data.size()) {
    error = std::format("bad DIB {}x{} at {}", w, h, dib.pixel_offset);
    return false;
  }
  if (dib.bpp != 32 && dib.bpp != 24 && dib.bpp != 16 && dib.bpp != 8) {
    error = std::format("unsupported DIB bpp {}", dib.bpp);
    return false;
  }
  if (dib.bpp == 8 && dib.palette_offset + static_cast<std::size_t>(dib.palette_count) * 4 > doc.data.size()) {
    error = "DIB palette out of range";
    return false;
  }
  bgra.assign(static_cast<std::size_t>(w) * h * 4, 0);
  const std::uint8_t* pix = doc.data.data() + dib.pixel_offset;
  const std::uint8_t* pal = doc.data.data() + dib.palette_offset;
  for (int y = 0; y < h; ++y) {
    const std::uint8_t* src = pix + static_cast<std::size_t>(h - 1 - y) * dib.stride;  // bottom-up rows
    std::uint8_t* o = bgra.data() + static_cast<std::size_t>(y) * w * 4;
    for (int x = 0; x < w; ++x, o += 4) {
      switch (dib.bpp) {
        case 32:
          std::memcpy(o, src + x * 4, 4);  // B,G,R,A straight alpha
          break;
        case 24:
          o[0] = src[x * 3];
          o[1] = src[x * 3 + 1];
          o[2] = src[x * 3 + 2];
          o[3] = 255;
          break;
        case 16: {
          const unsigned v = src[2 * x] | (src[2 * x + 1] << 8);
          o[2] = static_cast<std::uint8_t>(((v >> 11) & 31) * 255 / 31);
          o[1] = static_cast<std::uint8_t>(((v >> 5) & 63) * 255 / 63);
          o[0] = static_cast<std::uint8_t>((v & 31) * 255 / 31);
          o[3] = 255;
          break;
        }
        default: {
          const std::size_t i = src[x];
          if (static_cast<int>(i) < dib.palette_count) {
            o[0] = pal[i * 4];
            o[1] = pal[i * 4 + 1];
            o[2] = pal[i * 4 + 2];
          }
          o[3] = 255;
          break;
        }
      }
    }
  }
  return true;
}

nlohmann::ordered_json to_json(const Node& n) {
  nlohmann::ordered_json j;
  j["tag"] = std::format("{:08x}", n.tag);
  j["class"] = n.class_name;
  j["lib"] = lib_name(n.lib);
  j["offset"] = n.offset;
  j["size"] = n.size;
  if (n.font) {
    j["name"] = n.font->name;
    j["face"] = n.font->face;
    static const char* keys[] = {"height", "width", "weight", "charset", "italic"};
    for (std::size_t i = 0; i < n.font->values.size(); ++i) j[keys[i]] = n.font->values[i];
  }
  if (n.ref) {
    const nlohmann::ordered_json r = ref_json(*n.ref);
    for (auto it = r.begin(); it != r.end(); ++it) j[it.key()] = it.value();
  }
  const Props& p = n.props;
  if (p.name) j["name"] = *p.name;
  if (p.pos) j["pos"] = *p.pos;
  if (p.flags) j["flags"] = *p.flags;
  if (p.control_id) j["control_id"] = *p.control_id;
  if (p.rect) j["rect"] = *p.rect;
  if (p.line_color) j["line_color"] = *p.line_color;
  if (p.fill_color) j["fill_color"] = *p.fill_color;
  if (p.image2) j["image2"] = ref_json(*p.image2);
  if (p.progress_value) j["progress_value"] = *p.progress_value;
  if (p.button_ref1) j["button_ref1"] = ref_json(*p.button_ref1);
  if (p.button_ref2) j["button_ref2"] = ref_json(*p.button_ref2);
  if (p.repeat_ms) j["repeat_ms"] = *p.repeat_ms;
  if (p.text) j["text"] = *p.text;
  if (p.text_color) j["text_color"] = *p.text_color;
  if (p.caret_color) j["caret_color"] = *p.caret_color;
  if (p.limit) j["limit"] = *p.limit;
  if (p.font_name) j["font_name"] = *p.font_name;
  if (p.font) j["font"] = ref_json(*p.font);
  if (p.rows) j["rows"] = *p.rows;
  if (p.list_ref30) j["list_ref30"] = ref_json(*p.list_ref30);
  if (p.list_ref40) j["list_ref40"] = ref_json(*p.list_ref40);
  if (p.list_ref51) j["list_ref51"] = ref_json(*p.list_ref51);
  if (p.list_ref52) j["list_ref52"] = ref_json(*p.list_ref52);
  for (std::size_t i = 0; i < p.slices.size(); ++i) {
    if (p.slices[i]) j[std::format("slice{}", i)] = ref_json(*p.slices[i]);
  }
  if (p.wave_len) j["wave"] = {{"len", *p.wave_len}};
  if (n.dib) {
    const Dib& d = *n.dib;
    j["dib"] = {{"width", d.width},
                {"height", d.height},
                {"bpp", d.bpp},
                {"palette_count", d.palette_count},
                {"format", d.format},
                {"origin", {d.origin_x, d.origin_y}},
                {"u1c_default1000", d.u1c},
                {"flags", d.flags},
                {"colorkey", d.colorkey_hex},
                {"stride", d.stride}};
  }
  if (!n.children.empty()) {
    auto& c = j["children"] = nlohmann::ordered_json::array();
    for (const Node& k : n.children) c.push_back(to_json(k));
  }
  return j;
}

// ---------------------------------------------------------------- CPU composite

namespace {

struct Canvas {
  int w, h;
  std::vector<std::uint8_t>& rgba;
};

// Pillow ImagingAlphaComposite (libImaging/AlphaComposite.c), PRECISION_BITS 7, used by
// mpd_full.py's composite: the same integer maths gives bit-identical output.
void alpha_composite(Canvas& c, const std::vector<std::uint8_t>& bgra, int iw, int ih, int x0, int y0) {
  constexpr std::uint32_t P = 7;
  auto shiftdiv255 = [](std::uint32_t a) { return ((a >> 8) + a) >> 8; };
  for (int y = 0; y < ih; ++y) {
    const int cy = y0 + y;
    if (cy < 0 || cy >= c.h) continue;
    for (int x = 0; x < iw; ++x) {
      const int cx = x0 + x;
      if (cx < 0 || cx >= c.w) continue;
      const std::uint8_t* s = &bgra[(static_cast<std::size_t>(y) * iw + x) * 4];
      std::uint8_t* d = &c.rgba[(static_cast<std::size_t>(cy) * c.w + cx) * 4];
      const std::uint32_t sa = s[3];
      if (sa == 0) continue;
      const std::uint32_t blend = d[3] * (255 - sa);
      const std::uint32_t outa255 = sa * 255 + blend;
      const std::uint32_t coef1 = sa * 255 * 255 * (1u << P) / outa255;
      const std::uint32_t coef2 = 255 * (1u << P) - coef1;
      const std::uint32_t src_rgb[3] = {s[2], s[1], s[0]};
      for (int k = 0; k < 3; ++k) {
        const std::uint32_t tmp = src_rgb[k] * coef1 + d[k] * coef2;
        d[k] = static_cast<std::uint8_t>(shiftdiv255(tmp + (0x80u << P)) >> P);
      }
      d[3] = static_cast<std::uint8_t>(shiftdiv255(outa255 + 0x80));
    }
  }
}

// Pillow paste(im, box, mask=im) for images that start left of / above the canvas.
void paste_masked(Canvas& c, const std::vector<std::uint8_t>& bgra, int iw, int ih, int x0, int y0) {
  auto div255 = [](std::uint32_t v) {
    const std::uint32_t t = v + 128;
    return ((t >> 8) + t) >> 8;
  };
  for (int y = 0; y < ih; ++y) {
    const int cy = y0 + y;
    if (cy < 0 || cy >= c.h) continue;
    for (int x = 0; x < iw; ++x) {
      const int cx = x0 + x;
      if (cx < 0 || cx >= c.w) continue;
      const std::uint8_t* s = &bgra[(static_cast<std::size_t>(y) * iw + x) * 4];
      std::uint8_t* d = &c.rgba[(static_cast<std::size_t>(cy) * c.w + cx) * 4];
      const std::uint32_t m = s[3];
      const std::uint32_t src_rgba[4] = {s[2], s[1], s[0], s[3]};
      for (int k = 0; k < 4; ++k) d[k] = static_cast<std::uint8_t>(div255(d[k] * (255 - m) + src_rgba[k] * m));
    }
  }
}

bool is_button(Lib lib) { return lib == Lib::MButton || lib == Lib::MCheckButton || lib == Lib::MRadioButton; }

}  // namespace

bool composite(const Document& doc, const CompositeOptions& opt, std::vector<std::uint8_t>& rgba,
               std::vector<CompositeDraw>& drawn, std::string& error) {
  rgba.assign(static_cast<std::size_t>(opt.width) * opt.height * 4, 0);
  for (std::size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;
  Canvas canvas{opt.width, opt.height, rgba};
  std::unordered_map<std::string, std::vector<std::uint8_t>> cache;
  bool ok = true;

  auto state_for = [&](const std::string& name) -> std::string {
    for (const auto& [b, s] : opt.state_override) {
      if (b == name) return s;
    }
    return "Normal";
  };

  auto draw = [&](auto&& self, const Node& n, int ox, int oy, bool force_visible) -> void {
    if (!ok) return;
    if (!n.props.pos) {
      for (const Node& k : n.children) {
        if (k.lib != Lib::MResource2DInfo && k.lib != Lib::MImage) self(self, k, ox, oy, false);
      }
      return;
    }
    const std::uint32_t flags = n.props.flags.value_or(1);
    if (!force_visible && !(flags & 1)) return;
    const int x = ox + (*n.props.pos)[0];
    const int y = oy + (*n.props.pos)[1];
    if (const Ref* ref = n.image_ref()) {
      if (const Node* im = doc.find_image(ref->name)) {
        const Dib& dib = *im->dib;
        if (!(dib.width == 1 && dib.height == 1)) {
          auto it = cache.find(ref->name);
          if (it == cache.end()) {
            std::vector<std::uint8_t> px;
            if (!decode_bgra(doc, dib, px, error)) {
              ok = false;
              return;
            }
            it = cache.emplace(ref->name, std::move(px)).first;
          }
          if (x >= 0 && y >= 0) alpha_composite(canvas, it->second, dib.width, dib.height, x, y);
          else paste_masked(canvas, it->second, dib.width, dib.height, x, y);
          drawn.push_back({n.props.name.value_or(""), ref->name, x, y, dib.width, dib.height});
        }
      }
    }
    if (is_button(n.lib)) {
      const std::string want = state_for(n.props.name.value_or(""));
      // exactly one state child (drawn even when its own visible flag is clear), then the
      // children that are not statics
      for (const Node& k : n.children) {
        if (k.lib != Lib::MResource2DInfo && k.props.name && *k.props.name == want) self(self, k, x, y, true);
      }
      for (const Node& k : n.children) {
        if (k.lib == Lib::MResource2DInfo || k.lib == Lib::MStatic) continue;
        const bool is_state = k.props.name && *k.props.name == want;
        self(self, k, x, y, is_state);
      }
      return;
    }
    for (const Node& k : n.children) {
      if (k.lib != Lib::MResource2DInfo) self(self, k, x, y, false);
    }
  };
  draw(draw, *doc.root, 0, 0, false);
  return ok;
}

}  // namespace fc::assets::mpd
