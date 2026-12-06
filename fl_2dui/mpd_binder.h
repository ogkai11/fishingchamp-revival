// MPD binder: builds live controls from an MPD document (the original MPage
// loaded into one of FL2DUI's five page slots).
//
// Each control node of the file becomes a Control of its library class; game classes that
// derive from FLCFrameCommon become Panels (the registered panel class for that tag, or a
// generic Panel). Images are uploaded to textures on first use. Lookup follows the game:
// panels by CLASS TAG (FLCFrameRoot), children by ControlID; names are
// optional metadata (scenarios and tools may use them).
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "engine/assets/mpd.h"
#include "engine/render/texture.h"
#include "fl_2dui/text_renderer.h"
#include "fl_2dui/widgets/control.h"

namespace fc::assets {
class Vfs;
}

namespace fc::ui {

class Panel;
class UiRoot;

// One embedded image (MImage) and its texture (uploaded on first draw).
struct UiImage {
  const assets::mpd::Node* node = nullptr;
  std::string name;
  int width = 0, height = 0;
  render::Texture texture;
  bool tried = false;
};

// What controls need from the outside.
struct UiServices {
  ID3D11Device* device = nullptr;
  FontCache* fonts = nullptr;
  UiRoot* root = nullptr;  // FL2DUI (broadcasts, state requests); may be null in tests
  std::function<Point()> cursor;                                 // window cursor (hover at draw time)
  std::function<void(Control&, std::uint32_t)> observer;         // every fired event (logs, tests)
};

using PanelFactory = std::function<std::unique_ptr<Panel>(Page&, const assets::mpd::Node&)>;
// Registers the panel class for a game class tag (the factory).
void register_panel(std::uint32_t tag, PanelFactory factory);
// The tags with a registered panel class (FIX2: the system-menu sweep and its unit test).
std::vector<std::uint32_t> registered_panel_tags();
// Same for game classes that are not panels (e.g. the chat list boxes FlCChatListBox6, an
// MListBox subclass with its own cell text/colour). Checked before the library
// class switch; unregistered tags build their library class.
using ControlFactory = std::function<std::unique_ptr<Control>(Page&, const assets::mpd::Node&)>;
void register_control(std::uint32_t tag, ControlFactory factory);

class Page {
 public:
  Page(std::shared_ptr<const assets::mpd::Document> doc, UiServices services);
  ~Page();
  Page(const Page&) = delete;
  Page& operator=(const Page&) = delete;

  // Reads Models\Menu\<file> (case-insensitive) through the VFS and builds the page.
  static std::unique_ptr<Page> load(const assets::Vfs& vfs, std::string_view file, UiServices services,
                                    std::string& error);

  const assets::mpd::Document& doc() const { return *doc_; }
  const std::string& file_name() const { return doc_->file_name; }
  const UiServices& services() const { return services_; }
  UiRoot* ui_root() const { return services_.root; }

  // The control roots (one MFrame per shipped file: the FLCFrameRoot).
  const std::vector<std::unique_ptr<Control>>& roots() const { return roots_; }
  Control* root() const { return roots_.empty() ? nullptr : roots_.front().get(); }

  // --- lookup across the page
  Control* find_by_tag(std::uint32_t tag) const;
  Control* find_by_name(std::string_view name) const;
  Control* find_by_id(std::uint32_t id) const;
  Panel* find_panel(std::uint32_t tag) const;   // a panel among the roots' direct children
  void for_each(const std::function<void(Control&)>& f) const;

  // --- resources
  UiImage* image(std::string_view name);
  ImageRef make_image_ref(const assets::mpd::Ref& ref);
  bool ensure_texture(UiImage& img);
  GdiFont* font(std::string_view mpd_font_name);
  GdiFont* default_font();  // Tahoma 13 (the font every shipped file defines)

  // --- input state (MPage capture / focus)
  Control* capture() const { return capture_; }
  void set_capture(Control* c) { capture_ = c; }
  void release_capture(Control* c) { if (capture_ == c) capture_ = nullptr; }
  Control* focus() const { return focus_; }
  void set_focus(Control* c);
  Point cursor() const { return services_.cursor ? services_.cursor() : Point{-1, -1}; }

  // Mouse/keyboard dispatch (window-message style). True when a visible control of this page
  // is under the point (the UI consumed it).
  bool mouse_move(Point pt, int buttons);
  bool lbutton_down(Point pt);
  bool lbutton_up(Point pt);
  bool rbutton_down(Point pt);
  bool key_down(int vk);
  bool char_input(wchar_t c);
  // The topmost interactive control under a point (buttons, edit/list boxes), or nullptr.
  Control* hit(Point pt) const;
  // A visible control (any kind) under the point.
  bool covers(Point pt) const;

  void update(float dt);
  void draw(UiRenderer& r);
  bool shown = true;

  // Called by Control::fire for every event (before the panels handle it).
  void notify(Control& src, std::uint32_t event);
  // An event that no panel handled reached the page.
  void on_unhandled_event(Control& src, std::uint32_t event) { (void)src; (void)event; }

  // Called when a control is destroyed (drops dangling capture/focus).
  void forget(Control* c);

 private:
  std::unique_ptr<Control> build(const assets::mpd::Node& node);

  std::shared_ptr<const assets::mpd::Document> doc_;
  UiServices services_;
  std::vector<std::unique_ptr<Control>> roots_;
  std::unordered_map<std::string, std::unique_ptr<UiImage>> images_;
  Control* capture_ = nullptr;
  Control* focus_ = nullptr;
  Control* hover_ = nullptr;  // L1c: the control the last mouse move went to
};

}  // namespace fc::ui
