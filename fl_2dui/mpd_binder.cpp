#include "fl_2dui/mpd_binder.h"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <map>

#include "engine/assets/vfs.h"
#include "engine/core/text.h"
#include "fl_2dui/panels/panel.h"

namespace fc::ui {

namespace mpd = assets::mpd;

namespace {
std::map<std::uint32_t, PanelFactory>& panel_registry() {
  static std::map<std::uint32_t, PanelFactory> r;
  return r;
}
std::map<std::uint32_t, ControlFactory>& control_registry() {
  static std::map<std::uint32_t, ControlFactory> r;
  return r;
}

Control* hit_in(Control& c, Point pt) {
  if (!c.visible()) return nullptr;
  if (c.interactive()) {
    // L9: a tracking scrollbar's arrows and thumb come first; FIX3: so do a cell panel's buttons.
    if (dynamic_cast<ScrollBar*>(&c) || c.hit_children_first()) {
      const auto& kids = c.children();
      for (auto it = kids.rbegin(); it != kids.rend(); ++it) {
        if (Control* r = hit_in(**it, pt)) return r;
      }
    }
    return c.screen_rect().contains(pt.x, pt.y) ? &c : nullptr;
  }
  const auto& kids = c.children();
  for (auto it = kids.rbegin(); it != kids.rend(); ++it) {
    if (Control* r = hit_in(**it, pt)) return r;
  }
  return nullptr;
}

bool panel_covers(Control& c, Point pt) {
  if (!c.visible()) return false;
  if (dynamic_cast<Panel*>(&c) && c.screen_rect().contains(pt.x, pt.y)) return true;
  for (auto& k : c.children()) {
    if (panel_covers(*k, pt)) return true;
  }
  return false;
}
}  // namespace

void register_panel(std::uint32_t tag, PanelFactory factory) { panel_registry()[tag] = std::move(factory); }
std::vector<std::uint32_t> registered_panel_tags() {
  std::vector<std::uint32_t> out;
  for (const auto& [tag, f] : panel_registry()) out.push_back(tag);
  return out;
}
void register_control(std::uint32_t tag, ControlFactory factory) { control_registry()[tag] = std::move(factory); }

Page::Page(std::shared_ptr<const mpd::Document> doc, UiServices services)
    : doc_(std::move(doc)), services_(std::move(services)) {
  for (const mpd::Node* n : doc_->control_roots()) roots_.push_back(build(*n));
}

Page::~Page() {
  capture_ = nullptr;
  focus_ = nullptr;
  roots_.clear();
}

std::unique_ptr<Page> Page::load(const assets::Vfs& vfs, std::string_view file, UiServices services,
                                 std::string& error) {
  std::vector<std::uint8_t> data;
  const std::string rel = std::format("Models/Menu/{}", file);
  if (!vfs.read_loose(rel, data, error)) return nullptr;
  auto doc = std::make_shared<mpd::Document>();
  if (!mpd::parse(std::move(data), std::string(file), *doc, error)) return nullptr;
  return std::make_unique<Page>(std::move(doc), std::move(services));
}

std::unique_ptr<Control> Page::build(const mpd::Node& n) {
  std::unique_ptr<Control> c;
  if (n.cls && n.cls->panel) {
    auto& reg = panel_registry();
    auto it = reg.find(n.tag);
    if (it != reg.end()) c = it->second(*this, n);
    else c = std::make_unique<Panel>(*this, n);
  } else if (auto it = control_registry().find(n.tag); it != control_registry().end()) {
    c = it->second(*this, n);  // a registered game control class (HUD: chat list boxes)
  }
  if (!c) {  // L1c: a registered factory may decline (nullptr) and leave the library class
    switch (n.lib) {
      case mpd::Lib::MProgressBar: c = std::make_unique<ProgressBar>(*this, n); break;
      case mpd::Lib::MButton: c = std::make_unique<Button>(*this, n); break;
      case mpd::Lib::MCheckButton: c = std::make_unique<CheckButton>(*this, n); break;
      case mpd::Lib::MRadioButton: c = std::make_unique<RadioButton>(*this, n); break;
      case mpd::Lib::MEditBox: c = std::make_unique<EditBox>(*this, n); break;
      case mpd::Lib::MListBox: c = std::make_unique<ListBox>(*this, n); break;
      case mpd::Lib::MScrollBar: c = std::make_unique<ScrollBar>(*this, n); break;
      default: c = std::make_unique<Static>(*this, n); break;  // MStatic, MFrame, MComboBox, MFrame2
    }
  }
  for (const mpd::Node& k : n.children) {
    if (k.is_control()) c->add_child(build(k));
  }
  if (auto* b = dynamic_cast<Button*>(c.get())) b->bind_states();
  return c;
}

Control* Page::find_by_tag(std::uint32_t tag) const {
  for (auto& r : roots_) {
    if (Control* c = r->find_by_tag(tag)) return c;
  }
  return nullptr;
}

Control* Page::find_by_name(std::string_view name) const {
  for (auto& r : roots_) {
    if (Control* c = r->find_by_name(name)) return c;
  }
  return nullptr;
}

Control* Page::find_by_id(std::uint32_t id) const {
  for (auto& r : roots_) {
    if (r->control_id() == id) return r.get();
    if (Control* c = r->find_by_id(id)) return c;
  }
  return nullptr;
}

Panel* Page::find_panel(std::uint32_t tag) const {
  for (auto& r : roots_) {
    if (Panel* p = frame_root::find(*r, tag)) return p;
  }
  return nullptr;
}

void Page::for_each(const std::function<void(Control&)>& f) const {
  auto walk = [&](auto&& self, Control& c) -> void {
    f(c);
    for (auto& k : c.children()) self(self, *k);
  };
  for (auto& r : roots_) walk(walk, *r);
}

UiImage* Page::image(std::string_view name) {
  const std::string key(name);
  auto it = images_.find(key);
  if (it != images_.end()) return it->second.get();
  const mpd::Node* n = doc_->find_resource_image(name);
  if (!n) return nullptr;
  auto img = std::make_unique<UiImage>();
  img->node = n;
  img->name = key;
  img->width = n->dib->width;
  img->height = n->dib->height;
  return images_.emplace(key, std::move(img)).first->second.get();
}

// MResource2DInfo: [timer, frame_count, frame_index, refresh]; an MResource2DList reference
// draws one of the list's MImage frames (refreshes count and index).
ImageRef Page::make_image_ref(const mpd::Ref& ref) {
  ImageRef r;
  r.name = ref.name;
  if (ref.fields.size() > 2) r.frame = ref.fields[2];
  if (ref.res_class == mpd::tag::MResource2DList) {
    if (const mpd::Node* list = doc_->find_image_list(ref.name)) {
      int i = 0;
      for (const mpd::Node& k : list->children) {
        if (k.lib != mpd::Lib::MImage || !k.dib) continue;
        const std::string key = std::format("{}#{}", ref.name, i++);
        auto it = images_.find(key);
        if (it == images_.end()) {
          auto img = std::make_unique<UiImage>();
          img->node = &k;
          img->name = k.props.name.value_or(key);
          img->width = k.dib->width;
          img->height = k.dib->height;
          it = images_.emplace(key, std::move(img)).first;
        }
        r.frames.push_back(it->second.get());
      }
    }
  } else if (UiImage* img = image(ref.name)) {
    r.frames.push_back(img);
  }
  return r;
}

bool Page::ensure_texture(UiImage& img) {
  if (img.texture.valid()) return true;
  if (img.tried || !services_.device) return false;
  img.tried = true;
  std::vector<std::uint8_t> bgra;
  std::string err;
  if (!mpd::decode_bgra(*doc_, *img.node->dib, bgra, err)) return false;
  render::TextureDesc d;
  d.width = img.width;
  d.height = img.height;
  return img.texture.create(services_.device, d, bgra.data(), img.width * 4, err);
}

GdiFont* Page::font(std::string_view mpd_font_name) {
  if (!services_.fonts) return nullptr;
  const mpd::Font* f = doc_->find_font(mpd_font_name);
  if (!f) return nullptr;
  FontDesc d;
  d.face = text::utf8_to_wide(f->face);
  d.height = std::abs(f->height());  // Height = abs(height)
  d.width = f->width();
  d.weight = f->weight();
  d.italic = (f->italic() & 1) != 0;
  d.charset = f->charset() != 0 ? f->charset() : 1;  // 0 -> DEFAULT_CHARSET
  return services_.fonts->get(d);
}

GdiFont* Page::default_font() {
  if (!services_.fonts) return nullptr;
  return services_.fonts->get(FontDesc{});
}

void Page::set_focus(Control* c) {
  if (focus_ == c) return;
  Control* old = focus_;
  focus_ = c;
  if (old) old->on_focus(false);
  if (c) c->on_focus(true);
}

void Page::forget(Control* c) {
  if (capture_ == c) capture_ = nullptr;
  if (focus_ == c) focus_ = nullptr;
  if (hover_ == c) hover_ = nullptr;
}

Control* Page::hit(Point pt) const {
  if (!shown) return nullptr;
  for (auto it = roots_.rbegin(); it != roots_.rend(); ++it) {
    if (Control* c = hit_in(**it, pt)) return c;
  }
  return nullptr;
}

bool Page::covers(Point pt) const {
  if (!shown) return false;
  if (hit(pt)) return true;
  for (auto& r : roots_) {
    if (panel_covers(*r, pt)) return true;
  }
  return false;
}

bool Page::mouse_move(Point pt, int buttons) {
  Control* t = capture_ ? capture_ : hit(pt);
  // L1c: the control the cursor left also gets the move (a clicked button stays "Over" after
  // its release, which drops the capture; it goes back to Normal when the cursor leaves it).
  if (hover_ && hover_ != t) hover_->on_mouse_move(pt, buttons);
  hover_ = t;
  if (t) t->on_mouse_move(pt, buttons);
  return covers(pt);
}

bool Page::lbutton_down(Point pt) {
  Control* t = capture_ ? capture_ : hit(pt);
  if (t) t->on_lbutton_down(pt);
  return t != nullptr || covers(pt);
}

bool Page::lbutton_up(Point pt) {
  Control* t = capture_ ? capture_ : hit(pt);
  if (t) t->on_lbutton_up(pt);
  return t != nullptr || covers(pt);
}

bool Page::rbutton_down(Point pt) {
  Control* t = capture_ ? capture_ : hit(pt);
  if (t) t->on_rbutton_down(pt);
  return t != nullptr || covers(pt);
}

bool Page::key_down(int vk) {
  if (!focus_ || !focus_->visible_on_screen()) return false;
  focus_->on_key_down(vk);
  return true;
}

bool Page::char_input(wchar_t c) {
  if (!focus_ || !focus_->visible_on_screen()) return false;
  focus_->on_char(c);
  return true;
}

void Page::update(float dt) {
  for (auto& r : roots_) r->update(dt);
}

void Page::draw(UiRenderer& r) {
  if (!shown) return;
  for (auto& root : roots_) root->apply_raises();
  for (auto& root : roots_) root->draw(r, 0, 0);
}

void Page::notify(Control& src, std::uint32_t event) {
  if (services_.observer) services_.observer(src, event);
}

// ---------------------------------------------------------------- Panel / FLCFrameRoot

void Panel::on_child_event(Control& src, std::uint32_t event) {
  if (!handle(src, event)) Control::on_child_event(src, event);
}

void Panel::update(float dt) {
  tick(dt);
  Control::update(dt);
}

namespace frame_root {

void hide_all(Control& root) {
  for (auto& c : root.children()) {
    if (auto* p = dynamic_cast<Panel*>(c.get())) p->set_visible(false);
  }
}

void init_all(Control& root) {
  for (auto& c : root.children()) {
    if (auto* p = dynamic_cast<Panel*>(c.get())) p->on_init();
  }
}

Panel* find(Control& root, std::uint32_t tag) {
  for (auto& c : root.children()) {
    if (c->tag() == tag) {
      if (auto* p = dynamic_cast<Panel*>(c.get())) return p;
    }
  }
  return nullptr;
}

Panel* show_at(Control& root, std::uint32_t tag, Point pos) {
  Panel* p = find(root, tag);
  if (!p) return nullptr;
  p->set_visible(true);
  p->on_show();
  if (p->shown == 0) {
    p->set_pos(pos.x, pos.y);
    p->shown = 1;
    p->raise_to_top();  // the first show goes on top
  }
  return p;
}

Point aligned_pos(int align, int w, int h, Point s) {
  switch (align) {
    case 0: return {(s.x >> 1) - (w >> 1), (s.y >> 1) - (h >> 1)};  // centred
    case 1: return {0, 0};
    case 2: return {s.x - w, 0};
    case 3: return {0, s.y - h};
    case 4: return {s.x - w, s.y - h};
    case 5: return {(s.x >> 2) - (w >> 1), (s.y >> 1) - (h >> 1)};
    case 6: return {s.x - w, (s.y >> 1) - (h >> 1)};
    case 8: return {(s.x >> 1) - (w >> 1), 0};
    default: return {0, 0};
  }
}

Panel* show_aligned(Control& root, std::uint32_t tag, int align, Point screen) {
  Panel* p = find(root, tag);
  if (!p) return nullptr;
  p->set_visible(true);
  p->on_show();
  if (p->shown != 0) return p;
  const Point pos = aligned_pos(align, p->width(), p->height(), screen);
  p->set_pos(pos.x, pos.y);
  p->shown = 1;
  p->raise_to_top();
  return p;
}

Panel* hide(Control& root, std::uint32_t tag) {
  Panel* p = find(root, tag);
  if (!p) return nullptr;
  p->set_visible(false);
  p->shown = 0;
  return p;
}

}  // namespace frame_root

}  // namespace fc::ui
