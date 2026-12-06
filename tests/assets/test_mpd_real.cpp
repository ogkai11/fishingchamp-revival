// A5 acceptance on the REAL install (label "assets": fails, never skips, without the game).
// Byte-for-byte parity with the reference decoder is tests/assets/mpd_parity.py.
#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "engine/assets/mpd.h"
#include "engine/core/config.h"
#include "engine/core/paths.h"
#include "engine/core/text.h"

namespace mpd = fc::assets::mpd;

namespace {

std::filesystem::path menu_dir() {
  return fc::config::resolve_game_dir(std::nullopt, fc::paths::exe_dir()).path / L"Models" / L"Menu";
}

const mpd::Document& load(const std::string& name) {
  static std::map<std::string, std::unique_ptr<mpd::Document>> cache;
  auto& slot = cache[name];
  if (!slot) {
    const auto path = menu_dir() / fc::text::utf8_to_wide(name);
    std::ifstream f(path, std::ios::binary);
    INFO("open " << fc::text::wide_to_utf8(path.wstring()));
    REQUIRE(f);
    std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    slot = std::make_unique<mpd::Document>();
    std::string err;
    INFO(err);
    REQUIRE(mpd::parse(std::move(data), name, *slot, err));
  }
  return *slot;
}

void walk(const mpd::Node& n, const std::function<void(const mpd::Node&)>& f) {
  f(n);
  for (const mpd::Node& k : n.children) walk(k, f);
}

const mpd::Node* find_by_tag(const mpd::Node& n, std::uint32_t tag) {
  if (n.tag == tag) return &n;
  for (const mpd::Node& k : n.children) {
    if (const mpd::Node* r = find_by_tag(k, tag)) return r;
  }
  return nullptr;
}

}  // namespace

TEST_CASE("assets.mpd_all_26_decode_fully", "[assets][mpd]") {
  std::vector<std::string> names;
  for (const auto& e : std::filesystem::directory_iterator(menu_dir())) {
    std::wstring ext = e.path().extension().wstring();
    if (_wcsicmp(ext.c_str(), L".mpd") == 0) names.push_back(fc::text::wide_to_utf8(e.path().filename().wstring()));
  }
  REQUIRE(names.size() == 26);
  std::size_t images = 0;
  for (const std::string& n : names) {
    const mpd::Document& d = load(n);
    INFO(n << ": known " << d.known_bytes << " of " << d.data.size() << ", unknown " << d.unknown.size()
            << ", gaps " << d.span_gaps << ", overlap " << d.span_overlap);
    CHECK(d.fully_known());
    images += d.images.size();
    // every image decodes (32 bpp BGRA or 24 bpp, A5 report §3)
    for (const mpd::Node* im : d.images) {
      REQUIRE(im->dib);
      CHECK((im->dib->bpp == 32 || im->dib->bpp == 24));
    }
  }
  CHECK(images == 1532);
}

TEST_CASE("assets.mpd_mapselect_tree", "[assets][mpd]") {
  const mpd::Document& d = load("MapSelect.mpd");
  CHECK(d.images.size() == 45);
  const mpd::Node* frame = find_by_tag(*d.root, 0x02082201);  // FlCServerFrame
  REQUIRE(frame);
  CHECK(frame->class_name == "FlCServerFrame");
  std::set<std::uint32_t> tiles;
  std::map<std::string, std::uint32_t> buttons;
  walk(*frame, [&](const mpd::Node& n) {
    if (n.lib == mpd::Lib::MRadioButton) tiles.insert(n.props.control_id.value_or(0));
    if (n.lib == mpd::Lib::MButton) buttons[n.props.name.value_or("")] = n.props.control_id.value_or(0);
  });
  CHECK(tiles == std::set<std::uint32_t>{1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11});
  REQUIRE(buttons.contains("Ready"));
  REQUIRE(buttons.contains("Menu"));
  CHECK(buttons["Menu"] == 32);
  // a tile: Tournament = control 11 at (376,367), three state statics with their images
  const mpd::Node* tour = nullptr;
  walk(*frame, [&](const mpd::Node& n) {
    if (n.props.name && *n.props.name == "Tournament") tour = &n;
  });
  REQUIRE(tour);
  CHECK(tour->props.control_id == 11u);
  CHECK(tour->props.pos == std::array<std::int32_t, 2>{376, 367});
  std::map<std::string, std::string> state_images;
  for (const mpd::Node& k : tour->children) {
    if (k.props.name && k.image_ref()) state_images[*k.props.name] = k.image_ref()->name;
  }
  CHECK(state_images["Normal"] == "M_Tournament_N");
  CHECK(state_images["Over"] == "M_Tournament_O");
  CHECK(state_images["Push"] == "M_Tournament_P");
  // the images it names exist and decode (ServerBG is the 1024x768 background)
  const mpd::Node* bg = d.find_image("ServerBG");
  REQUIRE(bg);
  CHECK(bg->dib->width == 1024);
  CHECK(bg->dib->height == 768);
  std::vector<std::uint8_t> px;
  std::string err;
  CHECK(mpd::decode_bgra(d, *bg->dib, px, err));
  CHECK(px.size() == 1024u * 768u * 4u);
}

TEST_CASE("assets.mpd_game_controls_present", "[assets][mpd]") {
  // The panels the game looks up, by class tag (the game finds panels by class, then children
  // by ControlID): plan probes first.
  CHECK(find_by_tag(*load("CharCreate.mpd").root, mpd::find_class("FlCCharacterCreateChoice")->tag));
  CHECK(find_by_tag(*load("GameInUI.mpd").root, mpd::find_class("FlCInventory")->tag));
  CHECK(find_by_tag(*load("GameInUI.mpd").root, mpd::find_class("FlCMainPannel")->tag));
  CHECK(find_by_tag(*load("Common.mpd").root, 0x02089000));  // FlCErrMsgBoxOne_Common (box 0x2089000)

  // Every game class the exe registers is used by some shipped file, except FlCLoginList
  // (0x02081000: no login screen ships as .mpd; A5 report §0).
  std::set<std::uint32_t> used;
  for (const auto& e : std::filesystem::directory_iterator(menu_dir())) {
    const std::string n = fc::text::wide_to_utf8(e.path().filename().wstring());
    walk(*load(n).root, [&](const mpd::Node& node) { used.insert(node.tag); });
  }
  std::vector<std::string> missing;
  for (const mpd::ClassEntry& c : mpd::game_classes()) {
    if (!used.contains(c.tag)) missing.push_back(c.name);
  }
  CHECK(mpd::game_classes().size() == 185);
  CHECK(missing == std::vector<std::string>{"FlCLoginList"});
}

TEST_CASE("assets.mpd_fonts_and_edit_props", "[assets][mpd]") {
  const mpd::Document& d = load("Common.mpd");
  const mpd::Node* box = find_by_tag(*d.root, 0x02089000);
  REQUIRE(box);
  CHECK(box->props.rect == std::array<std::int32_t, 4>{0, 0, 281, 194});
  const mpd::Node* edit = nullptr;
  walk(*box, [&](const mpd::Node& n) {
    if (n.lib == mpd::Lib::MEditBox) edit = &n;
  });
  REQUIRE(edit);
  CHECK(edit->props.control_id == 1u);
  CHECK(edit->props.flags == 0x1260001u);  // visible, ReadOnly, Multiline, centre (0x200000), AutoHScroll
  CHECK(edit->props.text_color == 0xFF000000u);
  REQUIRE(edit->props.font);
  CHECK(edit->props.font->name == "Tahoma13");
  const mpd::Font* f = d.find_font("Tahoma13");
  REQUIRE(f);
  CHECK(f->face == "Tahoma");
  CHECK(f->height() == -13);
}
