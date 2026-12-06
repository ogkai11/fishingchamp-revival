// The tournament windows (phase L4c): the FlCTournament* / FLCTMT_* frames of GameInUI.mpd and
// their MListBox subclasses, ported from FishingChamp.exe, plus the
// FLGameInControl parts that show them (cases 0x2082401..0x2082413, the T key / MENU 7
// toggle, the tournament part).
//
//   tag        class (GameInUI.mpd)              OnInit    OnShow    draw      tick      handler
//   0x2082401 FlCTournamentFrame (room list)
//   0x2072400 FlCTournamentFrameList cells / image, down, dbl
//   0x2082402 FlCTournamentRoomInfoFrame
//   0x2072401 FlCTournamentRoomInfoList cells / image
//   0x2082403 FlCTournamentMakeFrame (create)
//   0x2082404 FlCTournamentJoinUserFrame
//   0x2072402 FlCTournamentJoinUserList cells / image, down
//   0x2082405 FlCTournamentRoomFrame (master)
//   0x2082412 FlCTournamentUserFrame (member)
//   0x2082407 FlCTournament_Ranking_Frame
//   0x2082408 FlCTournament_MyRanking_Frame
//   0x2082409 FlCTournament_Final_Frame
//   0x2082413 FlCTournament_Total_Rank_Frame
//   0x2072403 FlCTournament_Total_List cells
//   0x2082410 FLCTMT_Password_Frame
//   0x2082411 FLCTMT_Password_Bad_Message
//
// The draws run with the panel pointer + 0xC and the handlers with + 0x30 (the MFrame sub-object
// layout), so their field offsets differ from the OnInit ones by those amounts; the ControlIDs
// below are the MPD ones (decimal in the file: 16 = 0x10 ...).
//
// fl_2dui sits below fl_network: the FLTournament data object (fl_network/handlers/tmt_state.h)
// and the TMT senders are reached through `Bridge` (fl_main/tmt_glue.* implements it).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace fc::ui {
class UiRoot;
class GameInControl;
class Control;
struct UiInput;
}  // namespace fc::ui

namespace fc::ui::tmt {

// Class tags (SH/a5/classes_exe.json).
inline constexpr std::uint32_t kList = 0x2082401;       // FlCTournamentFrame
inline constexpr std::uint32_t kReview = 0x2082402;     // FlCTournamentRoomInfoFrame
inline constexpr std::uint32_t kCreate = 0x2082403;     // FlCTournamentMakeFrame
inline constexpr std::uint32_t kUsers = 0x2082404;      // FlCTournamentJoinUserFrame
inline constexpr std::uint32_t kMaster = 0x2082405;     // FlCTournamentRoomFrame
inline constexpr std::uint32_t kRanking = 0x2082407;    // FlCTournament_Ranking_Frame (big)
inline constexpr std::uint32_t kMyRanking = 0x2082408;  // FlCTournament_MyRanking_Frame (small)
inline constexpr std::uint32_t kFinal = 0x2082409;      // FlCTournament_Final_Frame
inline constexpr std::uint32_t kPassword = 0x2082410;   // FLCTMT_Password_Frame
inline constexpr std::uint32_t kBadPassword = 0x2082411;  // FLCTMT_Password_Bad_Message
inline constexpr std::uint32_t kMember = 0x2082412;     // FlCTournamentUserFrame
inline constexpr std::uint32_t kTotal = 0x2082413;      // FlCTournament_Total_Rank_Frame
inline constexpr std::uint32_t kListBox = 0x2072400;    // FlCTournamentFrameList
inline constexpr std::uint32_t kInfoListBox = 0x2072401;   // FlCTournamentRoomInfoList
inline constexpr std::uint32_t kUserListBox = 0x2072402;   // FlCTournamentJoinUserList
inline constexpr std::uint32_t kTotalListBox = 0x2072403;  // FlCTournament_Total_List
inline constexpr int kTextLeaveConfirm = 0x7A;           // box 0x2089100: OK

// ---- what the panels read (a copy of FLTournament + the player info)
struct RoomRow {
  std::int32_t id = -1;
  std::string name;         // (cp949)
  int state = 0;            // 0 public, 1 private, 2 playing
};
struct RoomInfo {
  std::int32_t id = 0;
  std::string name, owner;
  int max_users = 0, minutes = 0, fee = 0, mode = 0, level_index = 9, is_private = 0;
};
struct User {               // rows (0x42 bytes)
  std::string name;
  int grade = 0;            // (1-based)
  int ready = 0;            // 0, 1 ready, 2 room master
};
struct Rank {               // rows (0x58 bytes)
  int rank = 0;
  std::string name;
  float score = 0;
  int count = 0, prize = 0, grade_index = 0;
};
struct Review {
  std::string owner;
  int a = 0, max_users = 0, minutes = 0, fee = 0, level_index = 0, mode = 0;
};
struct View {
  std::vector<RoomRow> rooms;
  RoomInfo room;
  std::vector<User> users;
  std::vector<Rank> ranks;
  Review review;
  std::string my_name;
  int my_grade = 1;
  int my_level = 1;
  std::uint32_t gold = 0;
  float clock_left = 0;     // what print (total - elapsed)
  int selected_room = 0;
};

// The FLTournament fields the frames set, by original offset.
enum class Flag : int {
  kListUp = 0x168,          // the room list is up
  kRoomUp = 0x16C,          // my room's frame is up
  kRankingUp = 0x170,       // the ranking is up
};

class Bridge {
 public:
  virtual ~Bridge() = default;
  virtual View view() const = 0;
  virtual int flag(Flag f) const = 0;
  virtual void set_flag(Flag f, int v) = 0;
  virtual void set_selected_room(int row) = 0;
  virtual void set_review_row(int row) = 0;
  virtual int review_row() const = 0;
  virtual void clear_review() = 0;
  virtual void clear_users() = 0;
  virtual void set_password(const std::string& cp949) = 0;
  virtual std::string password() const = 0;
  // The clock (display only).
  virtual bool timer_started() const = 0;
  virtual void start_timer() = 0;
  virtual void stop_timer() = 0;                 // (the elapsed time freezes)
  // ---- requests (the TMT senders; false = nothing was sent)
  virtual bool list() = 0;
  virtual bool review(std::int32_t room_id) = 0;
  virtual bool join(int row, const std::string& password) = 0;
  // behind the create panel's checks (net::tmt_create_room).
  virtual bool create(const std::string& name, const std::string& password, int level_index, int max_users,
                      int minutes, int fee, int mode) = 0;
  virtual bool ready(bool on) = 0;
  virtual bool start() = 0;
  virtual void exit() = 0;
  virtual bool purge(const std::string& name) = 0;
  // a system chat line.
  virtual void chat(int gamein_id) = 0;
  // MainGame: a shop tab is open.
  virtual bool shop_open() const = 0;
  virtual void set_shop_open(bool on) = 0;
  // TMTFinishNotify came while a shop was open (shows the result later).
  virtual bool results_pending() const = 0;
  virtual void clear_results_pending() = 0;
  virtual void log(const std::string& line) = 0;
};

Bridge* bridge();
void set_bridge(Bridge* b);

// The create panel's choices (globals level / persons / mode, name / time /
// fee). The room frames read them too.
struct Choices {
  int level = 9;    // 0..8 = lv 10..90, 9 = all
  int persons = 3;  // 0..5 -> 2, 3, 4, 5, 10, 20
  int mode = 1;
  int name = 0;     // TournamentName index
  int time = 0;     // 0..4 -> 5, 10, 15, 20, 30 min
  int fee = 0;      // 0..6 -> 10 .. 100000 ping
};
Choices& choices();
int persons_of(int index);
int minutes_of(int index);
int fee_of(int index);

// Registers the panel and list classes (idempotent; from register_game_in_panels).
void register_tmt_panels();

// the cases 0x2082401..0x2082413 (show positions, the FLTournament flags, the
// list request on show). True when `msg` is a tournament frame.
bool message(UiRoot& ui, Control& root, std::uint32_t msg, int a, int b, int c);
// T key and MENU 7 TOURNAMENT. True when it acted.
bool toggle_list(UiRoot& ui, Control& root);
// the tournament part (after the shop page): the frames that were up again and a
// pending result shown.
void restore(UiRoot& ui);
// the OK of box 0x2089100 text 0x7A (leave the running tournament).
void leave_confirmed(UiRoot& ui);
// in state 7 (the system menu's MAP-SELECT, AQUARIUM,
// CHARACTER-SELECT): a room or a running tournament is left, the three frame flags
// cleared (with 0).
void zone_leave_reset();
// the create panel's name / password box has the keyboard (the hotkeys wait).
bool typing();
// The modal frames (sub-object: the password box and its "wrong" message): while
// one is up, mouse presses outside it are swallowed. True = swallow this input.
bool modal_filter(Control& root, const UiInput& in);

}  // namespace fc::ui::tmt
