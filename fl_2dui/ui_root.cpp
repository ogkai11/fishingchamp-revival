#include "fl_2dui/ui_root.h"

#include "fl_2dui/panels/options_panel.h"

#include <format>

#include "engine/assets/vfs.h"
#include "engine/core/text.h"
#include "engine/render/ffp_device.h"
#include "fl_data/game_data.h"
#include "fl_2dui/managers/game_in_control.h"
#include "fl_2dui/panels/aqua_panels.h"
#include "fl_2dui/panels/panel.h"
#include "fl_2dui/panels/album_panels.h"
#include "fl_2dui/panels/popup_panels.h"
#include "fl_2dui/panels/fish_viewer_panels.h"
#include "fl_2dui/panels/system_menu.h"

namespace fc::ui {

UiRoot::UiRoot() {
  exit_.box_mode_db56c0 = &own_box_mode_;
  exit_.pos_db5668 = own_pos_[0];
  exit_.pos_db54e0 = own_pos_[1];
  exit_.pos_db54c8 = own_pos_[2];
  exit_.popup_db5694 = &own_popup_up_;
}

UiRoot::~UiRoot() {
  // managers reference pages; drop them first, then the pages
  sub_ui_.reset();
  state_ui_.reset();
  common_.reset();
  bg_.reset();
  for (auto& p : pages_) p.reset();
}

void UiRoot::bind_exit_prompt(const ExitPromptRefs& refs) {
  if (refs.box_mode_db56c0) exit_.box_mode_db56c0 = refs.box_mode_db56c0;
  if (refs.pos_db5668) exit_.pos_db5668 = refs.pos_db5668;
  if (refs.pos_db54e0) exit_.pos_db54e0 = refs.pos_db54e0;
  if (refs.pos_db54c8) exit_.pos_db54c8 = refs.pos_db54c8;
  if (refs.popup_db5694) exit_.popup_db5694 = refs.popup_db5694;
}

Point UiRoot::exit_pos(std::uint32_t msg) const {
  const int* p = msg == 0x2089901 ? exit_.pos_db5668 : msg == 0x2089903 ? exit_.pos_db54e0 : exit_.pos_db54c8;
  return {p[0], p[1]};
}

void UiRoot::set_exit_pos(std::uint32_t msg, Point p) {
  int* d = msg == 0x2089901 ? exit_.pos_db5668 : msg == 0x2089903 ? exit_.pos_db54e0 : exit_.pos_db54c8;
  d[0] = p.x;
  d[1] = p.y;
}

UiServices UiRoot::services() {
  UiServices s;
  s.device = cfg_.device ? cfg_.device->d3d() : nullptr;
  s.fonts = fonts_.get();
  s.root = this;
  s.cursor = [this] { return cursor_; };
  s.observer = [this](Control& c, std::uint32_t ev) {
    EventRecord r;
    r.page = c.page().file_name();
    r.control = c.name().empty() ? c.class_name() : c.name();
    r.control_id = c.control_id();
    r.event = ev;
    logf(std::format("UI event 0x{:X} from {} (ControlID {}) in {}", ev, r.control, r.control_id, r.page));
    events_.push_back(std::move(r));
  };
  return s;
}

// FL2DUI create: the UI device, the "Arial" 15/600 font, the common
// manager (Init -> common.mpd), the background manager.
bool UiRoot::create(const Config& cfg, std::string& error) {
  cfg_ = cfg;
  if (!cfg_.vfs) {
    error = "UiRoot: no VFS";
    return false;
  }
  register_builtin_panels();
  register_game_in_panels();  // HUD: FlCGameSystemMenu lives in common.mpd
  register_aqua_panels();     // L1c: the FLCAqua_* panels (+ FlCAquaSystemMenu of common.mpd)
  register_options_panels();  // L9: FLCSoundOption (common.mpd)
  register_system_menu_panels();  // FIX2: FlCMapSystemMenu (common.mpd)
  register_popup_panels();        // FIX2: guide / help popups, FlCDurability
  register_album_panels();        // L11: character info, its balloon, the album, the fish menu
  register_fish_viewer_panels();  // FIX3: Fish viewer, fish card, fish manual
  if (cfg_.device) {
    fonts_ = std::make_unique<FontCache>(cfg_.device->d3d());
    renderer_ = std::make_unique<UiRenderer>(*cfg_.device);
    FontDesc arial;
    arial.face = L"Arial";
    arial.height = 15;
    arial.weight = 600;
    fonts_->get(arial);
  }
  bg_ = std::make_unique<BgControl>(*this);
  common_ = std::make_unique<CommonControl>(*this);
  if (!common_->init(error)) return false;
  created_ = true;
  return true;
}

Page* UiRoot::load_page(std::string_view file, int slot, std::string& error) {
  if (slot < 0 || slot >= kPageSlots) {
    error = std::format("bad page slot {}", slot);
    return nullptr;
  }
  auto page = Page::load(*cfg_.vfs, file, services(), error);
  if (!page) return nullptr;
  pages_[slot] = std::move(page);
  return pages_[slot].get();
}

void UiRoot::release_page(int slot) {
  if (slot >= 0 && slot < kPageSlots) pages_[slot].reset();
}

Page* UiRoot::page(int slot) const { return slot >= 0 && slot < kPageSlots ? pages_[slot].get() : nullptr; }

bool UiRoot::set_state_ui(std::unique_ptr<UiManager> m, std::string& error) {
  clear_state_ui();
  state_ui_ = std::move(m);
  if (!state_ui_->init(error)) {
    state_ui_.reset();
    return false;
  }
  return true;
}

void UiRoot::set_sub_ui(std::unique_ptr<UiManager> m) {
  if (sub_ui_) sub_ui_->release();
  sub_ui_ = std::move(m);
}

void UiRoot::clear_state_ui() {
  if (sub_ui_) {  // the sub UI lives as long as the in-game UI
    sub_ui_->release();
    sub_ui_.reset();
  }
  if (state_ui_) {
    state_ui_->release();
    state_ui_.reset();
  }
}

void UiRoot::broadcast(std::uint32_t msg, int a, int b, int c) {
  logf(std::format("UI message 0x{:07X} ({}, 0x{:X}, {})", msg, a, b, c));
  if (common_) common_->message(msg, a, b, c);
  if (state_ui_) state_ui_->message(msg, a, b, c);
  if (sub_ui_) sub_ui_->message(msg, a, b, c);
}

CharacterControl* UiRoot::character_ui() const { return dynamic_cast<CharacterControl*>(state_ui_.get()); }

void UiRoot::request_ui_state(int s) {
  if (s != ui_state_) ui_state_pending_ = s;  // only when it differs
}

void UiRoot::end_ui_state(int s) {
  if (ui_state_ != s) return;
  clear_state_ui();
  ui_state_prev_ = ui_state_;
  ui_state_ = 0;
  if (ui_state_pending_ == s) ui_state_pending_ = 0;
}

// UI state manager's switch (end of the old state, begin of the new one).
void UiRoot::switch_ui_state(int s) {
  ui_state_prev_ = ui_state_;
  ui_state_ = s;
  std::string err;
  switch (s) {
    case 2:  // new FLServerControl, Init
      if (!set_state_ui(std::make_unique<ServerControl>(*this), err)) logf("MapSelect.mpd Load Fail!: " + err);
      break;
    case 4: {
      if (!set_state_ui(std::make_unique<CharacterControl>(*this), err)) {
        logf("CharSelect.mpd Load Fail!: " + err);
        break;
      }
      static_cast<CharacterControl*>(state_ui_.get())->begin();
      break;
    }
    case 5:  // FLAquaControl (L1c); without the aquarium hook: no state UI
      if (aqua_factory) {
        if (!set_state_ui(aqua_factory(), err)) logf("AquaSelect.mpd Load Fail!: " + err);
      } else {
        clear_state_ui();
      }
      break;
    case 7:  // FLGameInControl (HUD); without the HUD hook: no state UI
      if (game_in_factory) {
        if (!set_state_ui(game_in_factory(), err)) logf("GameInUI.mpd Load Fail!!: " + err);
      } else {
        clear_state_ui();
      }
      break;
    default:  // later phases
      clear_state_ui();
      break;
  }
}

void UiRoot::update(float dt) {
  if (ui_state_pending_ != 0) {
    const int s = ui_state_pending_;
    ui_state_pending_ = 0;
    switch_ui_state(s);
  }
  if (bg_) bg_->update(dt);
  if (state_ui_) state_ui_->update(dt);
  if (sub_ui_) sub_ui_->update(dt);
  if (common_) common_->update(dt);
}

// order (background first): the sub UI before the state
// manager, so the HUD's frames draw over the quest windows and the portrait.
void UiRoot::render(UiRenderer& r) {
  r.begin();
  if (bg_) bg_->render(r);
  if (sub_ui_) sub_ui_->render(r);
  if (state_ui_) state_ui_->render(r);
  if (common_) common_->render(r);
  r.end();
}

void UiRoot::render() {
  if (renderer_) render(*renderer_);
}

// the background page draws with ZENABLE and ZWRITEENABLE off (render states 7
// and 0xE), so the proc's 3D drawing that follows is not hidden behind it.
void UiRoot::render_background() {
  if (!renderer_ || !bg_ || !bg_->loaded()) return;
  render::FfpDevice& d = renderer_->device();
  d.set_render_state(7, 0);    // D3DRS_ZENABLE
  d.set_render_state(0xE, 0);  // D3DRS_ZWRITEENABLE
  renderer_->begin();
  bg_->render(*renderer_);
  renderer_->end();
  d.set_render_state(7, 1);
  d.set_render_state(0xE, 1);
}

void UiRoot::render_foreground() {
  if (!renderer_) return;
  renderer_->begin();
  if (sub_ui_) sub_ui_->render(*renderer_);  // (Quest.mpd) first
  if (state_ui_) state_ui_->render(*renderer_);
  if (!placeholder_text.empty() && fonts_ && !state_ui_) {  // only while no state UI owns the screen
    // Not original: a one-line note while the in-game UI does not exist yet (G3).
    FontDesc d;
    d.face = L"Arial";
    d.height = 15;
    d.weight = 600;
    if (GdiFont* f = fonts_->get(d)) {
      const std::wstring t = text::utf8_to_wide(placeholder_text);
      const int w = f->width(t);
      const Rect clip{0, 0, cfg_.screen_w, cfg_.screen_h};
      f->draw(*renderer_, (cfg_.screen_w - w) / 2, cfg_.screen_h / 2 - 8, t, 0xFFFFFFFF, clip);
    }
  }
  if (common_) common_->render(*renderer_);
  renderer_->end();
}

// common first; a modal box blocks the rest.
bool UiRoot::input(const UiInput& in) {
  if (common_ && common_->input(in)) return true;
  if (common_ && common_->modal()) return true;
  if (sub_ui_ && sub_ui_->input(in)) return true;
  if (state_ui_ && state_ui_->input(in)) return true;
  return false;
}

void UiRoot::feed_frame_input(Point cursor, bool left_down, bool right_down) {
  const int buttons = (left_down ? 1 : 0) | (right_down ? 2 : 0);
  if (cursor.x != cursor_.x || cursor.y != cursor_.y) {
    cursor_ = cursor;
    input(UiInput{UiInput::Kind::MouseMove, cursor, buttons});
  }
  if (left_down != left_down_) {
    left_down_ = left_down;
    input(UiInput{left_down ? UiInput::Kind::LButtonDown : UiInput::Kind::LButtonUp, cursor, buttons});
  }
  if (right_down != right_down_) {
    right_down_ = right_down;
    if (right_down) input(UiInput{UiInput::Kind::RButtonDown, cursor, buttons});
  }
}

std::vector<Page*> UiRoot::drawn_pages() const {
  std::vector<Page*> out;
  auto add = [&](UiManager* m) {
    if (!m) return;
    for (Page* p : m->pages()) {
      if (p) out.push_back(p);
    }
  };
  add(bg_.get());
  add(state_ui_.get());
  add(sub_ui_.get());
  add(common_.get());
  return out;
}

Control* UiRoot::find_control(std::string_view name) const {
  std::string_view head = name;
  std::optional<std::uint32_t> id;
  if (const auto slash = name.find('/'); slash != std::string_view::npos) {
    head = name.substr(0, slash);
    try {
      id = static_cast<std::uint32_t>(std::stoul(std::string(name.substr(slash + 1)), nullptr, 0));
    } catch (...) {
      return nullptr;
    }
  }
  const auto pages = drawn_pages();
  Control* fallback = nullptr;
  for (auto it = pages.rbegin(); it != pages.rend(); ++it) {
    Control* found = nullptr;
    (*it)->for_each([&](Control& c) {
      if (found) return;
      if (c.name() != head && c.class_name() != head) return;
      Control* t = id ? c.find_by_id(*id) : &c;
      if (!t) return;
      if (t->visible_on_screen()) found = t;
      else if (!fallback) fallback = t;
    });
    if (found) return found;
  }
  return fallback;
}

// The `ui show` debug command (scenarios, fc_viewer): the same calls the state procs make.
bool UiRoot::show_screen(std::string_view screen, std::string& error) {
  std::string s(screen);
  if (s.size() > 4 && _stricmp(s.c_str() + s.size() - 4, ".mpd") == 0) s.resize(s.size() - 4);
  if (_stricmp(s.c_str(), "MapSelect") == 0) {
    // state 2 UI = the server manager.
    return set_state_ui(std::make_unique<ServerControl>(*this), error);
  }
  if (_stricmp(s.c_str(), "CharCreate") == 0 || _stricmp(s.c_str(), "CharSelect") == 0) {
    // character manager (CharSelect), CharSelBG; with no characters
    // (the sum over is 0) hide the CharSelect panels, open the create
    // page and switch the background to CharCreBG.
    if (!set_state_ui(std::make_unique<CharacterControl>(*this), error)) return false;
    if (!bg_->load(0x2080001, error)) return false;
    bg_->message(0x2080001, 2, 0, 0);
    if (_stricmp(s.c_str(), "CharCreate") == 0) {
      for (std::uint32_t id : {0x2082301u, 0x2082302u, 0x2082303u, 0x2082304u, 0x2082305u, 0x2082306u}) {
        broadcast(id, 1, 0, 0);
      }
      auto* ch = static_cast<CharacterControl*>(state_ui_.get());
      if (!ch->init_create(error)) return false;
      bg_->release();
      if (!bg_->load(0x2080002, error)) return false;
      bg_->message(0x2080002, 2, 0, 0);
    }
    return true;
  }
  // any other screen file: as stored (viewer mode)
  return set_state_ui(std::make_unique<GenericControl>(*this, s + ".mpd"), error);
}

std::string_view UiRoot::gamein_raw(int id) const {
  if (!cfg_.data || id < 0 || !cfg_.data->gamein.has(static_cast<std::size_t>(id))) return {};
  return cfg_.data->gamein.raw[static_cast<std::size_t>(id)];
}

std::string_view UiRoot::string_text(int id) const { return cfg_.data ? cfg_.data->strings.get(id) : std::string_view(); }

}  // namespace fc::ui
