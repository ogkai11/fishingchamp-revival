#include "fl_main/main_game.h"

#include <nlohmann/json.hpp>

#include "engine/core/log.h"
#include "fl_2dui/managers/game_in_control.h"
#include "fl_2dui/ui_root.h"
#include "fl_main/client_session.h"
#include "fl_main/fl_app.h"

namespace fc {

MainGameHost::MainGameHost(const MainGameEnv& env, std::function<objects::AvatarModelMng*()> models,
                           scenario::WorldProbe* fallback)
    : env_(env), models_(std::move(models)), fallback_(fallback) {
  if (env_.session) {
    env_.session->on_fishing_event = [this](net::FishingEvent ev, std::int32_t obj, std::int32_t value) {
      if (MainGameProc* p = proc()) p->fishing_event(ev, obj, value);
    };
    env_.session->on_game_time = [this](int hour, int minute) {
      if (MainGameProc* p = proc()) p->game_time_changed(hour, minute);
    };
    env_.session->on_wear_item = [this](std::int32_t key, int slot) {
      if (MainGameProc* p = proc()) p->wear_item(key, slot);
    };
    env_.session->on_avatar_motion = [this](int row, std::int32_t obj) {
      if (MainGameProc* p = proc()) p->play_effect(row, obj);
    };
    env_.session->on_weather = [this](int type, int value) {
      if (MainGameProc* p = proc()) p->weather_changed(type, value);
    };
    env_.session->on_chat_line = [this](const std::string& text) {
      if (!env_.ui) return;
      if (auto* g = dynamic_cast<ui::GameInControl*>(env_.ui->state_ui())) g->system_line(text);
    };
    env_.session->on_fish_debug = [this](const std::vector<std::string>& w, std::string& err) {
      MainGameProc* p = proc();
      if (!p) {
        err = "fishing needs state 7";
        return false;
      }
      return p->debug_fishing(w, err);
    };
  }
  if (env_.app) env_.app->set_main_game_queries(this);
}

MainGameHost::~MainGameHost() {
  if (env_.session) {
    env_.session->on_fishing_event = nullptr;
    env_.session->on_game_time = nullptr;
    env_.session->on_wear_item = nullptr;
    env_.session->on_avatar_motion = nullptr;
    env_.session->on_weather = nullptr;
    env_.session->on_fish_debug = nullptr;
    env_.session->on_chat_line = nullptr;
  }
  if (env_.app) env_.app->set_main_game_queries(nullptr);
}

std::unique_ptr<Proc> MainGameHost::make_proc() {
  MainGameEnv e = env_;
  if (!e.models && models_) e.models = models_();
  return std::make_unique<MainGameProc>(e);
}

void MainGameHost::set_reel_scheme(int scheme) {
  env_.reel_scheme = scheme;
  if (MainGameProc* p = proc()) p->set_reel_scheme(scheme);
}

MainGameProc* MainGameHost::proc() const {
  if (!env_.app || env_.app->state() != FLApp::kMainGame) return nullptr;
  return dynamic_cast<MainGameProc*>(env_.app->proc());
}

std::optional<int> MainGameHost::local_avatar_state() const {
  MainGameProc* p = proc();
  if (!p || !p->ready()) return std::nullopt;
  return p->fsm_state();
}

std::optional<scenario::Point> MainGameHost::chair_screen_pos(int chair) {
  MainGameProc* p = proc();
  if (!p) return std::nullopt;
  const auto covered = [this](int x, int y) {
    if (!env_.ui || !env_.ui->created()) return false;
    for (const ui::Page* page : env_.ui->drawn_pages()) {
      if (page->covers({x, y})) return true;
    }
    return false;
  };
  if (chair >= 1000) {  // LUI: `pick` targets (NPCs, bait spot, cooking tiles)
    const auto t = p->lui_screen_pos(chair, covered);
    if (!t) return std::nullopt;
    return scenario::Point{t->first, t->second};
  }
  const auto pos = p->chair_screen_pos(chair, [this](int x, int y) {
    if (!env_.ui || !env_.ui->created()) return false;
    for (const ui::Page* page : env_.ui->drawn_pages()) {
      if (page->covers({x, y})) return true;
    }
    return false;
  });
  if (!pos) return std::nullopt;
  return scenario::Point{pos->first, pos->second};
}

std::optional<nlohmann::json> MainGameHost::query(std::string_view json_pointer) {
  if (json_pointer.rfind("/avatar", 0) == 0) {
    try {
      nlohmann::json j;
      MainGameProc* p = proc();
      j["avatar"] = p ? nlohmann::json::parse(p->avatar_json()) : nlohmann::json{{"ready", false}};
      const nlohmann::json::json_pointer ptr{std::string(json_pointer)};
      if (!j.contains(ptr)) return std::nullopt;
      return j.at(ptr);
    } catch (const std::exception&) {
      return std::nullopt;
    }
  }
  return fallback_ ? fallback_->query(json_pointer) : std::nullopt;
}

bool MainGameHost::local_avatar_busy() const {
  MainGameProc* p = proc();
  return p && p->ready() && p->busy();
}

// avatar (the tension system is on)
bool MainGameHost::local_avatar_flag_100() const {
  MainGameProc* p = proc();
  return p && p->ready() && p->tension_on();
}

// the "cannot quit while fishing" line.
void MainGameHost::system_chat_line(int type) {
  (void)type;
  if (env_.session) env_.session->system_chat(0x42);
}

}  // namespace fc
