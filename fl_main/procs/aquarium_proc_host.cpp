#include "fl_main/procs/aquarium_proc_host.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <format>

#include "engine/assets/aqu.h"
#include "engine/assets/vfs.h"
#include "engine/core/log.h"
#include "engine/render/ffp_device.h"
#include "fl_2dui/managers/aqua_control.h"
#include "fl_2dui/panels/aqua_panels.h"
#include "fl_2dui/panels/item_ui.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"
#include "fl_data/shop.h"
#include "fl_main/client_session.h"
#include "fl_main/fl_app.h"
#include "fl_main/procs/aquarium_proc.h"
#include "fl_main/procs/aquarium_scene.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/aqua_handlers.h"
#include "fl_network/handlers/item_handlers.h"

namespace fc {

namespace {

constexpr std::int32_t kBasicTank = 0xE0009;
// mode 2: the shop's preview window (0x243, 0xDE, 0x15C x 0xB4).
constexpr render::Viewport kShopPreview{0x243, 0xDE, 0x15C, 0xB4, 0.0f, 1.0f};
constexpr std::uint32_t kStatusPeriodMs = 600000;  // 10 minutes

}  // namespace

// The copy of the aquarium bag (saves it before a visit, restores it).
struct AquariumHost::SavedBag {
  std::array<net::FishEntry, net::PlayerInfo::kBagItems> fish{};
  std::uint8_t capacity = 0;
  std::array<net::AquaFishStats, 50> stats{};
};

AquariumHost::AquariumHost(const AquariumHostEnv& env) : env_(env), rng_(env.seed) {
  if (env_.ui) {
    env_.ui->aqua_factory = [this]() -> std::unique_ptr<ui::UiManager> {
      // selected character's aquarium (CharSlot, -1 -> 0)
      if (env_.session) {
        net::GameGlobals& g = env_.session->globals();
        int li = 0;
        if (g.selected_char < static_cast<std::uint32_t>(net::kCharSlots)) li = std::max(0, g.chars[g.selected_char].f60);
        env_.session->aqua_globals().ui.list_index = li;
      }
      return std::make_unique<ui::AquaControl>(*env_.ui, this);
    };
    env_.ui->box_text_hook = [this](int id, std::string& out) { return box_text(id, out); };
    env_.ui->box_ok_hook = [this](int id) { return box_ok(id); };
  }
}

AquariumHost::~AquariumHost() {
  if (env_.ui) {
    env_.ui->aqua_factory = nullptr;
    env_.ui->box_text_hook = nullptr;
    env_.ui->box_ok_hook = nullptr;
  }
}

std::unique_ptr<Proc> AquariumHost::make_proc() { return std::make_unique<AquariumProc>(this); }

ui::AquaControl* AquariumHost::control() const {
  return env_.ui ? dynamic_cast<ui::AquaControl*>(env_.ui->state_ui()) : nullptr;
}

// ---------------------------------------------------------------- the proc

// camera/light defaults, the form, UI state 5, the cursor,
// FLSoundMgr state 0xE (FLApp does it), the aquarium shop file.
void AquariumHost::proc_init(AquariumProc* proc) {
  proc_ = proc;
  camera_ = 0;
  if (env_.ui && env_.ui->created()) env_.ui->request_ui_state(5);
  if (env_.data && !aqua_shop_) {
    for (std::size_t i = 0; i < data::kShopZones.size(); ++i) {
      if (data::kShopZones[i] == 7) {
        aqua_shop_ = std::make_unique<data::ShopLists>(data::build_shop_lists(env_.data->shops[i], 0));
        log::linef("{} Load OK!.", env_.data->shops[i].file);
      }
    }
  }
}

void AquariumHost::proc_release() {
  free_scene();
  if (env_.ui) env_.ui->end_ui_state(5);
  proc_ = nullptr;
}

void AquariumHost::proc_mode_changed(int mode) {
  switch (mode) {
    case 6: {  // the tank view: with the selected (or the visited) aquarium
      const int li = list_index();
      std::int32_t item = exhibit() != 0 ? viewed_tank() : (li >= 0 && li < tank_count() ? tank(li).tank_item : kBasicTank);
      if (item == 0) item = kBasicTank;
      camera_ = 0;
      load_scene(item, true);
      break;
    }
    case 2: free_scene(); break;  // the shop: a preview loads when a tank is picked
    case 1:
    case 4: free_scene(); break;
    default: break;
  }
}

void AquariumHost::frame(float dt) {
  drain_events();
  const std::uint32_t now = now_ms();
  const int mode = proc_mode();
  if (mode == 6 || mode == 5) {
    aqua::AquaEnv env;
    env.tank = &tank_;
    env.rng = &rng_;
    env.time_ms = [this] { return now_ms(); };
    if (room_ && room_->loaded()) fish_.update(dt, env);
  }
  if (room_ && room_->loaded()) room_->update(dt, now, rng_);
  // the 10-minute AquaStatusReq while the select page shows (UI state 6 in the original's
  // terms = the aquarium UI's checks proc mode 6 and not exhibit)
  if (mode == 6 && exhibit() == 0 && status_time() != 0 && now - status_time() > kStatusPeriodMs) {
    const int li = list_index();
    if (li >= 0 && li < tank_count()) send_aqua_status(tank(li).key);
    if (env_.session) {
      env_.session->aqua_globals().ui.f4 = 0;
      env_.session->aqua_globals().ui.f8 = 0;
    }
    if (ui::AquaControl* c = control()) c->on_status_reply();
    set_status_time(now);
  }
  last_ms_ = now;
}

// modes 5/6 the room full screen, mode 2 in the shop's window.
void AquariumHost::render(render::FfpDevice& dev) {
  if (!room_ || !room_->loaded()) return;
  const int mode = proc_mode();
  if (mode == 6 || mode == 5) room_->draw(dev, camera_, fish_, nullptr);
  else if (mode == 2) room_->draw(dev, 0, fish_, &kShopPreview);
}

// ---------------------------------------------------------------- scene

void AquariumHost::free_scene() {
  room_.reset();
  fish_.clear();
  scene_item_ = 0;
}

bool AquariumHost::load_scene(std::int32_t tank_item, bool with_fish) {
  free_scene();
  if (!env_.vfs || !env_.data || !env_.device) return false;
  const ui::AquaTankItem it = this->tank_item(tank_item);
  const std::string aqu = it.valid && !it.aqu_file.empty() ? it.aqu_file : std::string("AQ_ST01.AQU");
  std::vector<std::uint8_t> bytes;
  std::string e;
  assets::AquFile file;
  if (!env_.vfs->read(assets::ArchiveId::Aquarium, aqu, bytes, e) || !assets::parse_aqu(bytes, file, e)) {
    log::linef("LoadAquarium {}: {}", aqu, e);
    return false;
  }
  aqua::AquTankFields fields = aqua::tank_fields_from_aqu(file);
  if (!tank_.init(fields, &e)) {
    log::linef("LoadAquarium {}: {}", aqu, e);  // "Uninitialized Aquarium Size!"
    return false;
  }
  room_ = std::make_unique<aqua::AquaRoom>();
  if (!room_->load(env_.device->d3d(), *env_.vfs, file, e)) {
    log::linef("LoadAquarium {}: {}", aqu, e);
    room_.reset();
    return false;
  }
  for (const std::string& w : room_->warnings()) log::linef("Aquarium warning: {}", w);
  scene_item_ = tank_item;
  std::vector<std::string> models;
  if (with_fish && env_.session) {
    // the fish of the aquarium bag (AddFish for each), exhibit filter by the tank size
    const net::GameGlobals& g = env_.session->globals();
    const net::AquaGlobals& a = env_.session->aqua_globals();
    std::optional<float> max_len;
    if (a.ui.exhibit != 0) max_len = static_cast<float>(it.max_length);
    bool any_dead = false;
    const std::vector<AquariumFish> list = aquarium_fish_list(g.player, a, env_.data->items.fish, max_len, &any_dead);
    env_.session->aqua_globals().ui.any_dead = any_dead ? 1 : 0;
    aqua::AquaEnv env;
    env.tank = &tank_;
    env.rng = &rng_;
    env.time_ms = [this] { return now_ms(); };
    for (const AquariumFish& f : list) {
      aqua::AquaFish::Spec spec = f.spec;
      if (!aqua_model_box(*env_.vfs, f.model_file, spec.box_min, spec.box_max, e)) {
        log::line(e);
        continue;
      }
      fish_.add_fish(spec, env);
      models.push_back(f.model_file);
    }
    fish_.number_fish();
  }
  room_->set_fish_models(env_.device->d3d(), *env_.vfs, models);
  // the size axes of the tank view (Main_Functional)
  if (ui::AquaControl* c = control(); c && c->current()) {
    if (auto* f = dynamic_cast<ui::AquaMainFunctionalPanel*>(c->current()->find_panel(ui::aqua::kMainFunctional))) {
      f->size_x = file.size_x;
      f->size_y = file.size_y;
      f->size_z = file.size_z;
    }
    c->camera_count = static_cast<std::int16_t>(std::max(1, std::min(room_->view_count(), 5)));
  }
  log::linef("LoadAquarium {}: {} objects, {} fish", aqu, file.objects.size(), fish_.size());
  return true;
}

// ---------------------------------------------------------------- handler events

void AquariumHost::drain_events() {
  if (!env_.session) return;
  auto& events = env_.session->aqua_globals().events;
  if (events.empty()) return;
  ui::AquaControl* c = control();
  for (const net::AquaUiEvent& ev : events) {
    if (!c) continue;
    switch (ev.call) {
      case net::AquaUiCall::kStatusRefresh: c->on_status_reply(); break;
      case net::AquaUiCall::kFeedRefresh: c->on_feed_reply(); break;
      case net::AquaUiCall::kWaterRefresh: c->on_water_reply(); break;
      case net::AquaUiCall::kUpgradeDone: c->on_upgrade_reply(); break;
      case net::AquaUiCall::kShowPage: c->show_status_page(ev.arg); break;
      case net::AquaUiCall::kViewEnter:  // the visited aquarium's tank view
        c->go_page(1);
        break;
      default: break;
    }
  }
  events.clear();
}

// ---------------------------------------------------------------- message boxes

// (the aquarium's texts)
bool AquariumHost::box_text(int id, std::string& out) {
  if (!env_.ui || !env_.session || env_.app->state() != FLApp::kAquarium) return false;
  auto s = [this](int n) { return std::string(env_.ui->string_text(n)); };
  ui::AquaControl* c = control();
  switch (id) {
    case 0x4D:  // "%s %d %s": STRINGDATA 7, the tank's limit, STRINGDATA 8
      out = std::format("{} {} {}", s(7), c ? c->max_length : 0, s(8));
      return true;
    case 1000:  // STRINGDATA 9 for the Basic aquarium, else STRINGDATA 10 + the name (A-L1C-05)
      if (c && c->list_pick != 0 && c->list_pick < tank_count()) out = std::format("{}{}?", s(10), tank(c->list_pick).name_cp949);
      else out = s(9);
      return true;
    case 0x3E9:  // STRINGDATA 11 + the price + STRINGDATA 12 (A-L1C-05)
      out = std::format("{} {} {}?", s(0xB), c ? c->feed_cost : 0, s(0xC));
      return true;
    default: return false;
  }
}

// (the aquarium's OK follow-ups)
bool AquariumHost::box_ok(int id) {
  if (!env_.session || !env_.app || env_.app->state() != FLApp::kAquarium) return false;
  switch (id) {
    case 99: confirm_add_favourite(); return true;
    case 0x65: confirm_recommend(); return true;
    case 0x66: {                                     // throw the dead fish away
      ui::AquaControl* c = control();
      if (c && c->aqua_sel > 0) {
        set_waiting(true);
        send_item_delete(0xF0000, 10, c->aqua_sel - 1);
        c->aqua_sel = 0;
      }
      return true;
    }
    case 0x67: confirm_replace_water(); return true;
    case 1000: select_aquarium(); return true;
    case 0x3E9: confirm_feed(); return true;
    default: return false;
  }
}

// another of my aquariums: the bag clears, AquaSelectReq, every tick and selection
// clears, the grid takes the new tank's capacity and fish limit (Basic Tank: 20 slots, 30 cm).
void AquariumHost::select_aquarium() {
  ui::AquaControl* c = control();
  if (!c || c->list_pick == list_index()) return;
  clear_aqua_bag();
  set_list_index(c->list_pick);
  send_aqua_select(c->list_pick);
  if (auto* net = dynamic_cast<ui::AquaSelectNetPanel*>(c->net_panel)) net->checks.fill(0);
  c->aqua_checks.fill(0);
  c->net_sel = c->aqua_sel = 0;
  const std::int32_t item = tank(c->list_pick).tank_item;
  ui::AquaSelectCheckPanel* check = nullptr;
  if (ui::Page* p = c->current()) check = dynamic_cast<ui::AquaSelectCheckPanel*>(p->find_panel(ui::aqua::kSelectCheck));
  if (item == kBasicTank) {
    if (check) check->set_capacity(0x14);
    c->max_length = 0x1E;
    return;
  }
  const ui::AquaTankItem it = tank_item(item);
  if (check) check->set_capacity(it.max_fish);
  c->max_length = it.max_length;
}

// ---------------------------------------------------------------- AquaGame: bags

int AquariumHost::net_capacity() const { return env_.session ? env_.session->globals().player.keep_net_capacity : 0; }

int AquariumHost::net_count() const {
  if (!env_.session) return 0;
  const net::PlayerInfo& p = env_.session->globals().player;
  int n = 0;  // filled slots below the capacity
  for (int i = 0; i < std::min<int>(p.keep_net_capacity, net::PlayerInfo::kBagItems); ++i) {
    if (p.keep_net[static_cast<std::size_t>(i)].fish_id != -1) ++n;
  }
  return n;
}

ui::AquaFishView AquariumHost::net_fish(int slot) const {
  ui::AquaFishView v;
  if (!env_.session || slot < 0 || slot >= net::PlayerInfo::kBagItems) return v;
  const net::FishEntry& f = env_.session->globals().player.keep_net[static_cast<std::size_t>(slot)];
  v.fish_id = f.fish_id;
  v.length_cm = f.length_cm;
  v.value = f.value;
  v.date = f.date;
  return v;
}

int AquariumHost::aqua_capacity() const { return env_.session ? env_.session->globals().player.aqua_fish_capacity : 0; }

int AquariumHost::aqua_count() const {
  if (!env_.session) return 0;
  const net::PlayerInfo& p = env_.session->globals().player;
  int n = 0;
  for (int i = 0; i < std::min<int>(p.aqua_fish_capacity, net::PlayerInfo::kBagItems); ++i) {
    if (p.aqua_fish[static_cast<std::size_t>(i)].fish_id != -1) ++n;
  }
  return n;
}

ui::AquaFishView AquariumHost::aqua_fish(int slot) const {
  ui::AquaFishView v;
  if (!env_.session || slot < 0 || slot >= net::PlayerInfo::kBagItems) return v;
  const net::FishEntry& f = env_.session->globals().player.aqua_fish[static_cast<std::size_t>(slot)];
  const net::AquaFishStats& s = env_.session->aqua_globals().fish_stats[static_cast<std::size_t>(slot)];
  v.fish_id = f.fish_id;
  v.length_cm = f.length_cm;
  v.value = f.value;
  v.date = f.date;
  v.freshness = s.freshness;
  v.f1c = s.f1c;
  v.food = s.food;
  return v;
}

void AquariumHost::clear_aqua_bag() {
  if (!env_.session) return;
  for (auto& f : env_.session->globals().player.aqua_fish) f = net::FishEntry{};
  env_.session->aqua_globals().fish_stats.fill(net::AquaFishStats{});
}

void AquariumHost::save_aqua_bag() {
  if (!env_.session) return;
  saved_ = std::make_unique<SavedBag>();
  saved_->fish = env_.session->globals().player.aqua_fish;
  saved_->capacity = env_.session->globals().player.aqua_fish_capacity;
  saved_->stats = env_.session->aqua_globals().fish_stats;
}

void AquariumHost::restore_aqua_bag() {
  if (!env_.session || !saved_) return;
  env_.session->globals().player.aqua_fish = saved_->fish;
  env_.session->globals().player.aqua_fish_capacity = saved_->capacity;
  env_.session->aqua_globals().fish_stats = saved_->stats;
  saved_.reset();
}

std::int64_t AquariumHost::gold() const {
  return env_.session ? env_.session->globals().player.info.gold : 0;  // (player info)
}

std::int64_t AquariumHost::cash() const {
  return env_.session ? env_.session->globals().player.info.second_currency : 0;
}

// ---------------------------------------------------------------- AquaGame: lists

namespace {
ui::AquaTankView view_of(const net::AquaEntry& e) {
  ui::AquaTankView v;
  v.key = e.key;
  v.tank_item = e.v04;
  v.name_cp949 = e.name;
  v.owner_cp949 = e.name2;
  v.v20 = e.v20;
  float w = 0.0f;
  std::memcpy(&w, &e.v24, sizeof(w));
  v.water = w;
  return v;
}
}  // namespace

int AquariumHost::tank_count() const {
  return env_.session ? static_cast<int>(env_.session->aqua_globals().my_aquariums.size()) : 0;
}

ui::AquaTankView AquariumHost::tank(int index) const {
  if (index < 0 || index >= tank_count()) return {};
  return view_of(env_.session->aqua_globals().my_aquariums[static_cast<std::size_t>(index)]);
}

int AquariumHost::ranking_count() const {
  return env_.session ? static_cast<int>(env_.session->aqua_globals().ui.rankings.size()) : 0;
}

ui::AquaTankView AquariumHost::ranking(int index) const {
  if (index < 0 || index >= ranking_count()) return {};
  return view_of(env_.session->aqua_globals().ui.rankings[static_cast<std::size_t>(index)]);
}

int AquariumHost::favourite_count() const {
  return env_.session ? static_cast<int>(env_.session->aqua_globals().favourites.size()) : 0;
}

ui::AquaTankView AquariumHost::favourite(int index) const {
  if (index < 0 || index >= favourite_count()) return {};
  return view_of(env_.session->aqua_globals().favourites[static_cast<std::size_t>(index)]);
}

// ---------------------------------------------------------------- AquaGame: tables

std::string AquariumHost::fish_name(int fish_id) const {
  if (!env_.data || fish_id < 0) return {};
  const data::FishRecord* r = env_.data->items.fish.find(static_cast<std::uint16_t>(fish_id));
  return r ? r->name : std::string();
}

int AquariumHost::fish_f5111(int fish_id) const {
  if (!env_.data || fish_id < 0) return 0;
  const data::FishRecord* r = env_.data->items.fish.find(static_cast<std::uint16_t>(fish_id));
  return r ? r->f5111 : 0;
}

int AquariumHost::fish_f5112(int fish_id) const {
  if (!env_.data || fish_id < 0) return 0;
  const data::FishRecord* r = env_.data->items.fish.find(static_cast<std::uint16_t>(fish_id));
  return r ? r->f5112 : 0;
}

// The ITEM.FOB getters on a tank item.
ui::AquaTankItem AquariumHost::tank_item(std::int32_t key) const {
  ui::AquaTankItem t;
  if (!env_.data || key <= 0) return t;
  const int i = env_.data->items.items.find_by_code(static_cast<std::uint32_t>(key));
  if (i < 0) return t;
  const data::ItemRecord& r = env_.data->items.items.records[static_cast<std::size_t>(i)];
  t.valid = true;
  t.name_cp949 = r.name;
  t.equip = r.key[0];
  t.level = r.key[2];
  t.max_length = static_cast<int>(r.v54);
  t.width = static_cast<int>(r.v50);
  t.height = static_cast<int>(r.v4c);
  t.max_fish = static_cast<int>(r.v58 & 0xFFFF);
  float len = 0.0f;
  std::memcpy(&len, &r.v5c, sizeof(len));      // (as float)
  t.length = len;
  t.theme_cp949 = r.s9c;
  t.price = static_cast<int>(r.v70);
  t.sale_price = static_cast<int>(r.v74);      // (A-L1C-05: the sale text field)
  t.aqu_file = r.model;                        // the AQU scene
  return t;
}

// on FLShop's AQUASHOP lists (category 1..15, slot).
std::int32_t AquariumHost::shop_key(int category, int index) const {
  if (!aqua_shop_ || category < 1 || category > static_cast<int>(aqua_shop_->lists.size())) return 0;
  const auto& list = aqua_shop_->lists[static_cast<std::size_t>(category - 1)];
  if (index < 0 || index >= static_cast<int>(list.size()) || !list[static_cast<std::size_t>(index)]) return 0;
  return static_cast<std::int32_t>(list[static_cast<std::size_t>(index)]->item_key);
}

const render::Texture* AquariumHost::item_icon(const std::string& name) {
  ui::items::ItemUi* iu = ui::items::ItemUi::get();
  return iu && !name.empty() ? iu->icon_texture(name) : nullptr;
}

const render::Texture* AquariumHost::fish_icon(int fish_id) {
  ui::items::ItemUi* iu = ui::items::ItemUi::get();
  return iu ? iu->fish_image(fish_id) : nullptr;  // (FISH)
}

const render::Texture* AquariumHost::fish_picture(int fish_id) {
  if (!env_.data || fish_id < 0) return nullptr;
  const data::FishRecord* r = env_.data->items.fish.find(static_cast<std::uint16_t>(fish_id));
  return r ? item_icon(r->image) : nullptr;  // (FISH)
}

const render::Texture* AquariumHost::dead_fish_icon() { return item_icon("DIEFISH.TGA"); }

const render::Texture* AquariumHost::common_texture(int n) {
  ui::items::ItemUi* iu = ui::items::ItemUi::get();
  return iu ? iu->common(n) : nullptr;
}

// the abuse-word check of aquarium names. The rewrite accepts any non-empty
// name (A-L1C-06; the world checks length and uniqueness again).
bool AquariumHost::name_allowed(const std::string& cp949) const { return !cp949.empty(); }

// ---------------------------------------------------------------- AquaGame: shared fields

#define FC_AQUA_UI (env_.session->aqua_globals().ui)
bool AquariumHost::waiting() const { return env_.session && FC_AQUA_UI.waiting; }
void AquariumHost::set_waiting(bool on) { if (env_.session) FC_AQUA_UI.waiting = on; }
int AquariumHost::pending() const { return env_.session ? FC_AQUA_UI.pending : 0; }
void AquariumHost::set_pending(int n) { if (env_.session) FC_AQUA_UI.pending = static_cast<std::uint16_t>(n); }
int AquariumHost::list_index() const { return env_.session ? FC_AQUA_UI.list_index : 0; }
void AquariumHost::set_list_index(int i) { if (env_.session) FC_AQUA_UI.list_index = i; }
int AquariumHost::feed(int i) const { return env_.session && i >= 0 && i < 3 ? FC_AQUA_UI.feed[static_cast<std::size_t>(i)] : 0; }
void AquariumHost::set_feed(int i, int v) {
  if (env_.session && i >= 0 && i < 3) FC_AQUA_UI.feed[static_cast<std::size_t>(i)] = static_cast<std::int16_t>(v);
}
int AquariumHost::exhibit() const { return env_.session ? FC_AQUA_UI.exhibit : 0; }
void AquariumHost::set_exhibit(int v) { if (env_.session) FC_AQUA_UI.exhibit = static_cast<std::uint8_t>(v); }
std::uint32_t AquariumHost::status_time() const { return env_.session ? FC_AQUA_UI.status_time : 0; }
void AquariumHost::set_status_time(std::uint32_t t) { if (env_.session) FC_AQUA_UI.status_time = t; }
int AquariumHost::page() const { return env_.session ? FC_AQUA_UI.page : 0; }
void AquariumHost::set_page(int p) { if (env_.session) FC_AQUA_UI.page = static_cast<std::int16_t>(p); }
std::uint32_t AquariumHost::viewed_key() const { return env_.session ? FC_AQUA_UI.viewed_key : 0; }
std::int32_t AquariumHost::viewed_tank() const { return env_.session ? FC_AQUA_UI.tank_item : 0; }
std::uint32_t AquariumHost::viewed_recommends() const { return env_.session ? FC_AQUA_UI.recommend : 0; }
#undef FC_AQUA_UI

std::uint32_t AquariumHost::now_ms() const { return env_.clock_ms ? env_.clock_ms() : 0; }

// ---------------------------------------------------------------- AquaGame: proc and state

void AquariumHost::set_proc_mode(int mode) {
  if (proc_) proc_->set_mode(mode);
}

int AquariumHost::proc_mode() const { return proc_ ? proc_->mode() : 0; }

// the shop's preview of a tank (no fish).
void AquariumHost::load_tank(std::int32_t tank_item) {
  if (tank_item == scene_item_ && room_) return;
  load_scene(tank_item, false);
}

// the selected character slot <- the player info, its
// aquarium list index, its aquarium bag copy; then state 4.
void AquariumHost::leave_to_char_select(int li) {
  if (!env_.session || !env_.app) return;
  net::GameGlobals& g = env_.session->globals();
  if (g.selected_char < static_cast<std::uint32_t>(net::kCharSlots)) {
    net::CharSlot& slot = g.chars[g.selected_char];
    const std::int32_t f60 = li;
    slot = g.player.info;
    slot.f60 = f60;
  }
  env_.app->set_state(FLApp::kCharChoice);
}

int AquariumHost::camera_count() const {
  const ui::AquaControl* c = control();
  return c ? c->camera_count : 5;
}

void AquariumHost::sound(int id) {
  if (env_.app) env_.app->sound().play_effect(id, false);
}

// ---------------------------------------------------------------- AquaGame: requests

void AquariumHost::send_item_move(int dst_c, int dst_slot, int src_c, int src_slot, int n) {
  (void)n;
  if (!env_.session) return;
  const net::SendResult r = net::send_item_move(env_.session->net(), dst_c, dst_slot, src_c, src_slot);
  log::linef("ItemMoveReq ({}, {}) <- ({}, {}){}", dst_c, dst_slot, src_c, src_slot,
             r == net::SendResult::kSent ? "" : " not sent (limiter slot 0)");
}

void AquariumHost::send_item_delete(std::int32_t key, int container, int slot) {
  if (!env_.session) return;
  net::msg::ItemDropReq m;
  m.item_uid = key;
  m.container = static_cast<std::uint8_t>(container);
  m.slot = static_cast<std::uint8_t>(slot);
  net::send_item_drop_req(env_.session->net(), m);
}

void AquariumHost::send_buy(std::int32_t item_key, int qty, const std::string& name_cp949) {
  if (!env_.session) return;
  net::msg::ItemBuyReq m;  // {AQUASHOP, 1, the typed name}
  m.shop_item_key = item_key;
  m.qty = static_cast<std::uint8_t>(qty);
  m.text_empty = name_cp949;
  net::send_item_buy_req(env_.session->net(), m);
}

void AquariumHost::send_aqua_select(int index) {
  if (env_.session) net::send_aqua_select(env_.session->net(), env_.session->globals(), env_.session->aqua_globals(), index);
}

void AquariumHost::send_aqua_status(std::uint32_t key) {
  if (env_.session) net::send_aqua_status(env_.session->net(), key);
}

void AquariumHost::send_aqua_upgrade(int index) {
  if (env_.session) net::send_aqua_upgrade(env_.session->net(), env_.session->aqua_globals(), index);
}

void AquariumHost::send_aqua_ranking() {
  if (env_.session) net::send_aqua_ranking_list(env_.session->net());
}

void AquariumHost::send_aqua_view(std::uint32_t key) {
  if (env_.session) net::send_aqua_view(env_.session->net(), key);
}

void AquariumHost::confirm_replace_water() {
  if (env_.session) net::aqua_confirm_replace_water(env_.session->net(), env_.session->aqua_globals());
}

void AquariumHost::confirm_feed() {
  if (env_.session) net::aqua_confirm_feed(env_.session->net(), env_.session->aqua_globals());
}

void AquariumHost::confirm_add_favourite() {
  if (env_.session) net::aqua_confirm_add_favourite(env_.session->net(), env_.session->aqua_globals());
}

void AquariumHost::confirm_recommend() {
  if (env_.session) net::aqua_confirm_recommend(env_.session->net(), env_.session->aqua_globals());
}

// ================================================================ AquariumProc

AquariumProc::~AquariumProc() = default;

bool AquariumProc::init() {
  if (host_) host_->proc_init(this);
  return true;
}

void AquariumProc::update(float dt) {
  if (host_) host_->frame(dt);
}

void AquariumProc::release() {
  if (host_) host_->proc_release();
}

void AquariumProc::render(render::FfpDevice& device) {
  if (host_) host_->render(device);
}

// a change of the sub-state runs its begin (mode 6: the scene load).
void AquariumProc::set_mode(int mode) {
  if (mode == mode_) return;
  mode_ = mode;
  if (host_) host_->proc_mode_changed(mode);
}

}  // namespace fc
