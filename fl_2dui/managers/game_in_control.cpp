#include "fl_2dui/managers/game_in_control.h"

#include "fl_2dui/fight/fight_panels.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>

#include "engine/assets/image.h"
#include "engine/assets/vfs.h"
#include "engine/render/ffp_state.h"
#include "fl_2dui/panels/album_panels.h"
#include "fl_2dui/panels/fish_viewer_panels.h"
#include "fl_2dui/panels/game_in_panels.h"
#include "fl_2dui/panels/inventory_panels.h"
#include "fl_2dui/panels/tmt_panels.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"

namespace fc::ui {

namespace {
constexpr int kVkEscape = 0x1B;
constexpr wchar_t kChEnter = 13, kChTab = 9;

// DirectInput codes polled.
namespace dik {
constexpr int kE = 0x12, kT = 0x14, kU = 0x16, kI = 0x17, kP = 0x19, kH = 0x23, kL = 0x26, kC = 0x2E, kN = 0x31;
constexpr int kF1 = 0x3B, kF2 = 0x3C;
}  // namespace dik

// GAMEINMESSAGE tokens the HUD prints as system lines (id * 4).
constexpr int kMsgMenuWhileSitting = 0x42;
constexpr int kMsgNormalChatMode = 0x3F;
constexpr int kMsgUserNotFound = 0xCE;

int ftol(double v) { return static_cast<int>(v); }

// FLMiniMap per-map placement: world offset x (m*12), z (m*12),
// world size x (m*12), z (m*12); maps 4..10 share the loop values, map 6
// (Forest, 64x64) is overwritten afterwards.
struct MiniMapPlace {
  float off_x, off_z, size_x, size_z;
};
MiniMapPlace minimap_place(int m) {
  switch (m) {
    case 0:
    case 1: return {9.0f, 8.5f, 111.0f, 110.0f};
    case 2: return {10.0f, 7.5f, 112.0f, 112.0f};
    case 3: return {9.8f, 8.8f, 111.4f, 111.4f};  // 0x411CCCCD, 0x410CCCCD, 0x42DECCCD
    case 6: return {4.5f, 4.2f, 56.0f, 55.0f};    // 0x40900000, 0x40866666, 0x42600000, 0x425C0000
    default: return {9.0f, 8.5f, 111.0f, 110.0f};
  }
}
constexpr float kMiniMapX = 889.0f, kMiniMapY = 172.0f, kMiniMapBottom = 300.0f;  // 0x445E4000, 0x432C0000, 0x43960000
}  // namespace

void register_game_in_panels() {
  register_game_in_panel_classes();
  fight::register_fight_panels();  // G4b: FlCFightingContol, FlCFightingCombo
  tmt::register_tmt_panels();      // L4c: the tournament frames
}

bool load_archive_texture(UiRoot& root, int archive, std::string_view name, render::Texture& out) {
  const UiServices s = root.services();
  if (!s.device) return false;
  std::vector<std::uint8_t> bytes;
  std::string err;
  if (!root.vfs().read(static_cast<assets::ArchiveId>(archive), name, bytes, err)) return false;
  assets::Image img;
  if (!assets::decode_image(bytes, img, err, name)) return false;
  render::TextureDesc d;
  d.width = img.width;
  d.height = img.height;
  return out.create(s.device, d, img.bgra.data(), img.width * 4, err);
}

GameInControl::GameInControl(UiRoot& root, GameInContext& ctx) : UiManager(root), ctx_(ctx), items_(root) {}

bool item_action(UiRoot& root, HudAction a, int arg) {
  items::GameInItemsUi* g = items::GameInItemsUi::active();
  if (!g) return false;
  std::string err;
  switch (a) {
    case HudAction::kOpenShop:
      if (!g->open_shop(1, err)) root.logf("Shop: " + err);
      return true;
    case HudAction::kOpenCashShop:
      if (!g->open_shop(2, err)) root.logf("Cash shop: " + err);
      return true;
    case HudAction::kInventoryPage:
      items::show_inventory_page(root, arg);
      return true;
    case HudAction::kKeepNetToggle: {
      Panel* net = g->gamein() && g->gamein()->root() ? frame_root::find(*g->gamein()->root(), items::kTagFishNet) : nullptr;
      root.broadcast(items::kTagFishNet, net && net->visible() ? 1 : 2, 0, 0);
      return true;
    }
    default: return false;
  }
}

bool GameInControl::action(HudAction a, int arg) {
  if (a == HudAction::kCharacterInfo) {  // L11: (FlCCharacterInfo_Pannel)
    toggle_character_info(root_);
    return true;
  }
  if (item_action(root_, a, arg)) return true;
  if (a == HudAction::kTournament && tmt::bridge() && page_ && page_->root()) {
    return tmt::toggle_list(root_, *page_->root());  // L4c: (without the client: the context)
  }
  return ctx_.action(a, arg);
}

GameInControl::~GameInControl() = default;

void GameInControl::log(const std::string& s) { root_.logf("[hud] " + s); }

bool GameInControl::init(std::string& error) {
  register_game_in_panels();
  root_.box_mode() = 0;
  page_ = root_.load_page("GameInUI.mpd", 3, error);
  if (!page_) {
    root_.logf("GameInUI.mpd Load Fail!!: " + error);  // "%s Load Fail!!"
    return false;
  }
  // The word filter is created in WinMain; loaded here, once, with the HUD.
  if (!filter_.loaded()) {
    std::string e;
    if (!filter_.load(root_.vfs(), e)) root_.logf(e);
  }
  Control* r = page_->root();
  if (r) {
    frame_root::hide_all(*r);
    frame_root::init_all(*r);
  }
  items_.set_pages(page_, nullptr);
  root_.broadcast(0x2089901, 1, 0, 0);
  switch (chat_size_) {
    case 0: root_.broadcast(gamein::kChatList6, 2, 0, 0); break;
    case 1: root_.broadcast(gamein::kChatList9, 2, 0, 0); break;
    case 2: root_.broadcast(gamein::kChatList13, 2, 0, 0); break;
    default: break;
  }
  set_chat_tab(0);
  for (const std::string& l : early_lines()) system_line(l);  // L4c
  early_lines().clear();
  root_.broadcast(gamein::kMiniMap, 2, 0, 0);
  root_.broadcast(gamein::kMyChaInfo, 2, 0, 0);
  if (r) {
    frame_root::show_at(*r, gamein::kMainPanel, {0x2b0, 0});
    frame_root::show_at(*r, gamein::kBottom, {0, 0x2cf});
    frame_root::show_at(*r, gamein::kGameTime, {0x22c, 0x2de});
  }
  root_.broadcast(gamein::kChatEdit, 2, 0, 0);
  if (Page* common = root_.common().page(); common && common->root()) frame_root::hide_all(*common->root());
  if ((ctx_.player().level & 0xFF) < 0xb) root_.broadcast(gamein::kSystemChat, 2, 0, 0);
  // (the fight panels are handed to the tension system: G4b)
  root_.set_sub_ui(std::make_unique<GameInSubControl>(root_));
  // L4c: the OK of box 0x2089100 text 0x7A; other texts go to the hook
  // that was there.
  prev_box_ok_ = root_.box_ok_hook;
  root_.box_ok_hook = [this](int id) {
    if (id == tmt::kTextLeaveConfirm) {
      tmt::leave_confirmed(root_);
      return true;
    }
    return prev_box_ok_ ? prev_box_ok_(id) : false;
  };
  root_.logf("GameInUI.mpd Load OK!!");  // "%s Load OK!!"
  return true;
}

// (+ through UiRoot::clear_state_ui)
void GameInControl::release() {
  root_.box_ok_hook = prev_box_ok_;  // L4c
  prev_box_ok_ = nullptr;
  items_.close_shop();  // the shop page (slot 1) and ShopBG
  items_.set_pages(nullptr, nullptr);
  if (page_) {
    root_.release_page(3);
    page_ = nullptr;
    root_.logf("GameInUI.mpd Release");
  }
  minimap_open_ = false;
  ctx_.set_chat_typing(false);
}

// draws (the shop page) before (GameInUI).
std::vector<Page*> GameInControl::pages() const { return {items_.shop(), page_}; }

// the panels' ticks (both pages); the shop's exit request is served here, and
// leaving the shop brings the HUD back.
void GameInControl::update(float dt) {
  items_.update(dt);
  const bool open = items_.shop() != nullptr;
  if (tmt::Bridge* t = tmt::bridge()) t->set_shop_open(open);  // L4c: MainGame
  if (shop_was_open_ && !open) restore_hud();
  shop_was_open_ = open;
  UiManager::update(dt);
}

// the minimap image comes first (MainGame renders it before the UI), the hand item
// (G5UI) last.
void GameInControl::render(UiRenderer& r) {
  draw_minimap(r);
  UiManager::render(r);
  items_.render_hand(r);
}

// (HUD part)
void GameInControl::restore_hud() {
  root_.broadcast(0, 0xfe, 0, 0);
  root_.broadcast(gamein::kBottom, 2, 0, 0);
  root_.broadcast(gamein::kMainPanel, 2, 0, 0);
  root_.broadcast(gamein::kGameTime, 2, 0, 0);
  layout_chat();  // the chat window (the original's switch)
  root_.broadcast(gamein::kChatEdit, 2, 0, 0);
  root_.broadcast(gamein::kMyChaInfo, 2, 0, 0);
  if (minimap_open_) root_.broadcast(gamein::kMiniMap, 2, 0, 0);
  tmt::restore(root_);  // L4c: the tournament frames that were up, a pending result
}

bool GameInControl::ensure_minimap_textures() {
  const int m = ctx_.map_index();
  if (m != mmap_index_) {
    mmap_index_ = m;
    mmap_tried_ = false;
    mmap_tex_ = render::Texture{};
  }
  if (!mmap_tried_) {
    mmap_tried_ = true;
    if (m >= 0 && m <= 10) {
      const std::string file = std::format("MMAP{:02}.BMP", m + 1);
      if (!load_archive_texture(root_, kArchiveInterface, file, mmap_tex_)) log("minimap image missing: " + file);
    }
    if (!point_tex_.valid()) load_archive_texture(root_, kArchiveInterface, "MMAPCPOINT.TGA", point_tex_);
  }
  return mmap_tex_.valid();
}

// (marker position) + (draw: the 128x128 map quad, then the 16x16 marker
// with alpha from its texture).
void GameInControl::draw_minimap(UiRenderer& r) {
  // MainGame draws the minimap with the zone view; the shop page replaces that view (oracle_shop.png,
  // RE/oracle/runs/lui2: no minimap in the Ping or Cash shop).
  if (!minimap_open_ || items_.shop() != nullptr || !ensure_minimap_textures()) return;
  r.draw(mmap_tex_, static_cast<int>(kMiniMapX), static_cast<int>(kMiniMapY));
  const HudPose pose = ctx_.player_pose();
  if (!pose.valid || !point_tex_.valid()) return;
  const MiniMapPlace pl = minimap_place(mmap_index_);
  const int pz = ftol(static_cast<double>(ftol(pose.z - pl.off_z + 0.5f) << 7) / pl.size_z + 0.5);
  const int px = ftol(static_cast<double>(ftol(pose.x - pl.off_x + 0.5f) << 7) / pl.size_x + 0.5);
  // x0 = 889 + px - 8, y0 = 300 - pz - 8
  const float x0 = static_cast<float>(px) + kMiniMapX - 8.0f;
  const float y0 = kMiniMapBottom - static_cast<float>(pz) - 8.0f;
  if (pose.yaw == 0.0f) {
    r.draw(point_tex_, static_cast<int>(x0), static_cast<int>(y0));
    return;
  }
  // The corners (+-8, 0, +-8) turned by the avatar heading (rotation about Y), screen
  // x <- world x, screen y <- world z (A-HUD-08).
  const float c = std::cos(pose.yaw), s = std::sin(pose.yaw);
  render::Matrix m = render::Matrix::identity();
  m.m[0][0] = c;
  m.m[0][1] = -s;
  m.m[1][0] = s;
  m.m[1][1] = c;
  // about the marker centre: translate(-8,-8) * rotate * translate(centre)
  const float cx = x0 + 8.0f, cy = y0 + 8.0f;
  m.m[3][0] = cx - (8.0f * c + 8.0f * s);
  m.m[3][1] = cy - (-8.0f * s + 8.0f * c);
  r.draw_transformed(point_tex_, m);
}

// ---------------------------------------------------------------- messages

bool GameInControl::message(std::uint32_t msg, int a, int b, int c) {
  if (!page_ || !page_->root()) return true;
  Control& r = *page_->root();
  if (a == 0xff) {  // the GameInUI root again, all panels hidden
    frame_root::hide_all(r);
    return true;
  }
  if (a == 0xfd) return items_.message(0, 0xfd, b, c);  // the shop page's panels hidden
  if (auto it = hooks_.find(msg); it != hooks_.end()) return it->second(a, b, c);
  if (items_.message(msg, a, b, c)) return true;  // item frames (G5UI)
  if (tmt::message(root_, r, msg, a, b, c)) return true;  // L4c: cases 0x2082401..0x2082413
  auto show_hide = [&](Point pos) {
    if (a == 1) frame_root::hide(r, msg);
    else if (a == 2) frame_root::show_at(r, msg, pos);
  };
  switch (msg) {
    case gamein::kMainPanel: show_hide({0x2b0, 0}); return true;
    case gamein::kMyChaInfo: show_hide({0x10, 0xb}); return true;
    case gamein::kGameTime: show_hide({0x22c, 0x2de}); return true;
    case gamein::kBottom: show_hide({0, 0x2cf}); return true;
    case gamein::kMiniMap:
      show_hide({0x347, 0x95});  // (the panel's OnShow opens FLMiniMap)
      return true;
    case gamein::kChatList6:
    case gamein::kChatList9:
    case gamein::kChatList13: {
      const int y = msg == gamein::kChatList6 ? 0x256 : msg == gamein::kChatList9 ? 0x236 : 0x1fb;
      if (a == 5) {  // (b = the tab's log in the original; the current tab here)
        // L4c: sets MainGame and sends this message with the tab: the TMT
        // handlers switch to tab 1 (Tournament) in a room and back to 0 (oracle_tournament_room.png).
        if (b != chat_tab_ && ChatLog::valid_tab(b)) chat_tab_ = b;
        if (auto* p = dynamic_cast<ChatListPanel*>(frame_root::find(r, msg))) p->set_lines(&log_, chat_tab_);
      } else {
        show_hide({0, y});
      }
      return true;
    }
    case gamein::kSystemChat:
      if (a == 5) {
        if (auto* p = dynamic_cast<SystemChatPanel*>(frame_root::find(r, msg))) p->set_lines(&log_);
      } else {
        show_hide({0, 0x96});
      }
      return true;
    case gamein::kChatEdit: {
      auto* p = dynamic_cast<ChatEditPanel*>(frame_root::find(r, msg));
      if (!p) return true;
      if (a == 1) {
        p->set_editable(false);
        frame_root::hide(r, msg);
      } else if (a == 2) {
        p->set_editable(true);
        frame_root::show_at(r, msg, {0xc, 0x2b7});
        chat_input_shown_ = true;
      } else if (a == 6) {
        if (p->empty_submit) {   // Enter on an empty line closes the typing mode
          p->set_editable(false);
          p->empty_submit = false;
          p->unfocus();
        } else {
          p->set_editable(true);
          p->focus();
        }
      }
      return true;
    }
    default: break;
  }
  // The other GameInUI panels with a fixed position and no side effects (cases).
  struct Fixed {
    std::uint32_t tag;
    int x, y;
  };
  static constexpr Fixed kFixed[] = {
      {0x2082139, 0x1c2, 0x20b}, {0x2082131, 0x12a, 0x11}, {0x2082135, 0x31d, 0x107}, {0x2082138, 0x1c6, 0x27c},
      {0x2012142, 0x16f, 0x170}, {0x2082140, 0x243, 0x106}, {0x2082141, 0x172, 0x1fe}, {0x2082143, 0x16f, 0x15e},
      {0x2082144, 0x314, 0x143}, {0x2082153, 0xc, 0xb4},    {0x2082158, 0x16f, 0x15e},
  };
  for (const Fixed& f : kFixed) {
    if (f.tag == msg) {
      show_hide({f.x, f.y});
      return true;
    }
  }
  // L11: the character info window, its stat balloon
  // + (0xC, -10).
  if (msg == album::kCharInfo) {
    show_hide(album::kCharInfoPos);
    return true;
  }
  if (msg == album::kCharInfoBalloon) {
    show_hide({balloon_pos_.x + 0xC, balloon_pos_.y - 10});
    return true;
  }
  // FIX3: FlCFishInfoPannel / FlCFishMenuPannel (the Fish viewer's card and manual).
  if (fishview::fish_viewer_message(r, msg, a, b)) return true;
  if (msg == 0x2082102) {  // FlCRecentFishPannel; hiding it also hides the fish menu 0x2082126
    if (a == 2) frame_root::show_at(r, msg, {0x39a, 0x221});
    else if (a == 1) {
      frame_root::hide(r, msg);
      frame_root::hide(r, 0x2082126);
    }
    return true;
  }
  if (frame_root::find(r, msg) && (a == 1 || a == 2)) {
    log(std::format("message 0x{:07X} ({}) for a GameInUI panel the HUD does not port", msg, a));
  }
  return true;
}

// ---------------------------------------------------------------- chat

void GameInControl::refresh_chat_lists() {
  root_.broadcast(gamein::kChatList6, 5, chat_tab_, 0);
  root_.broadcast(gamein::kChatList9, 5, chat_tab_, 0);
  root_.broadcast(gamein::kChatList13, 5, chat_tab_, 0);
}

void GameInControl::set_chat_tab(int tab) {
  chat_tab_ = tab;
  if (ChatLog::valid_tab(tab)) refresh_chat_lists();
}

void GameInControl::set_chat_size(int size) {
  chat_size_ = size;
  layout_chat();
}

void GameInControl::layout_chat() {
  if (!page_) return;
  if (auto* b = dynamic_cast<BottomPanel*>(page_->find_panel(gamein::kBottom))) b->layout_chat(chat_size_);
}

std::vector<std::string>& GameInControl::early_lines() {
  static std::vector<std::string> v;
  return v;
}

void GameInControl::system_line(std::string_view text_cp949) {
  log_.add(100, text_cp949, chat_tab_);
  root_.broadcast(gamein::kChatList6, 5, chat_tab_, 0);
  root_.broadcast(gamein::kChatList9, 5, chat_tab_, 0);
  root_.broadcast(gamein::kChatList13, 5, chat_tab_, 0);
}

// (the parts that do not need other avatars)
void GameInControl::on_chat_notify(std::int32_t object_id, std::string_view name_cp949, std::string_view text_cp949,
                                   int type) {
  if (type == 7) {  // emote stop on that avatar
    ctx_.chat_balloon(object_id, text_cp949, type);
    return;
  }
  if (type == 3) {  // server notice: the system log, shown by the notice panel (30 s, A-HUD-10)
    log_.add(3, text_cp949, chat_tab_);
    root_.broadcast(gamein::kSystemChat, 5, 0, 0);
    if (chat_tab_ == 3) refresh_chat_lists();
    return;
  }
  std::string line;
  if (type < 10 || (type != 0x10 && type > 0xf)) {
    if (type == 5) {  // whisper echo: "%s : %s%s" with a STRINGDATA suffix, as type 4
      type = 4;
      line = std::format("{} : {}{}", name_cp949, text_cp949, root_.string_text(0x31));
    } else {
      line = std::format("{} : {}", name_cp949, text_cp949);  // "%s : %s"
    }
    log_.add(type, line, chat_tab_);
    log(std::format("chat line (type {}): {}", type, line));
  } else {  // emotes 10..16: animation + balloon only
    line = std::format("{} : {}", name_cp949, text_cp949);
  }
  ctx_.chat_balloon(object_id, line, type);  // the speaker's balloon
  refresh_chat_lists();
}

bool GameInControl::submit_chat(std::string_view text) {
  if (text.empty()) return false;
  const std::string t(text.substr(0, 0xFF));  // copied to (0x100 bytes)
  auto send = [&](std::string_view s, int type) {
    if (type == 1) {  // channel 1 without a club -> "Switch to normal chat mode."
      system_line(root_.gamein_raw(kMsgNormalChatMode));
      return;
    }
    if (!ctx_.send_chat(s, type)) log("chat not sent (no game connection)");
  };
  if (t[0] == '#') {
    if (t.size() >= 11 && _strnicmp(t.c_str() + 1, "GoCashShop", 10) == 0) {
      action(HudAction::kOpenCashShop, 0);
      chat_input_shown_ = false;
      root_.broadcast(gamein::kChatEdit, 1, 0, 0);
      root_.broadcast(gamein::kChatEdit, 2, 0, 0);
      return true;
    }
    send(t, chat_tab_);
    return true;
  }
  if (filter_.is_abusive(t)) {  // a random FILTERINGMESSAGE line instead
    const int i = ctx_.rand() % 0x21;
    std::string repl;
    if (const data::GameData* d = root_.data(); d && i < static_cast<int>(d->filtering.entries.size())) {
      repl = d->filtering.entries[static_cast<std::size_t>(i)];
    }
    if (!repl.empty()) repl.pop_back();  // the last character is cut (strlen - 1)
    log(std::format("word filter: line replaced by FILTERINGMESSAGE {}", i));
    send(repl, chat_tab_);
    return true;
  }
  const std::optional<int> motion = filter_.chat_motion(t);
  if (!motion) {
    if (t[0] != '/') {
      send(t, chat_tab_ == 4 ? 0 : chat_tab_);  // in the whisper tab plain lines go out as type 0
      return true;
    }
    // '/' commands (whisper "/name text") need other players:
    // offline every target is unknown (A-HUD-11).
    system_line(root_.gamein_raw(kMsgUserNotFound));
    return true;
  }
  if (!ctx_.avatar_seated()) {  // MainGame &&: the emote plays
    switch (*motion) {
      case 0x2f: send(t, 10); break;
      case 0x30: send(t, 11); break;
      case 0x31: send(t, 12); break;
      case 0x32: send(t, 13); break;
      case 0x33: send(t, chat_tab_); break;
      case 0x34: send(t, 15); break;
      case 0x35: send(t, 16); break;
      default: break;
    }
    return true;
  }
  send(t, chat_tab_);
  return true;
}

// (MainPannel album is open)
void GameInControl::toggle_album() {
  UiManager* sub = root_.sub_ui();
  if (!sub) return;
  if (album_open_) {
    sub->message(gamein::kAlbum, 1, 0, 0);
    root_.broadcast(0x2082136, 1, 0, 0);    // the item balloon
  } else {
    sub->message(gamein::kAlbum, 2, 0, 0);
  }
  album_open_ = !album_open_;
}

bool GameInControl::use_quick_slot(int slot) {
  if (slot < 0 || slot >= ctx_.quick_slot_count()) return false;
  const HudItem item = ctx_.quick_slot(slot);
  if (item.key == 0) return false;
  return ctx_.use_item(item.key, 6, slot);
}

// ---------------------------------------------------------------- input

void GameInControl::exit_prompt() {
  UiRoot& r = root_;
  if (r.popup_up() != 0) {  // swallow one Escape
    r.popup_up() = 0;
    return;
  }
  if (ctx_.avatar_busy()) {
    system_line(r.gamein_raw(kMsgMenuWhileSitting));
    return;
  }
  if (Control* trade = page_ ? page_->find_panel(0x2082138) : nullptr; trade && trade->visible()) {
    r.broadcast(0x2082138, 1, 0, 0);  // FLCTradeUserInfo open: close it
    return;
  }
  if (Control* friends = page_ ? page_->find_panel(0x2082146) : nullptr; friends && friends->visible()) {
    r.broadcast(0x2082146, 1, 0, 0);
    return;
  }
  if (r.box_mode() == 0) {
    if (ctx_.avatar_flag_100()) return;
    r.set_exit_pos(gamein::kGameSystemMenu, {0xe, 0xe7});
    r.broadcast(gamein::kGameSystemMenu, 2, 0, 0);
  } else {
    r.broadcast(gamein::kGameSystemMenu, 1, 0, 0);
  }
}

// Mouse messages go to the page; the WM_KEYUP cases (Tab, Enter, Escape) run on
// the key-down / WM_CHAR the app delivers (A-HUD-04, like A-U1-09).
bool GameInControl::input(const UiInput& in) {
  if (page_ && page_->root() && tmt::modal_filter(*page_->root(), in)) return true;  // L4c: the password box
  const bool used = dispatch(page_, in) || dispatch(items_.shop(), in);
  if (!page_) return used;
  if (in.kind == UiInput::Kind::KeyDown && in.vk == kVkEscape) {
    exit_prompt();
    return true;
  }
  if (in.kind == UiInput::Kind::Char && in.ch == kChEnter) {
    // (MainGame) block it in modes G4 adds
    if (chat_input_shown_) message(gamein::kChatEdit, 6, 0, 0);   // own (no broadcast)
    else root_.broadcast(gamein::kChatEdit, 2, 0, 0);
    return true;
  }
  if (in.kind == UiInput::Kind::Char && in.ch == kChTab) {
    if (ctx_.avatar_blocks_minimap()) return true;
    if (auto* mm = dynamic_cast<MiniMapPanel*>(page_->find_panel(gamein::kMiniMap)); mm && mm->visible()) {
      mm->close();
    } else {
      root_.broadcast(gamein::kMiniMap, 2, 0, 0);
    }
    return true;
  }
  return used;
}

// the UI hotkeys
void GameInControl::hotkeys(HudKeyboard& kb) {
  if (!page_) return;
  if (!ctx_.chat_typing() && !tmt::typing()) {
    if (kb.pressed(dik::kI)) action(HudAction::kInventoryPage, 1);
    if (kb.pressed(dik::kE)) action(HudAction::kInventoryPage, 2);
    if (kb.pressed(dik::kN)) action(HudAction::kKeepNetToggle, 0);
    if (kb.pressed(dik::kU)) action(HudAction::kInventoryPage, 4);
    // returns first while the NPC shop's buy / sell tab is open
    if (kb.pressed(dik::kC) && items_.shop() == nullptr) action(HudAction::kCharacterInfo, 0);
    if (kb.pressed(dik::kT)) action(HudAction::kTournament, 0);
    if (kb.is_down(dik::kH)) {  // hot-key help while H is held: common popup 2 (HOTKEY.mpd)
      if (root_.common().popups().load(2)) root_.broadcast(gamein::kHotKeyFrame, 2, 0, 0);
    }
    if (kb.pressed(dik::kH)) root_.common().popups().release();  // released: common
    if (kb.pressed(dik::kP)) action(HudAction::kFriendsToggle, 0);
    if (kb.pressed(dik::kL)) toggle_album();  // MainPannel
  }
  // F1 / F2: quick slots 0 / 1 (bottom panel), also while typing
  if (kb.pressed(dik::kF1)) use_quick_slot(0);
  if (kb.pressed(dik::kF2)) use_quick_slot(1);
}

// ---------------------------------------------------------------- FLGameInSubControl

namespace {
struct SubPos {
  std::uint32_t tag;
  int x, y;
  const char* file;
};
// positions; the file each tag lives.
constexpr SubPos kSubPos[] = {
    {0x2083500, 0x1a1, 0x89, "Quest.mpd"},  {0x2013503, -0x57, 0x137, "Quest.mpd"},
    {0x2082149, 0x1f6, 0xeb, "GameInUISub.mpd"}, {0x2083501, 0x1b9, 0x15d, "Quest.mpd"},
    {0x2083502, 0xcb, 0x7c, "GameInUISub.mpd"},
};
}  // namespace

bool GameInSubControl::ensure_page(std::uint32_t tag) {
  const char* want = nullptr;
  for (const SubPos& p : kSubPos) {
    if (p.tag == tag) want = p.file;
  }
  if (!want) return false;
  if (page_ && _stricmp(file_.c_str(), want) == 0) return true;
  release();
  std::string err;
  page_ = root_.load_page(want, 4, err);
  if (!page_) {
    root_.logf(std::format("{} Load Fail!!: {}", want, err));
    return false;
  }
  file_ = want;
  if (Control* r = page_->root()) {
    frame_root::hide_all(*r);
    frame_root::init_all(*r);
  }
  root_.logf(std::format("{} Load OK!!", want));
  return true;
}

void GameInSubControl::release() {
  if (page_) {
    root_.release_page(4);
    page_ = nullptr;
    file_.clear();
  }
}

bool GameInSubControl::message(std::uint32_t msg, int a, int, int) {
  for (const SubPos& p : kSubPos) {
    if (p.tag != msg) continue;
    if (a == 2) {
      if (ensure_page(msg) && page_->root()) frame_root::show_at(*page_->root(), msg, {p.x, p.y});
    } else if (a == 1 && page_ && page_->root()) {
      frame_root::hide(*page_->root(), msg);
    }
    return true;
  }
  return false;
}

}  // namespace fc::ui
