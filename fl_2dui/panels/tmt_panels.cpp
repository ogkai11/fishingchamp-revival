#include "fl_2dui/panels/tmt_panels.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <memory>

#include "engine/core/text.h"
#include "fl_2dui/managers/managers.h"
#include "fl_2dui/mpd_binder.h"
#include "fl_2dui/panels/panel.h"
#include "fl_2dui/text_renderer.h"
#include "fl_2dui/ui_root.h"
#include "fl_2dui/widgets/control.h"
#include "fl_data/game_data.h"

namespace fc::ui::tmt {

namespace {

Bridge* g_bridge = nullptr;
Choices g_choices;
bool g_create_open = false;   // the create panel is up
bool g_typing = false;
int g_page = 0;               // the room list's first row
int g_kick_index = -1;
std::string g_kick_name;

// GAMEINMESSAGE ids (pointer table).
constexpr int kTxtNoPing = 0x22;      // "Insufficient ping."
constexpr int kTxtInProgress = 0x2A;  // "A tournament is already in progress."
constexpr int kTxtEnded = 0x33;       // "The tournament has ended."
// STRINGDATA ids.
constexpr int kStrPing = 0x17;        // " Ping"
constexpr int kStrFishCount = 0x1B;   // "Number of fish"
constexpr int kStrBelow = 0x2D;       // "Below"
constexpr int kStrPersons = 0x2E;     // "Number of persons"
constexpr int kStrMins = 0x2F;        // "Mins"
constexpr std::uint32_t kRowColor = 0xFFFFFF80;  // the cell callbacks'
constexpr std::uint32_t kMsgOne = 0x2089000, kMsgTwo = 0x2089100;

Bridge* b() { return g_bridge; }

Control* kid(Control& p, std::uint32_t id) {  // the OnInit loops walk the direct children
  for (auto& c : p.children()) {
    if (c->control_id() == id) return c.get();
  }
  return nullptr;
}
template <class T>
T* kid_as(Control& p, std::uint32_t id) {
  return dynamic_cast<T*>(kid(p, id));
}

// SetText with a sprintf'ed cp949 string. The caret goes to 0: a read-only box
// with AutoHScroll (flags 0x1000000, e.g. the room's time box "5Mins") shows its start, as the
// original does (oracle_tournament_room.png "5Min").
// A left-aligned one-line box shows only the characters that fit whole: the original's review box
// prints "1Number of" and "Biggest fish cau" where a pixel clip would show part of the next
// glyph (RE/oracle/runs/l4_tmt1/s05_row.png; A-L4C-03).
void set_text(Control& p, std::uint32_t id, std::string_view cp949) {
  auto* e = kid_as<EditBox>(p, id);
  if (!e) return;
  std::wstring w = cp949_to_wide(cp949);
  if (!e->has_flag(flag::kMultiline) && !e->has_flag(flag::kAlignCenter) && !e->has_flag(flag::kAlignRight)) {
    if (GdiFont* f = e->font()) {
      int x = 0;
      std::size_t n = 0;
      for (; n < w.size(); ++n) {
        const int a = f->advance(w[n]);
        if (x + a > e->width()) break;
        x += a;
      }
      w.resize(n);
    }
  }
  if (w != e->text()) e->set_text(std::move(w));
  e->set_caret(0);
}
std::string edit_text(Control& p, std::uint32_t id) {
  auto* e = kid_as<EditBox>(p, id);
  return e ? text::utf8_to_cp949(e->text_utf8()) : std::string();
}
void enable(Control& p, std::uint32_t id, bool on) {
  if (Control* c = kid(p, id)) c->set_enabled(on);
}
void read_only(Control& p, std::uint32_t id, bool on) {
  if (Control* c = kid(p, id)) c->set_flag(flag::kReadOnly, on);
}
void digit(Control& p, std::uint32_t id, int d) {
  if (Control* c = kid(p, id)) c->set_frame(std::clamp(d, 0, 9));
}

const data::GameData* gd(UiRoot* ui) { return ui ? ui->data() : nullptr; }
// LETxtData list getters (PlayClass, TournamentName, TournamentRule,
// TournamentPerson, TournamentTime, TournametMoneyRule): NULL past the
// count, which "%s" prints as "(null)" (MSVC).
std::string txt(UiRoot* ui, data::TxtList l, int i) {
  const data::GameData* d = gd(ui);
  if (!d || i < 0) return {};
  const auto& v = d->txt.list(l);
  return i < static_cast<int>(v.size()) ? v[static_cast<std::size_t>(i)] : std::string("(null)");
}
std::string play_class(UiRoot* ui, int i) { return txt(ui, data::TxtList::PlayClass, i); }
std::string str(UiRoot* ui, int id) { return ui ? std::string(ui->string_text(id)) : std::string(); }

// The score column of a ranking row by the room mode: "%.2fCm" for modes 1 and 3,
// "%d%s" count + STRINGDATA 0x1B for mode 2; nothing for other modes.
std::string score_text(UiRoot* ui, int mode, float score, int count) {
  if (mode == 1 || mode == 3) return std::format("{:.2f}Cm", static_cast<double>(score));
  if (mode == 2) return std::format("{}{}", count, str(ui, kStrFishCount));
  return {};
}

bool same_name(std::string_view a, std::string_view c) {
  if (a.size() != c.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(c[i]))) return false;
  }
  return true;
}
bool i_am_master(const View& v) { return same_name(v.my_name, v.room.owner); }  // _stricmp

int my_rank_index(const View& v) {
  for (std::size_t i = 0; i < v.ranks.size(); ++i) {
    if (same_name(v.my_name, v.ranks[i].name)) return static_cast<int>(i);
  }
  return -1;
}

// A LeCTimer of the frames (QueryPerformanceCounter; the frames run it in their tick).
struct Timer {
  bool on = false;
  float left = 0;
  void start(float s) { on = true, left = s; }
  bool expired(float dt) {
    if (!on) return false;
    left -= dt;
    if (left > 0) return false;
    on = false;
    return true;
  }
};

class TmtPanel : public Panel {
 public:
  using Panel::Panel;

 protected:
  void broadcast(std::uint32_t msg, int a, int bb = 0, int c = 0) {
    if (UiRoot* r = ui()) r->broadcast(msg, a, bb, c);
  }
  void chat(int id) {
    if (Bridge* x = b()) x->chat(id);
  }
};

// ---------------------------------------------------------------- MListBox subclasses

// The MListBox draw with the subclass's cell callbacks: rows top..min(item count,
// top + visible rows); per column the MColumnInfo fields [x, width, y offset, flags]: a text cell
// (callback: text and colour) is drawn into (x, row y + y offset, x + width, row y + row
// height) aligned by flags 0x100000 right / 0x200000 centre; an image cell (frame, -1 =
// nothing) draws that frame of the column's MResource2DList at (x, row y + y offset). The
// selected row's image (MPD 0x2070030) and the row under the cursor's (0x2070040) come first.
class TmtListBox : public ListBox {
 public:
  TmtListBox(Page& page, const assets::mpd::Node& node, int item_count) : ListBox(page, node), count_(item_count) {
    for (const assets::mpd::Node& k : node.children) {
      if ((k.lib == assets::mpd::Lib::MColumnText || k.lib == assets::mpd::Lib::MColumnImage) && k.ref) {
        images_.push_back(k.lib == assets::mpd::Lib::MColumnImage ? page.make_image_ref(*k.ref) : ImageRef{});
      }
    }
    if (node.props.list_ref30) select_ = page.make_image_ref(*node.props.list_ref30);
    if (node.props.list_ref40) over_ = page.make_image_ref(*node.props.list_ref40);
  }
  // (n): the item count the draw walks.
  int count() const { return count_; }
  virtual bool cell_text(int index, int col, std::string& out, std::uint32_t& color) {
    (void)index, (void)col, (void)out, (void)color;
    return false;
  }
  virtual int cell_image(int index, int col) {
    (void)index, (void)col;
    return -1;
  }
  // The row under a screen point (0x30 hit test), or -1.
  int row_at(Point pt) const {
    if (row_height() <= 0) return -1;
    const Rect sr = screen_rect();
    if (!sr.contains(pt.x, pt.y)) return -1;
    const int row = (pt.y - sr.top) / row_height();
    return row >= 0 && row < row_count() && top() + row < count_ ? row : -1;
  }
  void draw(UiRenderer& r, int ox, int oy) override {
    if (!visible()) return;
    const int sx = ox + x_, sy = oy + y_;
    draw_image(r, sx, sy);
    auto draw_ref = [&](ImageRef& ref, int frame, int x, int y) {
      if (frame >= 0) ref.frame = frame;
      UiImage* img = ref.current();
      if (img && page_.ensure_texture(*img)) r.draw(img->texture, x, y);
    };
    if (const int s = selected() - top(); selected() >= 0 && s >= 0 && s < row_count()) draw_ref(select_, -1, sx, sy + s * row_height());
    if (const int h = row_at(page_.cursor()); h >= 0) draw_ref(over_, -1, sx, sy + h * row_height());
    const auto& cols = columns();
    for (int i = top(); i < count_ && i - top() < row_count(); ++i) {
      const int ry = sy + (i - top()) * row_height();
      for (std::size_t c = 0; c < cols.size(); ++c) {
        const Column& col = cols[c];
        const int x = sx + col.x, y = ry + col.format;  // field 2: the y offset
        if (!col.text) {
          const int f = cell_image(i, static_cast<int>(c));
          if (f >= 0 && c < images_.size()) draw_ref(images_[c], f, x, y);
          continue;
        }
        std::string s;
        std::uint32_t color = 0;
        if (!cell_text(i, static_cast<int>(c), s, color) || s.empty()) continue;
        GdiFont* f = page_.font(col.resource);
        if (!f) f = page_.default_font();
        if (!f) continue;
        const std::wstring w = cp949_to_wide(s);
        const Rect cell{x, y, x + col.width, ry + row_height()};
        int tx = x;
        const int tw = f->width(w);
        if ((col.extra & 0x300000) == 0x100000) tx = cell.right - tw;
        else if ((col.extra & 0x300000) == 0x200000) tx = x + (col.width - tw) / 2;
        f->draw(r, tx, y, w, color ? color : kRowColor, cell);
      }
    }
    draw_children(r, sx, sy);
  }

 protected:
  int count_;
  std::vector<ImageRef> images_;
  ImageRef select_, over_;
};

// FlCTournamentFrameList (0x2072400, ctor: 7 items, 4 rows shown): the room list page
class RoomListBox final : public TmtListBox {
 public:
  RoomListBox(Page& p, const assets::mpd::Node& n) : TmtListBox(p, n, 7) {}
  int sel = 0;  // the picked room row (page + row)

  // col 0 the room id "%d", col 2 the name, col 3 PlayClass[row] (the
  // "Rank" column; the row's byte is never written, so every row shows "Larvae").
  bool cell_text(int index, int col, std::string& out, std::uint32_t& color) override {
    color = kRowColor;
    Bridge* x = b();
    if (!x) return false;
    const View v = x->view();
    const int i = g_page + index;
    if (i >= g_page + 7 || i >= static_cast<int>(v.rooms.size())) return false;
    const RoomRow& r = v.rooms[static_cast<std::size_t>(i)];
    if (col == 0) out = std::format("{}", r.id);
    else if (col == 2) out = r.name;
    else if (col == 3) out = play_class(page_.ui_root(), 0);
    else return false;
    return true;
  }
  // "toner ready or ing" frame by the row state (0 -> 0, 1 -> 1, 2 / 3 -> 2).
  int cell_image(int index, int col) override {
    Bridge* x = b();
    if (!x || col != 1) return -1;
    const View v = x->view();
    const int i = g_page + index;
    if (i >= g_page + 7 || i >= static_cast<int>(v.rooms.size())) return -1;
    const int s = v.rooms[static_cast<std::size_t>(i)].state;
    return s == 0 ? 0 : s == 1 ? 1 : (s == 2 || s == 3) ? 2 : -1;
  }
  // (button down): pick the row; a new row clears the review and the user list
  // and asks TMTReviewReq for a named room (the review frame opens).
  void on_lbutton_down(Point pt) override {
    if (g_create_open) return ListBox::on_lbutton_down(pt);
    Bridge* x = b();
    const int row = row_at(pt);
    if (row >= 0) {
      sel = g_page + row;
      set_selected(top() + row);
    }
    if (!x) return;
    if (sel != x->review_row()) {
      x->clear_review();
      x->clear_users();
      const View v = x->view();
      if (sel < 0 || sel >= static_cast<int>(v.rooms.size())) {  // gives id -1
        x->clear_review();
        x->set_review_row(-1);
        return;
      }
      const RoomRow& r = v.rooms[static_cast<std::size_t>(sel)];
      x->set_review_row(sel);
      if (!r.name.empty()) {
        x->review(r.id);
        if (UiRoot* u = page_.ui_root()) u->broadcast(kReview, 2, 0, 0);
      }
    }
  }
  // (double click): review + join the row (password box for a private room).
  void on_lbutton_dblclk(Point pt) override;
};

// FlCTournamentRoomInfoList (0x2072401): the users of MY room by the list's top, as the
// review frame's list.
class InfoListBox final : public TmtListBox {
 public:
  InfoListBox(Page& p, const assets::mpd::Node& n) : TmtListBox(p, n, 7) {}
  bool cell_text(int index, int col, std::string& out, std::uint32_t& color) override {
    color = kRowColor;
    Bridge* x = b();
    if (!x) return false;
    const View v = x->view();
    if (index >= static_cast<int>(v.users.size())) return false;
    const User& u = v.users[static_cast<std::size_t>(index)];
    if (col == 1) out = play_class(page_.ui_root(), u.grade - 1);
    else if (col == 2) out = u.name;
    else return false;
    return true;
  }
  int cell_image(int index, int col) override {
    Bridge* x = b();
    if (!x || col != 0) return -1;
    const View v = x->view();
    if (index >= static_cast<int>(v.users.size())) return 0;
    const int r = v.users[static_cast<std::size_t>(index)].ready;
    return r == 0 ? 0 : r == 1 ? 1 : r == 2 ? 2 : -1;
  }
};

// FlCTournamentJoinUserList (0x2072402, ctor: 20 items): my room's users.
class UserListBox final : public TmtListBox {
 public:
  UserListBox(Page& p, const assets::mpd::Node& n) : TmtListBox(p, n, 0x14) {}
  // col 1 PlayClass[grade - 1], col 2 the name.
  bool cell_text(int index, int col, std::string& out, std::uint32_t& color) override {
    color = kRowColor;
    Bridge* x = b();
    if (!x) return false;
    const View v = x->view();
    if (index >= static_cast<int>(v.users.size())) return false;
    const User& u = v.users[static_cast<std::size_t>(index)];
    if (col == 1) out = play_class(page_.ui_root(), u.grade - 1);
    else if (col == 2) out = u.name;
    else return false;
    return true;
  }
  // "toner in ready" frame 0 not ready, 1 ready or room master.
  int cell_image(int index, int col) override {
    Bridge* x = b();
    if (!x || col != 0) return -1;
    const View v = x->view();
    if (index >= static_cast<int>(v.users.size())) return -1;
    const int r = v.users[static_cast<std::size_t>(index)].ready;
    return r == 0 ? 0 : (r == 1 || r == 2) ? 1 : -1;
  }
  // the kick target (index, name).
  void on_lbutton_down(Point pt) override {
    const int row = row_at(pt);
    if (row < 0) {
      g_kick_index = -1;
      return;
    }
    set_selected(top() + row);
    g_kick_index = top() + row;
    Bridge* x = b();
    if (!x) return;
    const View v = x->view();
    if (g_kick_index < static_cast<int>(v.users.size())) g_kick_name = v.users[static_cast<std::size_t>(g_kick_index)].name;
  }
};

// The ranking list snapshot of FlCTournament_Total_Rank_Frame (20 rows of name,
// score, count; count, mode), filled by its OnShow.
struct TotalSnapshot {
  std::vector<Rank> rows;
  int count = 0, mode = 0;
};
TotalSnapshot g_total;

// FlCTournament_Total_List (0x2072403, 20 items).
class TotalListBox final : public TmtListBox {
 public:
  TotalListBox(Page& p, const assets::mpd::Node& n) : TmtListBox(p, n, 0x14) {}
  bool cell_text(int index, int col, std::string& out, std::uint32_t& color) override {
    color = kRowColor;
    if (index >= 0x14 || index >= g_total.count || index >= static_cast<int>(g_total.rows.size())) return false;
    const Rank& r = g_total.rows[static_cast<std::size_t>(index)];
    if (col == 0) out = std::format("{}", index + 1);
    else if (col == 1) out = r.name;
    else if (col == 2) out = score_text(page_.ui_root(), g_total.mode, r.score, r.count);
    else return false;
    return true;
  }
};

// ---------------------------------------------------------------- FlCTournamentFrame (room list)

void join_flow(UiRoot* ui, int row) {
  // case 1 /: state 2 -> "in progress", 0 (and 3) -> TMTJoinReq without a
  // password, 1 -> the password box.
  Bridge* x = b();
  if (!x) return;
  const View v = x->view();
  if (row < 0 || row >= static_cast<int>(v.rooms.size())) return;
  const RoomRow& r = v.rooms[static_cast<std::size_t>(row)];
  if (r.state == 2) {
    x->chat(kTxtInProgress);
  } else if (r.state == 1) {
    if (ui) ui->broadcast(kPassword, 2, 0, 0);
  } else if (r.state == 0 || r.state == 3) {
    x->set_selected_room(row);
    x->join(row, std::string());
  }
}

void RoomListBox::on_lbutton_dblclk(Point pt) {
  if (g_create_open) return ListBox::on_lbutton_down(pt);
  const int row = row_at(pt);
  if (row >= 0) {
    sel = g_page + row;
    set_selected(top() + row);
  }
  Bridge* x = b();
  if (!x) return;
  const View v = x->view();
  if (sel + 1 > static_cast<int>(v.rooms.size())) return;
  x->clear_review();
  x->clear_users();
  x->set_review_row(sel);
  x->review(v.rooms[static_cast<std::size_t>(sel)].id);
  join_flow(page_.ui_root(), sel);
}

class ListFrame final : public TmtPanel {
 public:
  using TmtPanel::TmtPanel;
  // buttons 1..6, the list.
  void on_init() override {
    for (auto& c : children()) {
      if (auto* l = dynamic_cast<RoomListBox*>(c.get())) list_ = l;
    }
  }
  void on_show() override {
    for (std::uint32_t id = 1; id <= 6; ++id) enable(*this, id, true);
    if (Bridge* x = b()) x->set_review_row(-1);
  }
  // the buttons wait while the create panel is up.
  void draw(UiRenderer& r, int ox, int oy) override {
    for (std::uint32_t id = 1; id <= 6; ++id) enable(*this, id, !g_create_open);
    TmtPanel::draw(r, ox, oy);
  }
  bool handle(Control& src, std::uint32_t event) override {
    if (event != kEventClick) return false;
    Bridge* x = b();
    switch (src.control_id()) {
      case 1:  // Participate
        if (!x) return true;
        if (x->flag(Flag::kRankingUp) == 0 && x->flag(Flag::kRoomUp) == 0) {
          const int row = list_ ? list_->sel : 0;
          if (static_cast<int>(x->view().rooms.size()) < row + 1) return true;
          join_flow(ui(), row);
        } else {
          x->chat(kTxtInProgress);
        }
        return true;
      case 2:  // Create a room
        broadcast(kReview, 1);
        broadcast(kCreate, 2);
        return true;
      case 3:  // Previous
        g_page -= 4;
        if (g_page < 0) g_page = 0;
        return true;
      case 4:  // Next
        if (!x || static_cast<int>(x->view().rooms.size()) < g_page + 7) return true;
        g_page += 4;
        return true;
      case 5:  // Termination
      case 6:  // x
        set_visible(false);
        broadcast(kReview, 1);
        broadcast(kCreate, 1);
        if (x) x->set_flag(Flag::kListUp, 0);
        return true;
      default: return false;
    }
  }

 private:
  RoomListBox* list_ = nullptr;
};

// ---------------------------------------------------------------- FlCTournamentRoomInfoFrame (review)

class ReviewFrame final : public TmtPanel {
 public:
  using TmtPanel::TmtPanel;
  // (edits 2 level, 3 users, 4 minutes, 5 rule, 6 fee from the review block).
  void draw(UiRenderer& r, int ox, int oy) override {
    Bridge* x = b();
    UiRoot* u = ui();
    if (x) {
      const Review rv = x->view().review;
      if (rv.owner.empty()) {
        for (std::uint32_t id = 2; id <= 6; ++id) set_text(*this, id, "");
      } else {
        // The level index itself is printed ("lv%d %s\n"), not the level.
        set_text(*this, 2, rv.level_index == 9 ? play_class(u, 0xC)
                                               : std::format("lv{} {}\n", rv.level_index, str(u, kStrBelow)));
        set_text(*this, 3, std::format(" {}{} / {}{}", rv.a, str(u, kStrPersons), rv.max_users, str(u, kStrPersons)));
        set_text(*this, 4, std::format(" {}{}", rv.minutes, str(u, kStrMins)));
        set_text(*this, 5, " " + txt(u, data::TxtList::TournamentRule, rv.mode - 1));
        set_text(*this, 6, std::format(" {}{}", rv.fee, str(u, kStrPing)));
      }
    }
    TmtPanel::draw(r, ox, oy);
  }
  bool handle(Control& src, std::uint32_t event) override {
    if (event != kEventClick || src.control_id() != 7) return false;
    set_visible(false);
    return true;
  }
};

// ---------------------------------------------------------------- FlCTournamentMakeFrame (create)

class CreateFrame final : public TmtPanel {
 public:
  using TmtPanel::TmtPanel;
  static constexpr std::uint32_t kName = 17, kLevel = 18, kPersons = 19, kTime = 20, kPw = 21, kMode = 22, kFee = 23;
  void on_show() override {
    for (std::uint32_t id : {1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 16u}) enable(*this, id, true);
    for (std::uint32_t id = kName; id <= kFee; ++id) set_text(*this, id, "");
    read_only(*this, kName, true);
    read_only(*this, kPw, true);
  }
  // the choices into the boxes (the name only while its box is read-only).
  void draw(UiRenderer& r, int ox, int oy) override {
    UiRoot* u = ui();
    const Choices& c = g_choices;
    if (Control* n = kid(*this, kName); n && n->has_flag(flag::kReadOnly))
      set_text(*this, kName, txt(u, data::TxtList::TournamentName, c.name) + "\n");
    set_text(*this, kLevel, c.level == 9 ? play_class(u, 0xC) + "\n" : std::format("lv{}\n", (c.level + 1) * 10));
    set_text(*this, kPersons, txt(u, data::TxtList::TournamentPerson, c.persons) + "\n");
    set_text(*this, kTime, txt(u, data::TxtList::TournamentTime, c.time) + "\n");
    set_text(*this, kMode, txt(u, data::TxtList::TournamentRule, c.mode - 1) + "\n");
    set_text(*this, kFee, txt(u, data::TxtList::TournamentMoneyRule, c.fee) + "\n");
    TmtPanel::draw(r, ox, oy);
  }
  // (+ the event 0x10 of the two boxes: a click on a read-only name or
  // password box empties it and gives it the keyboard).
  void tick(float) override {
    if (!visible()) {
      last_focus_ = nullptr;
      return;
    }
    Control* f = page().focus();
    if (f != last_focus_ && f) {
      for (std::uint32_t id : {kName, kPw}) {
        auto* e = kid_as<EditBox>(*this, id);
        if (e && f == e && e->has_flag(flag::kReadOnly)) {
          e->set_flag(flag::kReadOnly, false);
          e->set_text(L"");
          g_typing = true;
        }
      }
    }
    last_focus_ = f;
    if (g_typing && f != kid(*this, kName) && f != kid(*this, kPw)) g_typing = false;
  }
  bool handle(Control& src, std::uint32_t event) override {
    if (event != kEventClick) return false;
    const std::uint32_t id = src.control_id();
    if (id == kName || id == kPw) return true;  // Enter in a box: nothing
    // on both boxes: they lose the keyboard.
    if (Control* f = page().focus(); f && (f == kid(*this, kName) || f == kid(*this, kPw))) page().set_focus(nullptr);
    Choices& c = g_choices;
    switch (id) {
      case 1:
        read_only(*this, kName, true);
        c.name = (c.name + 1) % 3;
        return true;
      case 2: c.level = c.level == 0 ? 9 : c.level - 1; return true;
      case 3: c.level = c.level == 9 ? 0 : c.level + 1; return true;
      case 4: c.persons = (c.persons + 1) % 6; return true;
      case 5: c.time = (c.time + 1) % 5; return true;
      case 6: c.mode = c.mode + 1 == 4 ? 1 : c.mode + 1; return true;
      case 7: c.fee = (c.fee + 1) % 7; return true;
      case 8: {  // OK: the checks (0x2E name, 0x30 ping, 0x3C level) and TMTCreateReq
        Bridge* x = b();
        if (!x) return true;
        const std::string name = edit_text(*this, kName), pw = edit_text(*this, kPw);
        if (!x->create(name, pw, c.level, persons_of(c.persons), minutes_of(c.time), fee_of(c.fee), c.mode)) return true;
        read_only(*this, kName, true);
        read_only(*this, kPw, true);
        set_visible(false);
        g_create_open = false;
        g_typing = false;
        broadcast(kList, 1);
        broadcast(kMaster, 2);
        broadcast(kUsers, 2);
        return true;
      }
      case 9:
      case 16:
        set_visible(false);
        g_create_open = false;
        g_typing = false;
        read_only(*this, kName, true);
        read_only(*this, kPw, true);
        return true;
      default: return false;
    }
  }

 private:
  Control* last_focus_ = nullptr;
};

// ---------------------------------------------------------------- FlCTournamentJoinUserFrame

class UsersFrame final : public TmtPanel {
 public:
  using TmtPanel::TmtPanel;
  void on_show() override {
    enable(*this, 1, true);
    g_kick_name.clear();
  }
  // "04/05" = users / room size, two digits each.
  void draw(UiRenderer& r, int ox, int oy) override {
    if (Bridge* x = b()) {
      const View v = x->view();
      const int n = static_cast<int>(v.users.size()), m = v.room.max_users & 0xFF;
      digit(*this, 6, n / 10);
      digit(*this, 7, n % 10);
      digit(*this, 8, m / 10);
      digit(*this, 9, m % 10);
    }
    TmtPanel::draw(r, ox, oy);
  }
  // x leaves the room and goes back to the room list.
  bool handle(Control& src, std::uint32_t event) override {
    if (event != kEventClick || src.control_id() != 1) return false;
    Bridge* x = b();
    if (x) x->exit();
    set_visible(false);
    if (x) x->set_flag(Flag::kRoomUp, 0);
    broadcast(kMaster, 1);
    broadcast(kMember, 1);
    broadcast(kList, 2);
    return true;
  }
};

// The room info copy the room frames take in their OnShow.
struct RoomCopy {
  RoomInfo info;
};

// ---------------------------------------------------------------- FlCTournamentRoomFrame (master)

class MasterFrame final : public TmtPanel {
 public:
  using TmtPanel::TmtPanel;
  // x / modify / start / kick / terminate / exit on, the setting buttons off, the
  // boxes emptied and read-only, a copy of my room's info.
  void on_show() override {
    for (std::uint32_t id : {32u, 17u, 21u, 18u, 20u, 19u}) enable(*this, id, true);
    for (std::uint32_t id : {4u, 16u, 9u, 5u, 6u, 7u, 8u}) enable(*this, id, false);
    for (std::uint32_t id : {2u, 3u, 1u, 22u, 25u, 23u, 24u}) {
      set_text(*this, id, "");
      read_only(*this, id, true);
    }
    if (Bridge* x = b()) copy_ = x->view().room;
  }
  // the room name from the copy, the rest from the create panel's choices.
  void draw(UiRenderer& r, int ox, int oy) override {
    UiRoot* u = ui();
    const Choices& c = g_choices;
    if (Control* n = kid(*this, 2); n && n->has_flag(flag::kReadOnly)) set_text(*this, 2, copy_.name + "\n");
    set_text(*this, 3, c.level == 9 ? play_class(u, 0xC) + "\n" : std::format("lv{}\n", (c.level + 1) * 10));
    set_text(*this, 1, txt(u, data::TxtList::TournamentPerson, c.persons) + "\n");
    set_text(*this, 22, txt(u, data::TxtList::TournamentTime, c.time) + "\n");
    if (Bridge* x = b()) set_text(*this, 25, x->password() + "\n");
    set_text(*this, 23, txt(u, data::TxtList::TournamentRule, c.mode - 1) + "\n");
    set_text(*this, 24, txt(u, data::TxtList::TournamentMoneyRule, c.fee) + "\n");
    TmtPanel::draw(r, ox, oy);
  }
  bool handle(Control& src, std::uint32_t event) override {
    if (event != kEventClick) return false;
    Bridge* x = b();
    Choices& c = g_choices;
    auto leave = [&](bool to_list) {
      if (x) x->exit();
      if (x) x->set_flag(Flag::kRoomUp, 0);
      set_visible(false);
      broadcast(kUsers, 1);
      if (to_list) broadcast(kList, 2);
    };
    switch (src.control_id()) {
      case 4:
        read_only(*this, 2, true);
        c.name = (c.name + 1) % 3;
        return true;
      case 5: c.persons = (c.persons + 1) % 6; return true;
      case 6: c.time = (c.time + 1) % 5; return true;
      case 7: c.mode = (c.mode + 1) % 4; return true;  // wraps to 0 here
      case 8: c.fee = (c.fee + 1) % 7; return true;
      case 9: c.level = c.level + 1 == 12 ? 0 : c.level + 1; return true;
      case 16: c.level = c.level == 0 ? 0 : c.level - 1; return true;
      case 17: return true;  // modify ("room arrange"): no case
      case 18:               // kick the picked user
        if (g_kick_index != -1 && x) x->purge(g_kick_name);
        return true;
      case 19: leave(true); return true;   // exit
      case 20: leave(false); return true;  // terminate tournament
      case 21:
        if (x) x->start();
        return true;
      case 32: leave(true); return true;   // x
      default: return false;
    }
  }

 private:
  RoomInfo copy_;
};

// ---------------------------------------------------------------- FlCTournamentUserFrame (member)

class MemberFrame final : public TmtPanel {
 public:
  using TmtPanel::TmtPanel;
  void on_show() override {
    for (std::uint32_t id : {4u, 5u, 6u, 7u, 8u, 9u, 16u}) set_text(*this, id, "");
    if (Bridge* x = b()) copy_ = x->view().room;
    ready_ = false;
    g_kick_index = -1;
  }
  void hide_message() { ready_ = false; }  // case 0x2082412 hide: byte = 0
  // name, size, minutes, rule and fee from the copy; the level from the create
  // panel's choices; the password.
  void draw(UiRenderer& r, int ox, int oy) override {
    UiRoot* u = ui();
    const Choices& c = g_choices;
    set_text(*this, 4, copy_.name + "\n");
    set_text(*this, 5, c.level == 9 ? play_class(u, 0xC) + "\n" : std::format("lv{}\n", (c.level + 1) * 10));
    set_text(*this, 6, std::format("{}{}\n", copy_.max_users & 0xFF, str(u, kStrPersons)));
    set_text(*this, 7, std::format("{}{}\n", copy_.minutes & 0xFFFF, str(u, kStrMins)));
    if (Bridge* x = b()) set_text(*this, 8, x->password() + "\n");
    set_text(*this, 9, txt(u, data::TxtList::TournamentRule, (copy_.mode & 0xFF) - 1) + "\n");
    set_text(*this, 16, std::format("{}\n", copy_.fee));
    TmtPanel::draw(r, ox, oy);
  }
  bool handle(Control& src, std::uint32_t event) override {
    if (event != kEventClick) return false;
    Bridge* x = b();
    switch (src.control_id()) {
      case 1:  // exit
        if (x) x->exit(), x->set_flag(Flag::kRoomUp, 0);
        set_visible(false);
        broadcast(kUsers, 1);
        broadcast(kList, 2);
        return true;
      case 2:  // terminate tournament
        if (x) x->exit(), x->set_flag(Flag::kRoomUp, 0);
        set_visible(false);
        broadcast(kUsers, 1);
        return true;
      case 3: {  // ready: the fee of the create panel's choice against the gold first
        if (!x) return true;
        if (x->view().gold < static_cast<std::uint32_t>(fee_of(g_choices.fee))) {
          x->exit();
          x->chat(kTxtNoPing);
          return true;
        }
        ready_ = !ready_;
        x->ready(ready_);
        return true;
      }
      case 17:  // x
        if (x) x->exit(), x->set_flag(Flag::kRoomUp, 0);
        broadcast(kUsers, 1);
        set_visible(false);
        broadcast(kList, 2);
        return true;
      default: return false;
    }
  }

 private:
  RoomInfo copy_;
  bool ready_ = false;
};

// ---------------------------------------------------------------- the live ranking

void draw_clock(Control& p, float left, std::uint32_t first_digit) {
  const int s = static_cast<int>(left);  // ftol
  digit(p, first_digit, (s / 60) / 10);
  digit(p, first_digit + 1, (s / 60) % 10);
  digit(p, first_digit + 2, (s % 60) / 10);
  digit(p, first_digit + 3, (s % 60) % 10);
}

class RankingFrame final : public TmtPanel {
 public:
  using TmtPanel::TmtPanel;
  // Rows: name, grade, score edits (6/8/7, 9/16/17, 18/19/20); MY INFORMATION 21 rank, 22 name,
  // 23 grade, 24 score; digits 1..4; buttons 5 exit, 25 small.
  static constexpr std::uint32_t kNames[3] = {6, 9, 18}, kGrades[3] = {8, 16, 19}, kScores[3] = {7, 17, 20};
  // (+ the clock start once)
  void on_show() override {
    enable(*this, 5, true);
    enable(*this, 25, true);
    for (std::uint32_t id : {8u, 16u, 19u, 23u, 6u, 9u, 18u, 22u, 7u, 17u, 20u, 24u, 21u}) set_text(*this, id, "");
    if (Bridge* x = b(); x && !x->timer_started()) x->start_timer();
  }
  void draw(UiRenderer& r, int ox, int oy) override {
    UiRoot* u = ui();
    if (Bridge* x = b()) {
      const View v = x->view();
      draw_clock(*this, v.clock_left, 1);
      const int mode = v.room.mode;
      if (mode >= 1 && mode <= 3) {
        for (int i = 0; i < 3; ++i) {
          if (i < static_cast<int>(v.ranks.size())) {
            const Rank& k = v.ranks[static_cast<std::size_t>(i)];
            set_text(*this, kGrades[i], play_class(u, k.grade_index));
            set_text(*this, kNames[i], k.name);
            set_text(*this, kScores[i], score_text(u, mode, k.score, k.count));
          } else {
            set_text(*this, kGrades[i], "");
            set_text(*this, kNames[i], "");
            set_text(*this, kScores[i], "");
          }
        }
      }
      if (const int me = my_rank_index(v); me != -1) {
        const Rank& k = v.ranks[static_cast<std::size_t>(me)];
        set_text(*this, 21, std::format("{}", me + 1));
        set_text(*this, 23, play_class(u, v.my_grade - 1));
        set_text(*this, 22, v.my_name);
        set_text(*this, 24, score_text(u, mode, k.score, k.count));
      }
    }
    TmtPanel::draw(r, ox, oy);
  }
  // exit asks first (box 0x2089100 text 0x7A); 25 switches to the small frame.
  bool handle(Control& src, std::uint32_t event) override {
    if (event != kEventClick) return false;
    if (src.control_id() == 5) {
      broadcast(kMsgTwo, 2, kTextLeaveConfirm, 0);
      return true;
    }
    if (src.control_id() == 25) {
      set_visible(false);
      broadcast(kMyRanking, 2);
      return true;
    }
    return false;
  }
};

class MyRankingFrame final : public TmtPanel {
 public:
  using TmtPanel::TmtPanel;
  void on_show() override {
    enable(*this, 5, true);
    enable(*this, 16, true);
    for (std::uint32_t id : {8u, 7u, 6u, 9u}) set_text(*this, id, "");
  }
  // 7 rank, 6 name, 8 grade, 9 score.
  void draw(UiRenderer& r, int ox, int oy) override {
    UiRoot* u = ui();
    if (Bridge* x = b()) {
      const View v = x->view();
      draw_clock(*this, v.clock_left, 1);
      set_text(*this, 8, play_class(u, v.my_grade - 1));
      if (const int me = my_rank_index(v); me != -1) {
        const Rank& k = v.ranks[static_cast<std::size_t>(me)];
        set_text(*this, 7, std::format("{}", me + 1));
        set_text(*this, 6, v.my_name);
        set_text(*this, 9, score_text(u, v.room.mode, k.score, k.count));
      }
    }
    TmtPanel::draw(r, ox, oy);
  }
  bool handle(Control& src, std::uint32_t event) override {
    if (event != kEventClick) return false;
    if (src.control_id() == 5) {
      broadcast(kMsgTwo, 2, kTextLeaveConfirm, 0);
      return true;
    }
    if (src.control_id() == 16) {
      set_visible(false);
      broadcast(kRanking, 2);
      return true;
    }
    return false;
  }
};

// ---------------------------------------------------------------- the result

void back_to_room(Control& p) {
  Bridge* x = b();
  UiRoot* u = p.page().ui_root();
  if (!x || !u) return;
  u->broadcast(i_am_master(x->view()) ? kMaster : kMember, 2, 0, 0);
  u->broadcast(kUsers, 2, 0, 0);
}

class FinalFrame final : public TmtPanel {
 public:
  using TmtPanel::TmtPanel;
  // 1st..3rd: name / score / prize edits (2, 3, 4), (5, 6, 7), (8, 9, 16); mine: 17 rank, 18 score,
  // 20 name; MFrame 19 the picture.
  static constexpr std::uint32_t kRows[3][3] = {{2, 3, 4}, {5, 6, 7}, {8, 9, 16}};
  // everything is written once here; the frame closes itself after 10 s.
  void on_show() override {
    enable(*this, 1, true);
    for (std::uint32_t id : {2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 16u, 17u, 18u}) set_text(*this, id, "");
    if (Control* pic = kid(*this, 19)) pic->set_frame(0);
    timer_.start(10.0f);
    Bridge* x = b();
    if (!x) return;
    x->set_flag(Flag::kRoomUp, 1);
    UiRoot* u = ui();
    const View v = x->view();
    const int mode = v.room.mode;
    if (mode >= 1 && mode <= 3) {
      for (int i = 0; i < 3 && i < static_cast<int>(v.ranks.size()); ++i) {
        const Rank& k = v.ranks[static_cast<std::size_t>(i)];
        set_text(*this, kRows[i][0], k.name);
        set_text(*this, kRows[i][1], score_text(u, mode, k.score, k.count));
        set_text(*this, kRows[i][2], std::format("{}{}", k.prize, str(u, kStrPing)));
      }
    }
    const int me = my_rank_index(v);
    if (me == -1) return;
    const Rank& k = v.ranks[static_cast<std::size_t>(me)];
    set_text(*this, 17, std::format("{}", me + 1));
    set_text(*this, 18, score_text(u, mode, k.score, k.count));
    set_text(*this, 20, v.my_name);
  }
  void tick(float dt) override {
    if (!visible()) return;
    if (timer_.expired(dt)) {
      set_visible(false);
      back_to_room(*this);
    }
  }
  bool handle(Control& src, std::uint32_t event) override {
    if (event != kEventClick || src.control_id() != 1) return false;
    timer_.on = false;
    set_visible(false);
    back_to_room(*this);
    return true;
  }

 private:
  Timer timer_;
};

class TotalFrame final : public TmtPanel {
 public:
  using TmtPanel::TmtPanel;
  // the ranking copied for the list.
  void on_show() override {
    g_total = {};
    Bridge* x = b();
    if (!x) return;
    const View v = x->view();
    g_total.count = static_cast<int>(v.ranks.size());
    g_total.mode = v.room.mode;
    for (int i = 0; i < 0x14 && i < g_total.count; ++i) g_total.rows.push_back(v.ranks[static_cast<std::size_t>(i)]);
  }
  bool handle(Control& src, std::uint32_t event) override {
    if (event != kEventClick || src.control_id() != 1) return false;
    set_visible(false);
    return true;
  }
};

// ---------------------------------------------------------------- the password box

class PasswordFrame final : public TmtPanel {
 public:
  using TmtPanel::TmtPanel;
  int mode = 0;  // 0 join from the room list, 1 an invitation
  void on_show() override {
    enable(*this, 2, true);
    enable(*this, 3, true);
    set_text(*this, 1, "");
  }
  bool handle(Control& src, std::uint32_t event) override {
    if (event != kEventClick) return false;
    Bridge* x = b();
    if (src.control_id() == 2) {
      if (x && mode == 0) {
        // TMTJoinReq for the room list's selected row, with box.
        x->set_password(edit_text(*this, 1));
        x->join(x->view().selected_room, x->password());
      } else if (x) {
        x->log("password box: an invitation join (no TMTInviteReq exists offline)");
      }
      set_visible(false);
      return true;
    }
    if (src.control_id() == 3) {
      set_visible(false);
      return true;
    }
    return false;
  }
};

class BadPasswordFrame final : public TmtPanel {
 public:
  using TmtPanel::TmtPanel;
  // a 1 s timer; hides the message when it runs out.
  void on_show() override { timer_.start(1.0f); }
  void tick(float dt) override {
    if (visible() && timer_.expired(dt)) set_visible(false);
  }

 private:
  Timer timer_;
};

Panel* find(Control& root, std::uint32_t tag) { return frame_root::find(root, tag); }

}  // namespace

Bridge* bridge() { return g_bridge; }
void set_bridge(Bridge* x) { g_bridge = x; }
Choices& choices() { return g_choices; }
bool typing() { return g_typing; }

int persons_of(int i) {
  static constexpr int k[] = {2, 3, 4, 5, 10, 20};
  return i >= 0 && i < 6 ? k[i] : 0;
}
int minutes_of(int i) {
  static constexpr int k[] = {5, 10, 15, 20, 30};
  return i >= 0 && i < 5 ? k[i] : 0;
}
int fee_of(int i) {
  static constexpr int k[] = {10, 100, 1000, 5000, 10000, 50000, 100000};
  return i >= 0 && i < 7 ? k[i] : 0;
}

void register_tmt_panels() {
  static bool done = false;
  if (done) return;
  done = true;
  auto panel = [](std::uint32_t tag, auto make) { register_panel(tag, make); };
  panel(kList, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> { return std::make_unique<ListFrame>(p, n); });
  panel(kReview, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> { return std::make_unique<ReviewFrame>(p, n); });
  panel(kCreate, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> { return std::make_unique<CreateFrame>(p, n); });
  panel(kUsers, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> { return std::make_unique<UsersFrame>(p, n); });
  panel(kMaster, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> { return std::make_unique<MasterFrame>(p, n); });
  panel(kMember, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> { return std::make_unique<MemberFrame>(p, n); });
  panel(kRanking, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> { return std::make_unique<RankingFrame>(p, n); });
  panel(kMyRanking, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> { return std::make_unique<MyRankingFrame>(p, n); });
  panel(kFinal, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> { return std::make_unique<FinalFrame>(p, n); });
  panel(kTotal, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> { return std::make_unique<TotalFrame>(p, n); });
  panel(kPassword, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> { return std::make_unique<PasswordFrame>(p, n); });
  panel(kBadPassword, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Panel> { return std::make_unique<BadPasswordFrame>(p, n); });
  register_control(kListBox, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Control> { return std::make_unique<RoomListBox>(p, n); });
  register_control(kInfoListBox, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Control> { return std::make_unique<InfoListBox>(p, n); });
  register_control(kUserListBox, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Control> { return std::make_unique<UserListBox>(p, n); });
  register_control(kTotalListBox, [](Page& p, const assets::mpd::Node& n) -> std::unique_ptr<Control> { return std::make_unique<TotalListBox>(p, n); });
}

// (show at, hide).
bool message(UiRoot& ui, Control& root, std::uint32_t msg, int a, int bb, int c) {
  (void)c;
  Bridge* x = b();
  auto show = [&](int px, int py) { return frame_root::show_at(root, msg, {px, py}); };
  auto hide = [&] { frame_root::hide(root, msg); };
  switch (msg) {
    case kList:
      if (a == 1) {
        hide();
        if (x) x->set_flag(Flag::kListUp, 0);
      } else if (a == 2) {
        show(0, 0xF0);
        if (x) {
          x->list();          // TMTListReq
          x->clear_review();
          x->set_flag(Flag::kListUp, 1);
        }
      }
      return true;
    case kReview:
      if (a == 1) hide();
      else if (a == 2) show(0x140, 0xF0);
      return true;
    case kCreate:
      if (a == 1) {
        hide();
        g_create_open = false;
      } else if (a == 2) {
        show(0x15F, 0xF0);
        g_create_open = true;
      }
      return true;
    case kUsers:
      if (a == 1) hide();
      else if (a == 2) show(0xC3, 0xF0);
      return true;
    case kMaster:
    case kMember:
      if (a == 1) {
        if (msg == kMember) {
          if (auto* m = dynamic_cast<MemberFrame*>(find(root, msg))) m->hide_message();
        }
        hide();
        if (x) x->set_flag(Flag::kRoomUp, 0);
      } else if (a == 2) {
        show(0, 0xF0);
        if (x) x->set_flag(Flag::kRoomUp, 1);
      }
      return true;
    case kRanking:
    case kMyRanking:
      if (a == 1) {
        hide();
        if (x) {
          x->set_flag(Flag::kRankingUp, 0);
          x->stop_timer();
        }
      } else if (a == 2) {
        show(0, 0xF0);
        if (x) x->set_flag(Flag::kRankingUp, 1);
      }
      return true;
    case kFinal:
      if (a == 1) {
        hide();
        if (x) x->set_flag(Flag::kRoomUp, 1);
      } else if (a == 2) {
        show(0x13A, 0xF0);
      }
      return true;
    case kPassword:
      if (a == 1) {
        hide();
      } else if (a == 2) {
        // at the frame's own = (0x55, 0xF0), modal
        // mode b.
        if (auto* p = dynamic_cast<PasswordFrame*>(show(0x55, 0xF0))) p->mode = bb;
      }
      return true;
    case kBadPassword:
      if (a == 1) hide();
      else if (a == 2) show(0x55, 0xF0);
      return true;
    case kTotal:
      if (a == 1) hide();
      else if (a == 2) show(0x2D0, 0xF0);
      return true;
    case kUserListBox:  // shows the "owner tools" list class: no panel of that tag
      return true;
    default: return false;
  }
  (void)ui;
}

bool toggle_list(UiRoot& ui, Control& root) {
  Bridge* x = b();
  if (!x) return false;
  if (x->shop_open()) return false;
  if (x->flag(Flag::kRoomUp) == 1) return false;
  if (x->flag(Flag::kRankingUp) == 1) return false;
  Panel* list = find(root, kList);
  if (!list) return false;
  if (!list->visible()) {
    ui.broadcast(kList, 2, 0, 0);
  } else {
    ui.broadcast(kList, 1, 0, 0);
    ui.broadcast(kReview, 1, 0, 0);
    ui.broadcast(kCreate, 1, 0, 0);
  }
  return true;
}

// (tournament part)
void restore(UiRoot& ui) {
  Bridge* x = b();
  if (!x) return;
  if (x->flag(Flag::kListUp) != 0) {
    ui.broadcast(kList, 2, 0, 0);
    if (g_create_open) ui.broadcast(kCreate, 2, 0, 0);
  }
  if (x->flag(Flag::kRoomUp) != 0) {
    ui.broadcast(i_am_master(x->view()) ? kMaster : kMember, 2, 0, 0);
    ui.broadcast(kUsers, 2, 0, 0);
  }
  if (x->flag(Flag::kRankingUp) != 0) ui.broadcast(kRanking, 2, 0, 0);
  if (x->results_pending()) {
    x->chat(kTxtEnded);
    ui.broadcast(kRanking, 1, 0, 0);
    ui.broadcast(kMyRanking, 1, 0, 0);
    ui.broadcast(kFinal, 1, 0, 0);
    ui.broadcast(i_am_master(x->view()) ? kMaster : kMember, 2, 0, 0);
    ui.broadcast(kUsers, 2, 0, 0);
    x->clear_results_pending();
  }
}

void leave_confirmed(UiRoot& ui) {
  Bridge* x = b();
  if (!x) return;
  x->exit();
  x->set_flag(Flag::kRankingUp, 0);
  if (UiManager* m = ui.state_ui()) {
    for (Page* p : m->pages()) {
      if (!p) continue;
      if (Panel* s = p->find_panel(kMyRanking)) s->set_visible(false);
      if (Panel* s = p->find_panel(kRanking)) s->set_visible(false);
    }
  }
  ui.broadcast(kList, 2, 0, 0);
}

void zone_leave_reset() {
  Bridge* x = b();
  if (!x) return;
  if (x->flag(Flag::kRoomUp) != 0 || x->flag(Flag::kRankingUp) != 0) x->exit();
  x->set_flag(Flag::kListUp, 0);
  x->set_flag(Flag::kRoomUp, 0);
  x->set_flag(Flag::kRankingUp, 0);
  g_create_open = false;
  g_typing = false;
}

bool modal_filter(Control& root, const UiInput& in) {
  if (in.kind != UiInput::Kind::LButtonDown && in.kind != UiInput::Kind::LButtonUp &&
      in.kind != UiInput::Kind::LButtonDblClk && in.kind != UiInput::Kind::RButtonDown)
    return false;
  for (std::uint32_t tag : {kPassword, kBadPassword}) {
    Panel* p = find(root, tag);
    if (p && p->visible() && !p->screen_rect().contains(in.pt.x, in.pt.y)) return true;
  }
  return false;
}

}  // namespace fc::ui::tmt
