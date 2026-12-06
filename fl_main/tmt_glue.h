// L4c: the tournament windows (fl_2dui/panels/tmt_panels.*) bound to the client: implements
// ui::tmt::Bridge over net::GameGlobals::tmt (FLTournament, fl_network/handlers/tmt_state.h) and
// the TMT senders of fl_network/handlers/tmt_handlers. One instance, made by main.cpp.
#pragma once

#include "fl_2dui/panels/tmt_panels.h"

namespace fc {

class ClientSession;

class TmtGlue final : public ui::tmt::Bridge {
 public:
  explicit TmtGlue(ClientSession& session);
  ~TmtGlue() override;
  TmtGlue(const TmtGlue&) = delete;
  TmtGlue& operator=(const TmtGlue&) = delete;

  ui::tmt::View view() const override;
  int flag(ui::tmt::Flag f) const override;
  void set_flag(ui::tmt::Flag f, int v) override;
  void set_selected_room(int row) override;
  void set_review_row(int row) override;
  int review_row() const override;
  void clear_review() override;
  void clear_users() override;
  void set_password(const std::string& cp949) override;
  std::string password() const override;
  bool timer_started() const override;
  void start_timer() override;
  void stop_timer() override;
  bool list() override;
  bool review(std::int32_t room_id) override;
  bool join(int row, const std::string& password) override;
  bool create(const std::string& name, const std::string& password, int level_index, int max_users, int minutes,
              int fee, int mode) override;
  bool ready(bool on) override;
  bool start() override;
  void exit() override;
  bool purge(const std::string& name) override;
  void chat(int gamein_id) override;
  bool shop_open() const override;
  void set_shop_open(bool on) override;
  bool results_pending() const override;
  void clear_results_pending() override;
  void log(const std::string& line) override;

 private:
  ClientSession& session_;
};

}  // namespace fc
