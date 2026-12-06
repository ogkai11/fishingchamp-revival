// FL2DUI control managers: each owns the pages of one screen group (R02 §4).
//
// Vtable shape of the originals (e.g. server, character):
//   +4 Init, +8 Release, Render, Input(window message), Message(id, a, b, c)
// Message(id, 1, ...) hides panel `id`, Message(id, 2, ...) shows it (positions per id).
#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include "fl_2dui/managers/common_popups.h"
#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/panels/panel.h"

namespace fc::ui {

class UiRoot;

// Window-message style input for the managers (switches on WM_*).
struct UiInput {
  enum class Kind { MouseMove, LButtonDown, LButtonUp, LButtonDblClk, RButtonDown, KeyDown, KeyUp, Char };
  Kind kind = Kind::MouseMove;
  Point pt;
  int buttons = 0;  // MouseMove: 1 = left held, 2 = right held
  int vk = 0;       // KeyDown/KeyUp: Windows virtual key
  wchar_t ch = 0;   // Char
};

class UiManager {
 public:
  explicit UiManager(UiRoot& root) : root_(root) {}
  virtual ~UiManager() = default;
  virtual const char* name() const = 0;
  virtual bool init(std::string& error) = 0;           // +4
  virtual void release() {}                            // +8
  virtual void render(UiRenderer& r);                  // its pages
  virtual void update(float dt);
  virtual bool input(const UiInput& in);
  virtual bool message(std::uint32_t msg, int a, int b, int c) = 0;
  // The pages this manager draws (for lookup by the scenario probe).
  virtual std::vector<Page*> pages() const = 0;

 protected:
  bool dispatch(Page* page, const UiInput& in);
  UiRoot& root_;
};

// FLCommonControl (init, message): common.mpd in page slot 2, loaded at
// FL2DUI creation; message boxes and the system menus, drawn above every other UI.
class CommonControl : public UiManager {
 public:
  using UiManager::UiManager;
  const char* name() const override { return "Common"; }
  bool init(std::string& error) override;
  void release() override;
  bool input(const UiInput& in) override;
  bool message(std::uint32_t msg, int a, int b, int c) override;
  void update(float dt) override;  // popup release (FIX2)
  std::vector<Page*> pages() const override;
  Page* page() const { return page_; }
  // A message box is up: it takes all mouse input (ASSUMPTION A-U1-02).
  bool modal() const;
  // The popup page (load release): HELP, HOTKEY, ... (HUD phase).
  CommonPopups& popups();

 private:
  Page* page_ = nullptr;
  std::unique_ptr<CommonPopups> popups_;
  bool options_modal_ = false;  // L9: FLCSoundOption sub-object (like the message boxes)
};

// FLServerControl (Map Select; init, message, input):
// MapSelect.mpd in page slot 3.
class ServerControl : public UiManager {
 public:
  using UiManager::UiManager;
  const char* name() const override { return "MapSelect"; }
  bool init(std::string& error) override;
  void release() override;
  bool input(const UiInput& in) override;
  bool message(std::uint32_t msg, int a, int b, int c) override;
  std::vector<Page*> pages() const override;

 private:
  Page* page_ = nullptr;
};

// FLBGControl (load, show): one background page (CharSelBG, CharCreBG,
// AquaBG, ShopBG) in page slot 0, drawn below the state UI.
class BgControl : public UiManager {
 public:
  using UiManager::UiManager;
  const char* name() const override { return "BG"; }
  bool init(std::string&) override { return true; }
  void release() override;
  bool message(std::uint32_t msg, int a, int b, int c) override;
  // loads the page for 0x2080001..0x2080004.
  bool load(std::uint32_t id, std::string& error);
  std::vector<Page*> pages() const override;
  bool loaded() const { return page_ != nullptr; }

 private:
  Page* page_ = nullptr;
  std::string file_;  // for the "%s Release!!" line
};

// FLCharacterControl (CharSelect init, CharCreate init, message).
// U1 ported the create path (page slot 1) and the panel show/hide messages; G2 adds the screen
// switches between select and create and the begin of UI state 4.
class CharacterControl : public UiManager {
 public:
  using UiManager::UiManager;
  const char* name() const override { return "Character"; }
  bool init(std::string& error) override;  // CharSelect.mpd (slot 3)
  bool init_create(std::string& error);    // CharCreate.mpd (slot 1)
  void release() override;
  // after the manager's Init: CharSelBG; with no character at all the create
  // screen (panels hidden, CharCreBG, CharChoice proc create mode).
  void begin();
  // (main menu "Create Character"): select panels hidden, CharCreBG,
  // proc create mode.
  void open_create();
  // case 0x36 (create screen EXIT): create panels hidden, CharSelBG
  // (select panels shown again), proc select mode.
  void back_to_select();
  // tail: the zone frame's OnShow after a ZoneListReply.
  void refresh_zone_select();
  Page* select_page() const { return select_; }
  Page* create_page() const { return create_; }
  bool input(const UiInput& in) override;
  bool message(std::uint32_t msg, int a, int b, int c) override;
  std::vector<Page*> pages() const override;

 private:
  Page* select_ = nullptr;  // +4
  Page* create_ = nullptr;  // +8
};

// Debug/viewer: any .mpd in slot 3 with every control as stored in the file.
class GenericControl : public UiManager {
 public:
  GenericControl(UiRoot& root, std::string file) : UiManager(root), file_(std::move(file)) {}
  const char* name() const override { return file_.c_str(); }
  bool init(std::string& error) override;
  void release() override;
  bool input(const UiInput& in) override { return dispatch(page_, in); }
  bool message(std::uint32_t, int, int, int) override { return false; }
  std::vector<Page*> pages() const override;

 private:
  std::string file_;
  Page* page_ = nullptr;
};

}  // namespace fc::ui
