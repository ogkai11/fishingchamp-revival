#include "fl_2dui/managers/managers.h"

#include <format>

#include "fl_2dui/front_game.h"
#include "fl_2dui/panels/common_panels.h"
#include "fl_2dui/panels/options_panel.h"
#include "fl_2dui/ui_root.h"

namespace fc::ui {

namespace {
constexpr int kVkEscape = 0x1B;

// Class tags used by the managers (registrations in SH/a5/classes_exe.json).
constexpr std::uint32_t kServerFrame = 0x2082201, kServerSysChat = 0x2082202, kServerWait = 0x2082203;
constexpr std::uint32_t kMsgBoxOne = 0x2089000, kMsgBoxTwo = 0x2089100;
constexpr std::uint32_t kMapSystemMenu = 0x2089901, kGameSystemMenu = 0x2089902, kAquaSystemMenu = 0x2089903;

// the player's level byte. No character exists on the create path before W2
// provides player data: 0.
int player_level() { return 0; }

void page_render(Page* p, UiRenderer& r) {
  if (p) p->draw(r);
}
}  // namespace

// ---------------------------------------------------------------- base

void UiManager::render(UiRenderer& r) {
  for (Page* p : pages()) page_render(p, r);
}

void UiManager::update(float dt) {
  for (Page* p : pages()) {
    if (p) p->update(dt);
  }
}

bool UiManager::input(const UiInput& in) {
  bool any = false;
  for (Page* p : pages()) any = dispatch(p, in) || any;
  return any;
}

// shape: WM_MOUSEMOVE / LBUTTONDOWN / LBUTTONUP / LBUTTONDBLCLK / RBUTTONDOWN go
// to the page's input interface, WM_KEYDOWN to.
bool UiManager::dispatch(Page* page, const UiInput& in) {
  if (!page) return false;
  switch (in.kind) {
    case UiInput::Kind::MouseMove: return page->mouse_move(in.pt, in.buttons);
    case UiInput::Kind::LButtonDown: return page->lbutton_down(in.pt);
    case UiInput::Kind::LButtonUp: return page->lbutton_up(in.pt);
    case UiInput::Kind::LButtonDblClk: return page->lbutton_down(in.pt);
    case UiInput::Kind::RButtonDown: return page->rbutton_down(in.pt);
    case UiInput::Kind::KeyDown: return page->key_down(in.vk);
    case UiInput::Kind::Char: return page->char_input(in.ch);
    default: return false;
  }
}

// ---------------------------------------------------------------- FLCommonControl

// page slot 2 <- common.mpd; root (hide all panels), (init all).
bool CommonControl::init(std::string& error) {
  page_ = root_.load_page("common.mpd", 2, error);
  if (!page_) {
    root_.logf("common.mpd New Data FAILED!: " + error);
    return false;
  }
  if (Control* r = page_->root()) {
    frame_root::hide_all(*r);
    frame_root::init_all(*r);
  }
  root_.logf("common.mpd Load OK!");
  return true;
}

void CommonControl::release() {
  if (popups_) popups_->release();
  root_.release_page(2);
  page_ = nullptr;
}

CommonPopups& CommonControl::popups() {
  if (!popups_) popups_ = std::make_unique<CommonPopups>(root_);
  return *popups_;
}

// The popup page draws above common.mpd's frames? The original renders (popup) after
// (draws both pages; order not traced, A-HUD-07): popups first, message boxes on top.
std::vector<Page*> CommonControl::pages() const {
  if (popups_ && popups_->page()) return {popups_->page(), page_};
  return {page_};
}

bool CommonControl::modal() const {
  if (!page_) return false;
  // L9: the options page is shown like the message boxes.
  if (auto* o = page_->find_panel(kOptionsFrame); o && o->visible() && options_modal_) return true;
  for (std::uint32_t tag : {kMsgBoxOne, kMsgBoxTwo}) {
    if (auto* box = dynamic_cast<MsgBoxPanel*>(page_->find_panel(tag)); box && box->visible() && box->modal()) {
      return true;
    }
  }
  return false;
}

// the pages' ticks; after the popup page's, releases it (FIX2: the
// close buttons of the LEVEL_GRADE_INFO / FishingOn_Help popups).
void CommonControl::update(float dt) {
  UiManager::update(dt);
  if (popups_ && popups_->take_release_request()) popups_->release();
}

bool CommonControl::input(const UiInput& in) {
  if (dispatch(page_, in)) return true;
  return popups_ && dispatch(popups_->page(), in);
}

// (the message-box, system-menu and options (L9) cases; the other common panels -
// durability 0x2083801, name change 0x2083802, shop boxes
// 0x2089200..0x2089500, guide 0x2089600 - belong to later phases and are logged only).
bool CommonControl::message(std::uint32_t msg, int a, int b, int c) {
  // first test: a == 0xFE (any msg), the page root's HideAll.
  // The system menus' leave actions send (0, 0xFE) (FIX2).
  if (a == 0xfe) {
    if (page_ && page_->root()) frame_root::hide_all(*page_->root());
    return true;
  }
  // HELP / HOTKEY / ... popups; LUI: the rename window (0x2083802) loads popup 6 itself
  if ((popups_ || msg == 0x2083802) && popups().message(msg, a, b, c)) return true;
  if (!page_ || !page_->root()) return false;
  Control& r = *page_->root();
  switch (msg) {
    case kMsgBoxOne:
    case kMsgBoxTwo: {
      if (a == 1) {
        if (auto* box = dynamic_cast<MsgBoxPanel*>(frame_root::find(r, msg)); box && box->visible()) {
          box->set_modal(false);  // panel sub-object
        }
        frame_root::hide(r, msg);
        return true;
      }
      if (a == 2) {
        // root (centre on the screen on the first show), then the panel goes
        // modal and takes the text id.
        auto* box = dynamic_cast<MsgBoxPanel*>(frame_root::show_aligned(r, msg, 0, root_.screen()));
        if (box) {
          box->set_modal(true);
          box->set_text_id(b);
        }
        return true;
      }
      return true;
    }
    case 0x2083801: {  // FlCDurability (FIX2): 1 hide, 2 show centred
      if (a == 1) frame_root::hide(r, msg);
      else if (a == 2) frame_root::show_aligned(r, msg, 0, root_.screen());
      return true;
    }
    case kOptionsFrame: {
      // case 0x2088100: 1 -> modal off, hide
      // 2 -> show centred (root align 0), then modal on.
      if (a == 1) {
        options_modal_ = false;
        frame_root::hide(r, msg);
      } else if (a == 2) {
        if (frame_root::show_aligned(r, msg, 0, root_.screen())) options_modal_ = true;
      }
      return true;
    }
    case kMapSystemMenu:
    case kGameSystemMenu:
    case kAquaSystemMenu: {
      if (a == 1) {
        root_.box_mode() = 0;
        frame_root::hide(r, msg);
        return true;
      }
      if (a == 2) {
        frame_root::show_at(r, msg, root_.exit_pos(msg));
        root_.box_mode() = 1;
        return true;
      }
      return true;
    }
    default:
      return true;
  }
}

// ---------------------------------------------------------------- FLServerControl (Map Select)

bool ServerControl::init(std::string& error) {
  root_.box_mode() = 0;
  page_ = root_.load_page("MapSelect.mpd", 3, error);
  if (!page_) {
    root_.logf("MapSelect.mpd Load Fail!: " + error);
    return false;
  }
  if (Control* r = page_->root()) {
    frame_root::hide_all(*r);
    frame_root::init_all(*r);
    message(kServerFrame, 2, 0, 0);
    message(kServerSysChat, 1, 0, 0);
    root_.broadcast(kMapSystemMenu, 1, 0, 0);
    if (Page* common = root_.common().page(); common && common->root()) frame_root::hide_all(*common->root());
  }
  root_.logf("MapSelect.mpd Load Success");
  return true;
}

void ServerControl::release() {
  if (!page_) return;
  root_.release_page(3);
  page_ = nullptr;
  root_.logf("MapSelect.mpd Release");
}

std::vector<Page*> ServerControl::pages() const { return {page_}; }

bool ServerControl::message(std::uint32_t msg, int a, int b, int c) {
  (void)b;
  (void)c;
  if (!page_ || !page_->root()) return true;
  Control& r = *page_->root();
  switch (msg) {
    case kServerFrame:
      if (a == 1) frame_root::hide(r, msg);
      else if (a == 2) frame_root::show_at(r, msg, {0, 0});
      break;
    case kServerSysChat:
      if (a == 1) frame_root::hide(r, msg);
      else if (a == 2) frame_root::show_at(r, msg, {0x14c, 0x17});
      break;
    case kServerWait:
      if (a == 1) frame_root::hide(r, msg);
      else if (a == 2) frame_root::show_aligned(r, msg, 0, root_.screen());
      break;
    default:
      break;
  }
  return true;
}

// mouse and key messages to the page; Escape released -> the exit prompt.
bool ServerControl::input(const UiInput& in) {
  if (in.kind == UiInput::Kind::KeyDown && in.vk == kVkEscape && page_) {
    // The original reacts to WM_KEYUP VK_ESCAPE; the app delivers key-down messages only, so
    // the down edge triggers it (deviation, see docs/ui.md).
    if (root_.box_mode() == 0) {
      root_.set_exit_pos(kMapSystemMenu, {0x2d, 0x1d5});
      root_.broadcast(kMapSystemMenu, 2, 0, 0);
    } else {
      root_.broadcast(kMapSystemMenu, 1, 0, 0);
    }
    return true;
  }
  return dispatch(page_, in);
}

// ---------------------------------------------------------------- FLBGControl

namespace {
const char* bg_file(std::uint32_t id) {
  switch (id) {
    case 0x2080001: return "CharSelBG.mpd";
    case 0x2080002: return "CharCreBG.mpd";
    case 0x2080003: return "AquaBG.mpd";
    case 0x2080004: return "ShopBG.mpd";
    default: return nullptr;
  }
}
}  // namespace

// page slot 0 <- the background file; root hide all + init all.
bool BgControl::load(std::uint32_t id, std::string& error) {
  const char* f = bg_file(id);
  if (!f) {
    error = std::format("no background 0x{:X}", id);
    return false;
  }
  page_ = root_.load_page(f, 0, error);
  if (!page_) return false;
  file_ = f;
  if (Control* r = page_->root()) {
    frame_root::hide_all(*r);
    frame_root::init_all(*r);
  }
  root_.logf(std::format("{} Load OK!!", f));  // "%s Load OK!!"
  return true;
}

// +200: the background page goes away ("%s Release!!").
void BgControl::release() {
  if (!page_) return;
  root_.release_page(0);
  page_ = nullptr;
  root_.logf(std::format("{} Release!!", file_));
}

std::vector<Page*> BgControl::pages() const { return {page_}; }

// show = the panel of that class visible.
bool BgControl::message(std::uint32_t msg, int a, int, int) {
  if (!page_ || !page_->root()) return false;
  if (Panel* p = frame_root::find(*page_->root(), msg)) {
    if (a == 2) p->set_visible(true);
    return true;
  }
  return false;
}

// ---------------------------------------------------------------- FLCharacterControl

// CharSelect.mpd in slot 3, its panels shown at their positions.
bool CharacterControl::init(std::string& error) {
  root_.box_mode() = 0;
  select_ = root_.load_page("CharSelect.mpd", 3, error);
  if (!select_) return false;
  if (Control* r = select_->root()) {
    frame_root::hide_all(*r);
    frame_root::init_all(*r);
  }
  root_.broadcast(0x2082303, 2, 0, 0);
  root_.broadcast(0x2082301, 1, 0, 0);
  root_.broadcast(0x2082302, 2, 0, 0);
  root_.broadcast(0x2082305, 2, 0, 0);
  root_.broadcast(0x2082306, 2, 0, 0);
  root_.broadcast(kMapSystemMenu, 1, 0, 0);
  if (Page* common = root_.common().page(); common && common->root()) frame_root::hide_all(*common->root());
  root_.logf("CharSelect.mpd가 로드되었습니다.");  // "%s가 로드되었습니다." (cp949 in the original)
  return true;
}

// CharCreate.mpd in slot 1; the choice panel shown,
// the notice frame shown while the player's level byte is below 0xb, the name
// window hidden.
bool CharacterControl::init_create(std::string& error) {
  if (create_) {  // +8 != 0: the old create page goes first
    root_.release_page(1);
    create_ = nullptr;
  }
  create_ = root_.load_page("CharCreate.mpd", 1, error);
  if (!create_) {
    root_.logf("CharCreate.mpd Load Fail!: " + error);
    return false;
  }
  if (Control* r = create_->root()) {
    frame_root::hide_all(*r);
    frame_root::init_all(*r);
    root_.broadcast(0x2082602, 2, 0, 0);
    if (player_level() < 0xb) root_.broadcast(0x2082601, 2, 0, 0);
    root_.broadcast(0x2082603, 1, 0, 0);
  }
  root_.logf("CharCreate.mpd Load OK!!");  // "%s Load OK!!"
  return true;
}

void CharacterControl::release() {
  if (!select_ && !create_) return;
  root_.release_page(3);
  root_.release_page(1);
  select_ = create_ = nullptr;
  root_.logf("CharSelect.mpd Release");
}

// (after new FLCharacterControl + Init).
void CharacterControl::begin() {
  std::string err;
  if (!root_.bg().load(0x2080001, err)) root_.logf("CharSelBG.mpd Load Fail!!: " + err);
  root_.bg().message(0x2080001, 2, 0, 0);
  FrontGame* g = root_.game();
  int any = 0;  // the sum of the level bytes
  for (int i = 0; g && i < 4; ++i) any += g->char_slot(i).exists ? 1 : 0;
  if (any == 0) {
    for (std::uint32_t id : {0x2082301u, 0x2082302u, 0x2082303u, 0x2082304u, 0x2082305u, 0x2082306u}) {
      root_.broadcast(id, 1, 0, 0);
    }
    if (!init_create(err)) root_.logf("CharCreate.mpd Load Fail!!: " + err);
    root_.bg().release();
    if (!root_.bg().load(0x2080002, err)) root_.logf("CharCreBG.mpd Load Fail!!: " + err);
    root_.bg().message(0x2080002, 2, 0, 0);
    if (g) g->preview_mode(1);
  }
}

void CharacterControl::open_create() {
  for (std::uint32_t id : {0x2082301u, 0x2082302u, 0x2082303u, 0x2082304u, 0x2082305u, 0x2082306u}) {
    root_.broadcast(id, 1, 0, 0);
  }
  std::string err;
  if (!init_create(err)) root_.logf("CharCreate.mpd Load Fail!!: " + err);
  root_.bg().release();
  if (!root_.bg().load(0x2080002, err)) root_.logf("CharCreBG.mpd Load Fail!!: " + err);
  root_.bg().message(0x2080002, 2, 0, 0);
  if (FrontGame* g = root_.game()) g->preview_mode(1);
}

void CharacterControl::back_to_select() {
  root_.broadcast(0x2082601, 1, 0, 0);
  root_.broadcast(0x2082602, 1, 0, 0);
  root_.broadcast(0x2082603, 1, 0, 0);
  root_.bg().release();
  std::string err;
  if (!root_.bg().load(0x2080001, err)) root_.logf("CharSelBG.mpd Load Fail!!: " + err);
  root_.bg().message(0x2080001, 2, 0, 0);
  // the create page's panels hidden, the select panels shown again.
  if (create_ && create_->root()) frame_root::hide_all(*create_->root());
  if (select_ && select_->root()) {
    root_.broadcast(0x2082303, 2, 0, 0);
    root_.broadcast(0x2082302, 2, 0, 0);
    root_.broadcast(0x2082304, 1, 0, 0);
    root_.broadcast(0x2082305, 2, 0, 0);
    root_.broadcast(0x2082306, 2, 0, 0);
    root_.broadcast(kMapSystemMenu, 1, 0, 0);
  }
  if (FrontGame* g = root_.game()) g->preview_mode(0);
}

void CharacterControl::refresh_zone_select() {
  if (!select_ || !select_->root()) return;
  if (Panel* z = frame_root::find(*select_->root(), 0x2082302)) z->on_show();
}

std::vector<Page*> CharacterControl::pages() const { return {select_, create_}; }

bool CharacterControl::input(const UiInput& in) {
  bool any = dispatch(create_, in);  // the create page sits above the select page
  if (!any) any = dispatch(select_, in);
  return any;
}

// show (2) at a fixed position / hide (1) per panel class.
bool CharacterControl::message(std::uint32_t msg, int a, int, int) {
  struct Pos {
    std::uint32_t tag;
    int x, y;
    bool create_page;
  };
  static constexpr Pos kPos[] = {
      {0x2082301, 0x14c, 0x17, false}, {0x2082302, 0x20d, 0x82, false}, {0x2082303, 0, 0, false},
      {0x2082305, 0, 0, false},        {0x2082306, 0x81, 0x119, false}, {0x2082601, 0x14c, 0x17, true},
      {0x2082602, 0, 0, true},         {0x2082603, 0x241, 0x136, true}, {0x2082604, 0x231, 100, true},
  };
  for (const Pos& p : kPos) {
    if (p.tag != msg) continue;
    Page* page = p.create_page ? create_ : select_;
    if (!page || !page->root()) return true;
    if (a == 1) frame_root::hide(*page->root(), msg);
    else if (a == 2) frame_root::show_at(*page->root(), msg, {p.x, p.y});
    return true;
  }
  return false;
}

// ---------------------------------------------------------------- generic (viewer)

bool GenericControl::init(std::string& error) {
  page_ = root_.load_page(file_, 3, error);
  if (!page_) return false;
  if (Control* r = page_->root()) frame_root::init_all(*r);
  root_.logf(file_ + " Load OK! (viewer: every control as stored)");
  return true;
}

void GenericControl::release() {
  root_.release_page(3);
  page_ = nullptr;
}

std::vector<Page*> GenericControl::pages() const { return {page_}; }

}  // namespace fc::ui
