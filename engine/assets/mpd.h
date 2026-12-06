// MPD screen files (Models\Menu\*.mpd): the "M" UI library archive format.
//
// Byte-level spec: SH\reports\A5_mpd_format.md; reference decoder SH\tools\mpd_full.py (this
// file is a port of it, checked by tests/assets/mpd_parity.py on all 26 files).
//
//   file  := chunk                        the file IS one MData chunk (tag 0x00100000)
//   chunk := u32 tag, u32 size (incl. the 8-byte header), payload[size - 8]
//
// Payload dispatch = the generic MObject::Load
//   1. tag is a registered class -> child object of that class
//   2. else the class' property reader knows it -> property (ReadChunk chain)
//   3. else (tag & 0xFFFF0000) is a class -> child object of that base class
//   4. else the chunk is skipped (logged as unknown; the shipped files have none).
// A reader that consumes less than its payload leaves an "unknown tail" (also none shipped).
// Raw-payload classes read fixed fields instead of chunks: MResource2DInfo
// MColumnText/MColumnImage, MDib, MFontDx.
//
// All integers are little-endian; strings are NUL-terminated cp949 (kept raw and as UTF-8).
// Everything is parsed field by field (never memcpy'd): the 40-byte MDib header contains
// garbage fields. Game code finds panels by CLASS TAG and their children by ControlID
// (property 0x02000040); names are optional metadata.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace fc::assets::mpd {

// Library classes (the classes the M library and MRenderDX9 register; A5 report §1, §3, §4).
enum class Lib : std::uint8_t {
  MObject, MData, MResource, MResourceCollection, MNodeCollection, MResourceSnd, MWave, MDib,
  MBase2D, MRectBaseVector, MRectObject, MControl,
  MStatic, MFrame, MProgressBar, MButton, MCheckButton, MRadioButton, MScrollBar, MComboBox,
  MEditBox, MASCIIFilter, MListBox, MFrame2,
  MResourceInfo, MResource2DInfo, MColumnInfo, MColumnImage, MColumnText,
  MResource2D, MImage, MImageList, MResource2DList, MFont, MFontDx, MToonTextureDx,
};
const char* lib_name(Lib lib);
// Library parent (MObject has none: returns false).
bool lib_parent(Lib lib, Lib& parent);
// True when `lib` is `base` or derives from it.
bool lib_is(Lib lib, Lib base);

// Class tags of the library classes.
namespace tag {
inline constexpr std::uint32_t MData = 0x00100000;
inline constexpr std::uint32_t MDib = 0x00000020;
inline constexpr std::uint32_t MResourceCollection = 0x01000100;
inline constexpr std::uint32_t MResource2DList = 0x01010100;
inline constexpr std::uint32_t MImage = 0x01010200;
inline constexpr std::uint32_t MFontDx = 0x01010300;
inline constexpr std::uint32_t MStatic = 0x02010000;
inline constexpr std::uint32_t MResource2DInfo = 0x02010040;
inline constexpr std::uint32_t MButton = 0x02020000;
inline constexpr std::uint32_t MCheckButton = 0x02020100;
inline constexpr std::uint32_t MRadioButton = 0x02020200;
inline constexpr std::uint32_t MScrollBar = 0x02030000;
inline constexpr std::uint32_t MProgressBar = 0x02040000;
inline constexpr std::uint32_t MComboBox = 0x02050000;
inline constexpr std::uint32_t MEditBox = 0x02060000;
inline constexpr std::uint32_t MListBox = 0x02070000;
inline constexpr std::uint32_t MFrame = 0x02080000;
inline constexpr std::uint32_t MFrame2 = 0x02090000;
}  // namespace tag

// One registered class: a library class, or a game class (FlC*/FLC*) registered by the exe.
struct ClassEntry {
  std::uint32_t tag = 0;
  const char* name = "";
  Lib lib = Lib::MObject;     // the library class it behaves as
  std::uint32_t info_va = 0;  // class-info static (0 for library classes)
  bool panel = false;         // derives from FLCFrameCommon
};
// Exact registered class for a tag (rule 1), or nullptr.
const ClassEntry* find_class(std::uint32_t tag);
// Game class by name (e.g. "FlCServerFrame"), or nullptr.
const ClassEntry* find_class(std::string_view name);
std::span<const ClassEntry> game_classes();

// A resource reference ("info" object, MResourceInfo base): u32 resource class,
// name, then up to 4 i32 (MResource2DInfo: [timer, frame_count, frame_index, refresh];
// MColumnInfo: [x, width, format, u]).
struct Ref {
  bool short_payload = false;    // fewer than 4 bytes: kept raw (mpd_full: {'raw': hex})
  std::vector<std::uint8_t> raw;
  std::uint32_t res_class = 0;
  std::string name_cp949;
  std::string name;              // UTF-8
  std::vector<std::int32_t> fields;
};

// MDib header (Load): width, height, bpp, palette count, format, origin, u1c, flags,
// colour key (garbage), palette, pixels (rows bottom-up, stride rounded to 4 bytes).
struct Dib {
  std::int32_t width = 0, height = 0, bpp = 0, palette_count = 0, format = 0;
  std::int32_t origin_x = 0, origin_y = 0, u1c = 0;
  std::uint32_t flags = 0;
  std::string colorkey_hex;     // the first bpp/8 bytes of the colour-key buffer (garbage)
  std::size_t stride = 0;
  std::size_t palette_offset = 0;  // file offsets
  std::size_t pixel_offset = 0;
  std::size_t pixel_size = 0;
};

// MFontDx: name, face, then up to 5 i32 guarded by the size:
// height (negative = character height), width, weight, charset (0 -> DEFAULT_CHARSET), italic.
struct Font {
  std::string name, face;       // UTF-8
  std::vector<std::int32_t> values;
  std::int32_t height() const { return values.size() > 0 ? values[0] : 0; }
  std::int32_t width() const { return values.size() > 1 ? values[1] : 0; }
  std::int32_t weight() const { return values.size() > 2 ? values[2] : 0; }
  std::int32_t charset() const { return values.size() > 3 ? values[3] : 0; }
  std::int32_t italic() const { return values.size() > 4 ? values[4] : 0; }
};

// Properties read by the ReadChunk handlers (all optional; A5 report §4).
struct Props {
  std::optional<std::string> name;           // 0x00000010 (UTF-8; name_cp949 keeps the bytes)
  std::string name_cp949;
  std::optional<std::array<std::int32_t, 2>> pos;   // 0x02000020 parent-relative
  std::optional<std::uint32_t> flags;        // 0x02000010
  std::optional<std::uint32_t> control_id;   // 0x02000040
  std::optional<std::array<std::int32_t, 4>> rect;  // 0x02000030
  std::optional<std::uint32_t> line_color;   // 0x02000031
  std::optional<std::uint32_t> fill_color;   // 0x02000032
  std::optional<Ref> image2;                 // 0x02010010 (MStatic)
  std::optional<std::uint32_t> progress_value;  // 0x02040010 (MProgressBar)
  std::optional<Ref> button_ref1, button_ref2;  // 0x02020010 / 0x02020020 (MButton)
  std::optional<std::uint32_t> repeat_ms;    // 0x02020030
  std::optional<std::string> text;           // 0x02060010 (MEditBox, UTF-8)
  std::string text_cp949;
  std::optional<std::uint32_t> text_color, caret_color, limit;  // 0x02060020/30/40
  std::optional<std::string> font_name;      // 0x02060050
  std::optional<Ref> font;                   // 0x02060060
  std::optional<std::array<std::int32_t, 2>> rows;  // 0x02070020 [row_count, row_height]
  std::optional<Ref> list_ref30, list_ref40, list_ref51, list_ref52;
  std::array<std::optional<Ref>, 9> slices;  // 0x02090010 + i (MFrame2)
  std::optional<std::size_t> wave_len;       // 0x01030110 (MWave)
};

struct Node {
  std::uint32_t tag = 0;
  std::string class_name;       // registered name, or "<unregistered %08x as %s>"
  Lib lib = Lib::MObject;
  const ClassEntry* cls = nullptr;  // exact class (nullptr for rule-3 children)
  std::size_t offset = 0, size = 0;
  Props props;
  std::optional<Dib> dib;       // MDib, or an MImage's MDib child (moved up, like mpd_full)
  std::optional<Font> font;     // MFontDx
  std::optional<Ref> ref;       // MResource2DInfo / MColumnText / MColumnImage
  std::vector<Node> children;   // MImage: without its MDib child

  bool is_control() const { return lib_is(lib, Lib::MBase2D); }
  // The control's own image (its first MResource2DInfo child), or nullptr.
  const Ref* image_ref() const;
};

struct Unknown {
  std::size_t offset = 0, length = 0;
  std::string reason;
};

class Document {
 public:
  std::string file_name;
  std::vector<std::uint8_t> data;       // the whole file (pixels are read from it)
  std::unique_ptr<Node> root;           // the MData object
  std::vector<const Node*> images;      // MImage nodes in load-completion order (mpd_full)
  std::vector<const Node*> fonts;       // MFontDx nodes
  std::vector<Unknown> unknown;
  std::size_t known_bytes = 0;          // bytes consumed by known fields (headers included)
  std::size_t span_gaps = 0, span_overlap = 0;

  // First MImage with pixels of that name, frames of image lists included (the lookup of
  // mpd_full.py's composite; names are only unique per file).
  const Node* find_image(std::string_view name) const;
  // A resource image by name the way a control's reference resolves it: only the MImage
  // objects directly in the resource collection (frames inside an MResource2DList have their
  // own names, e.g. the digits "0".."9", and are reached through the list).
  const Node* find_resource_image(std::string_view name) const;
  // MResource2DList by name (its MImage children are the frames).
  const Node* find_image_list(std::string_view name) const;
  const Font* find_font(std::string_view name) const;
  // The control tree roots: MData children that are controls (one MFrame per shipped file).
  std::vector<const Node*> control_roots() const;
  // Every byte of the file is consumed by a known field.
  bool fully_known() const { return unknown.empty() && span_gaps == 0 && span_overlap == 0 && known_bytes == data.size(); }
};

// Parses a whole .mpd file. False + error for structural errors (bad chunk sizes, not MData).
bool parse(std::vector<std::uint8_t> data, std::string file_name, Document& out, std::string& error);

// Pixels of a DIB as B,G,R,A bytes, rows top-down (24 bpp -> alpha 255; 16 bpp as 5:6:5;
// 8 bpp through the palette).
bool decode_bgra(const Document& doc, const Dib& dib, std::vector<std::uint8_t>& bgra, std::string& error);

// The tree as JSON, in the exact shape of mpd_full.py --json (for the parity test).
nlohmann::ordered_json to_json(const Node& node);

// CPU composite of a screen (A5 report §6, mpd_full.py composite()): every visible control's
// image at parent origin + pos, native size, straight alpha over an opaque black canvas,
// children after parents in file order; buttons draw one state child ("Normal", or the
// override for that button's name). Result: RGBA rows top-down.
struct CompositeOptions {
  int width = 1024, height = 768;
  std::vector<std::pair<std::string, std::string>> state_override;  // button name -> state name
};
struct CompositeDraw {
  std::string control, image;
  int x = 0, y = 0, w = 0, h = 0;
};
bool composite(const Document& doc, const CompositeOptions& opt, std::vector<std::uint8_t>& rgba,
               std::vector<CompositeDraw>& drawn, std::string& error);

}  // namespace fc::assets::mpd
