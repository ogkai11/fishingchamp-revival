#include "fl_main/procs/main_game_proc.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <optional>

#include <nlohmann/json.hpp>

#include "engine/assets/vfs.h"
#include "engine/core/log.h"
#include "engine/core/msvc_rand.h"
#include "engine/core/text.h"
#include "engine/platform/dik.h"
#include "engine/platform/input.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "engine/render/model.h"
#include "fl_2dui/panels/game_in_items.h"
#include "fl_2dui/ui_root.h"
#include "fl_data/game_data.h"
#include "fl_main/client_session.h"
#include "fl_main/fl_app.h"
#include "fl_main/load_map.h"
#include "fl_main/procs/main_game_lui.h"  // LUI
#include "fl_main/procs/main_game_fight.h"
#include "fl_main/name_tag.h"
#include "fl_main/other_avatars_view.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/client_app.h"
#include "fl_network/handlers/fishing_handlers.h"
#include "fl_objects/avatar_model_mng.h"
#include "fl_objects/base_avatar.h"
#include "fl_objects/camera.h"
#include "fl_objects/cork_window.h"
#include "fl_objects/fishing/fishing_core.h"
#include "fl_objects/fishing/fishing_tables.h"
#include "fl_objects/fishing/net_adapter.h"
#include "fl_objects/fish_swim.h"
#include "fl_objects/fishing_visuals.h"
#include "fl_objects/my_avatar.h"
#include "fl_objects/fish_model.h"
#include "fl_objects/picking.h"
#include "fl_objects/world_scene.h"
#include "fl_sfx/world_effects.h"

namespace fc {
namespace {

namespace ob = fc::objects;

constexpr const char* kProcCpp = "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_MAIN\\Procedure\\FLMainGameProc.cpp";
constexpr const char* kPickedChairFile = "Models\\Item\\Etc\\Pickedchair_01.i3d";  // "%sPickedchair_01.i3d"
constexpr const char* kPickedChairClip = "Pickedchair_01";
constexpr float kCameraDragScale = 0.00437f;  // (x) * 0.00437
constexpr int kScreenW = 1024, kScreenH = 768;

// GAMEINMESSAGE ids of the texts prints (pointer table).
constexpr int kTextNeedRod = 0x14;      // "Need to equip a fishing rod before sitting."
constexpr int kTextSeatLevel = 0xC5;    // (seat 0x33 of map slot 0 below level 100)
constexpr int kTextSeatBlocked = 0x87;

// The avatar model behind MyAvatar's FSM (FLBaseAvatar).
class BodyAdapter final : public ob::MyAvatarBody {
 public:
  ob::BaseAvatar* body = nullptr;
  const net::GameGlobals* g = nullptr;
  void set_animation(int id, bool loop) override {
    if (body) body->set_animation(id, loop);
  }
  bool playing() const override { return body && body->body() && body->body()->playing(); }
  float frame() const override { return body && body->body() ? body->body()->clip_time().frame : 0.0f; }
  void set_fishing_mode(bool on) override {
    if (body) body->set_fishing_mode(on);
  }
  // rod / +4: a rod model exists (equipment slot 8 worn).
  bool has_rod() const override { return g && g->player.equipment[8].item_key != 0; }
};

// The avatar's Send*.
class NetAdapter final : public ob::MyAvatarNet {
 public:
  net::NetClient* net = nullptr;
  bool move(const ob::Vec3& from, const ob::Vec3& to, int mode) override {
    if (!(0.0f <= from.x && 0.0f <= from.z && 0.0f <= to.x && 0.0f <= to.z)) return false;
    net::msg::MoveReq m;
    // Wire order: the position the walk starts from (x, z,
    // y), then the target (x, z, y). The generated names to_* / from_* are the other way round
    // and their *_y fields hold z (O1 run 5: the first triple is the spawn point).
    m.to_x = from.x;
    m.to_y = from.z;
    m.to_z = from.y;
    m.from_x = to.x;
    m.from_y = to.z;
    m.from_z = to.y;
    m.mode = static_cast<std::uint8_t>(mode);
    if (net) net::send_move_req(*net, m);
    return true;
  }
  bool move_complete(const ob::Vec3& pos, bool flag) override {
    if (!(0.0f <= pos.x && 0.0f <= pos.z)) return false;
    net::msg::MoveCompleteReq m;
    m.x = pos.x;
    m.y = pos.z;  // holds z
    m.z = pos.y;
    m.mode = static_cast<std::uint8_t>(flag ? 3 : 0);  // -(flag != 0) & 3
    if (net) net::send_move_complete_req(*net, m);
    return true;
  }
  void take_chair(int seat) override {
    if (net) net::send_take_chair(*net, seat);
  }
};

}  // namespace

struct MainGameProc::Impl {
  MainGameEnv env;
  bool have_env = false;
  bool ok = false;

  fl_main::LoadedMap map;
  std::unique_ptr<render::TextureCache> textures;
  ob::WorldScene world;
  ob::FLCamera camera;
  std::unique_ptr<ob::BaseAvatar> body;
  BodyAdapter body_adapter;
  NetAdapter net_adapter;
  std::unique_ptr<ob::MyAvatarAnimPort> anim_port;
  std::unique_ptr<fishing::FishingCore> core;
  std::unique_ptr<ob::MyAvatar> avatar;
  std::unique_ptr<MainGameLui> lui;  // LUI: bait spot / NPC / cooking picks and activities
  ob::FishingVisuals visuals;  // G4a: cork, bait, cast cursor, line, CKWAVE (avatar)
  bool was_seated = false;
  float hp_regen_t = 0.0f;  // FIX5: FLMyAvatar
  std::unique_ptr<MainGameFight> fight;  // G4b: the fight HUD, panels, effects, sounds
  ob::CorkWindow cork_window;            // G4b: avatar, the cork mini window's 3D view
  bool auto_hook = false;                // G4b debug: hook the next bite
  std::optional<ob::Vec3> debug_cast;    // G4b debug: `front fish core cast` point (one cast)
  std::unique_ptr<render::ModelInstance> chair_marker;  // avatar (PickedChair)
  std::vector<int> chair_objects;  // seat -> FLM object index (MainGame)
  // L6c: the other avatars (FLOtherAvatar list) and every avatar's name tag.
  std::unique_ptr<fl_main::OtherAvatarsView> others;
  std::unique_ptr<fl_main::NameTags> name_tags;
  void create_others();
  // X1: the zone's effects (fl_sfx/world_effects.h) and the tournament effects already played.
  sfx::WorldEffects effects;
  std::uint64_t tmt_effects_seen = 0;
  std::vector<double> frame_wall;  // X1 `fx fps`: wall-clock seconds of the last frames
  void update_fx(float frame_dt, const fishing::FrameInput& in);
  std::optional<ob::Vec3> effect_anchor(std::int32_t object_id) const;
  void draw_name_tags(render::FfpDevice& dev);

  int hovered_seat = -1;     // MainGame
  bool chair_hover = false;
  int cursor = 0;            // FLMouse
  bool rdrag = false;
  int rdrag_x = 0;
  int mouse_x = 0, mouse_y = 0;
  // Mouse messages of this frame for the fishing core (cases 3/4/6/7).
  bool l_down = false, l_up = false, r_down = false, r_up = false;
  float dt = 0;
  std::uint64_t now_ms = 0;
  int hour = 12, minute = 0;
  fishing::Events ev;

  net::GameGlobals& g() const { return env.session->globals(); }
  void log_error(int line, const std::string& msg) const { log::linef("{}({}): ERROR: {}", kProcCpp, line, msg); }

  bool init();
  bool create_avatar(std::string& err);
  void dress();
  std::vector<ob::PickSphere> chair_spheres() const;
  std::vector<ob::PickSphere> height_mesh_spheres() const;
  int seat_of(int object) const;
  ob::ChairTarget chair_target(int seat) const;
  bool ui_blocks() const;
  bool pick_target(int x, int y);
  void hover(int x, int y);        // the pick part
  void set_cursor(int id);
  void drain_events();
  void handle_event(const fishing::Event& e);  // G4a: one fishing event
  void beginner_cue();
  void sync_core_inputs();                     // G4a: equipment, stats, cast point, cork row
  bool has_chemilight() const;
  float game_hour() const { return static_cast<float>(hour) + static_cast<float>(minute) / 60.0f; }
  ob::Vec3 avatar_pos() const { return avatar ? avatar->position() : ob::Vec3{}; }
};

MainGameProc::MainGameProc(MainGameHud* hud) : d_(std::make_unique<Impl>()) { d_->env.hud = hud; }

MainGameProc::MainGameProc(const MainGameEnv& env) : d_(std::make_unique<Impl>()) {
  d_->env = env;
  d_->have_env = env.app && env.session && env.vfs && env.data;
}

MainGameProc::~MainGameProc() = default;

bool MainGameProc::ready() const { return d_->ok; }
int MainGameProc::map_index() const { return d_->map.map_index; }

// ---------------------------------------------------------------- Init

bool MainGameProc::init() {
  if (!d_->have_env) {  // G1 skeleton (headless runs): only the HUD hooks
    if (d_->env.hud) d_->env.hud->begin();
    return true;
  }
  d_->ok = d_->init();
  if (!d_->ok) {
    d_->env.app->set_state(FLApp::kQuit);
    return false;
  }
  // the in-game UI (phase HUD's FLGameInControl; FrontScreens requested UI state 7).
  if (d_->env.hud) d_->env.hud->begin();
  return true;
}

bool MainGameProc::Impl::init() {
  std::string err;
  camera.set_aspect(static_cast<float>(kScreenH) / static_cast<float>(kScreenW));
  // SUN.INF and the world scene come with WorldScene::create below (R3).
  // the avatar model manager (FrontScreens initialised it once).
  if (!env.models) {
    log_error(0xE6, "Avatar Model Manager Init FAILED!");
    return false;
  }
  const net::GameGlobals& gg = g();
  const int row = std::clamp(gg.channel_row, 0, net::kChannelRows - 1);
  const int map_index = gg.channels[static_cast<std::size_t>(row)].map_index;
  if (!fl_main::load_map(*env.vfs, map_index, map, err)) {
    log_error(0xEF, "LoadMap FAILED! " + err);
    return false;
  }
  if (env.device) {
    textures = std::make_unique<render::TextureCache>();
    ob::WorldSource src;
    src.flm = &map.flm;
    for (const auto& p : map.tile_textures) src.tile_packs.push_back(p.loaded ? &p.itf : nullptr);
    if (!map.water_textures.empty() && map.water_textures[0].loaded) src.water = &map.water_textures[0].itf;
    if (!world.create(env.device->d3d(), *textures, *env.vfs, src, err)) {
      log_error(0xEF, "World scene creation FAILED! " + err);
      return false;
    }
    for (const auto& w : world.warnings()) log::line("MainGame world: " + w);
    // The original has ONE texture manager: LoadMap's calls (0 at the list start, the
    // object's before each map model) leave its colour-key flag as the last map model set
    // it, and the player object (CastingPt, cork, bait) is loaded after that. Our map and
    // avatar models use two caches, so carry the state over (A-G4A-07).
    if (env.models && env.models->texture_cache()) env.models->texture_cache()->set_color_key_mode(textures->color_key_mode());
  }
  chair_objects = map.chairs;
  // the player object.
  if (!create_avatar(err)) {
    log_error(0xF9, "Create Player FAILED! " + err);
    return false;
  }
  create_others();  // L6c
  {  // X1: FLParticleData, cookers, street lamps, shadow texture (FLTerrain)
    sfx::WorldEffects::Env fe;
    fe.device = env.device ? env.device->d3d() : nullptr;
    fe.vfs = env.vfs;
    fe.effects = &env.data->items.effects;
    fe.map = &map.flm;
    fe.wall_time = env.seed;
    effects.create(fe);
    // G4c simulates FLFish's FIGHTPTC burst (FishingVisuals::fight_particles) and draws the
    // FGTWAVE rings itself; X1 draws the burst instead of its own port.
    effects.set_fight_source([this] {
      sfx::FightSource src;
      if (const sfx::ParticleSystem* p = visuals.fight_particles()) src.systems.push_back({p, -1});
      return src;
    });
    for (const auto& w : effects.warnings()) log::line("MainGame effects: " + w);
    tmt_effects_seen = gg.tmt.effects_total;
  }
  // the sky and the sun for the clock (GameTimeNotify updates it).
  hour = gg.game_hour;
  minute = gg.game_minute;
  world.set_clock(hour, minute);
  log::linef("MainGame: map {} ({}), {} objects, {} chairs, spawn ({:.2f}, {:.2f}, {:.2f})", map.map_index,
             map.file_name, map.flm.objects.size(), chair_objects.size(), avatar_pos().x, avatar_pos().y,
             avatar_pos().z);
  return true;
}

// (new FLMyAvatar, spawn) and the
// tension init (the fishing core).
bool MainGameProc::Impl::create_avatar(std::string& err) {
  const net::GameGlobals& gg = g();
  const int char_idx = gg.zone_char_slot >= 1 ? gg.zone_char_slot - 1 : static_cast<int>(gg.selected_char);
  if (env.device) {
    body = std::make_unique<ob::BaseAvatar>();
    // The CHARACTER row = the character's slot (A-W2-08, as CharChoice).
    if (!body->init(*env.models, std::clamp(char_idx, 0, 3), err)) return false;
    body->set_idle_fallback(false);  // FLBaseAvatar (no SM000 fallback, A-G3-04)
    dress();
    // the PickedChair marker (Pickedchair_01.i3d, clip "Pickedchair_01", loop, hidden).
    std::string merr;
    if (auto res = env.models->load_resource(kPickedChairFile, merr)) {
      chair_marker = std::make_unique<render::ModelInstance>();
      if (chair_marker->create(env.device->d3d(), res, merr)) {
        if (!chair_marker->set_animation(kPickedChairClip, true)) log::line("PickedChair.i3d SetKeyFramer Fail!");
        chair_marker->set_visible(false);
      } else {
        chair_marker.reset();
      }
    }
    if (!chair_marker) log::line("PickedChair.i3d Load Fail! " + merr);
  }
  body_adapter.body = body.get();
  body_adapter.g = &gg;
  net_adapter.net = &env.session->net();

  // GCORE: the seated fishing states (FishingCore, docs/fishing.md).
  fishing::FishingConfig fc;
  fc.fish = &env.data->items.fish;
  fc.cork = &env.data->items.cork;
  fc.fighting = env.data->fighting;
  fc.object_id = gg.my_object_id;
  fc.char_type = std::clamp(char_idx, 0, 3);
  fc.control_scheme = env.reel_scheme;  // (A-Q1-01: --reel)
  // Every player's avatar gets the beginner flag. Its uses gate on the level: up to level 10 the
  // bite clip loops until the strike, and below level 21 the cork window shows when the cork is
  // inside the strike window. FIX9: it was never set, so beginners got one bite clip, an
  // automatic late miss and no cue.
  fc.beginner_flag = true;
  if (env.device) {
    // G4a: CastingPt.i3d, CKWAVE textures, the float / bait models (slots 10/11).
    ob::FishingVisuals::Init vi;
    vi.device = env.device->d3d();
    vi.textures = textures.get();
    vi.vfs = env.vfs;
    vi.models = env.models;
    std::string verr;
    if (!visuals.create(vi, verr)) log::line("MainGame fishing visuals: " + verr);
    for (int slot : {10, 11}) {
      const std::int32_t key = gg.player.equipment[static_cast<std::size_t>(slot)].item_key;
      const int idx = key ? env.models->find_item(static_cast<std::uint32_t>(key)) : -1;
      if (slot == 10) visuals.wear_bait(idx, false);
      else visuals.wear_float(idx, false);
    }
  }
  fc.cork_index = std::max(1, visuals.cork_row());  // (CORK.FOB row of the float)
  anim_port = std::make_unique<ob::MyAvatarAnimPort>(&body_adapter, [this] { return visuals.cork(); });
  core = std::make_unique<fishing::FishingCore>(fc, *anim_port, env.seed);
  core->player().level = gg.player.info.level;
  core->player().hp = gg.player.info.hp;
  core->player().max_hp = gg.player.info.hp_max;
  fight = std::make_unique<MainGameFight>(env, *core);  // G4b
  fight->set_cork_moved([this](int x, int y) { cork_window.set_frame_pos(x, y); });
  if (env.vfs) {  // FLCorkWindow
    std::string cerr;
    if (!cork_window.create(env.device ? env.device->d3d() : nullptr, *env.vfs, cerr)) {
      log::line("MainGame cork window: " + cerr);
    }
    const ui::Point cp = ui::fight::CorkWindowFramePanel::saved_pos();  // reads /64
    cork_window.set_frame_pos(cp.x, cp.y);
  }

  ob::MyAvatar::Config ac;
  ac.ground = [this](float x, float y, float z) {
    const fl_main::WalkSample s = fl_main::walk_sample(map, x, y, z);
    ob::GroundInfo gi;
    gi.on_height_mesh = s.on_height_mesh;
    gi.tile = s.tile;
    gi.y = s.y;
    gi.blocked = s.blocked;
    gi.cooking_area = s.cooking_area;
    return gi;
  };
  ac.net = &net_adapter;
  ac.body = &body_adapter;
  ac.camera = &camera;
  ac.core = core.get();
  ac.seed = env.seed;
  avatar = std::make_unique<ob::MyAvatar>(ac);
  // Spawn: (x, terrain height, z) of ZoneJoinReply.
  float y = assets::terrain_height(map.flm.terrain, gg.spawn_x, gg.spawn_z);
  if (y == assets::kNoHeight) y = 0;
  avatar->spawn({gg.spawn_x, y, gg.spawn_z});
  if (body) {
    body->set_world(avatar->world());
    body->animate(0);
  }
  MainGameLui::Env le;  // LUI
  le.session = env.session;
  le.ui = env.ui;
  le.map = &map;
  le.world = &world;
  le.avatar = avatar.get();
  le.core = core.get();
  le.seed = env.seed;
  lui = std::make_unique<MainGameLui>(le);
  return true;
}

// wear equipment slots 1..13 of the player info.
void MainGameProc::Impl::dress() {
  if (!body) return;
  const net::GameGlobals& gg = g();
  for (int slot = 1; slot < 0xE; ++slot) {
    const std::int32_t key = gg.player.equipment[static_cast<std::size_t>(slot)].item_key;
    std::string err;
    if (key == 0) {
      if (slot == 1 && !body->wear(1, -1, err)) log::line("Avatar wear default hair failed: " + err);
      continue;
    }
    const int idx = env.models->find_item(static_cast<std::uint32_t>(key));
    if (idx < 0) continue;
    const int cat = env.models->tables().items.records[static_cast<std::size_t>(idx)].category();
    if (cat < 1 || cat > 8) continue;  // 9.. (net, bait, float, hook, light) have no model
    if (!body->wear(cat, idx, err)) log::line("Avatar wear FAILED! " + err);
  }
}

void MainGameProc::wear_item(std::int32_t item_key, int slot) {
  Impl& d = *d_;
  if (!d.ok || !d.body) return;
  if (slot == 10 || slot == 11) {  // (bait) / (float), shown while seated
    const int idx = item_key ? d.env.models->find_item(static_cast<std::uint32_t>(item_key)) : -1;
    const bool seated = d.avatar && d.avatar->seated();
    if (slot == 10) d.visuals.wear_bait(idx, seated);
    else d.visuals.wear_float(idx, seated);
    return;
  }
  std::string err;
  if (item_key == 0) {
    if (slot >= 1 && slot <= 8) d.body->wear(slot, -1, err);  // the default / nothing
    return;
  }
  const int idx = d.env.models->find_item(static_cast<std::uint32_t>(item_key));
  if (idx < 0) return;
  const int cat = d.env.models->tables().items.records[static_cast<std::size_t>(idx)].category();
  if (cat >= 1 && cat <= 8 && !d.body->wear(cat, idx, err)) log::line("Avatar wear FAILED! " + err);
}

// ---------------------------------------------------------------- Release

void MainGameProc::release() {
  if (d_->env.hud) d_->env.hud->end();
  d_->lui.reset();
  d_->others.reset();     // L6c (unhooks the presence handlers)
  d_->name_tags.reset();
  d_->avatar.reset();
  d_->fight.reset();
  d_->core.reset();
  d_->chair_marker.reset();
  d_->body.reset();
  d_->ok = false;
}

// ---------------------------------------------------------------- input

bool MainGameProc::Impl::ui_blocks() const {
  // a modal UI (message box) is up (A-U1-02).
  return env.ui && env.ui->created() && env.ui->common().modal();
}

std::vector<ob::PickSphere> MainGameProc::Impl::chair_spheres() const {
  // LeHMap: the chairs of the area drawn last frame, in object order (lists).
  std::vector<ob::PickSphere> out;
  const auto& objs = world.objects().objects();
  for (int obj : chair_objects) {
    if (obj < 0 || obj >= static_cast<int>(objs.size())) continue;
    const ob::MapObject& o = objs[static_cast<std::size_t>(obj)];
    if (!o.visible || !o.inst) continue;
    out.push_back({obj, o.centre, o.radius});
  }
  return out;
}

std::vector<ob::PickSphere> MainGameProc::Impl::height_mesh_spheres() const {
  std::vector<ob::PickSphere> out;  // LeHMap (flag 0x10 objects drawn last frame)
  const auto& objs = world.objects().objects();
  for (const ob::MapObject& o : objs) {
    if (!o.visible || !(o.flags & assets::flm_flag::kHeightMesh)) continue;
    out.push_back({o.index, o.centre, o.radius});
  }
  return out;
}

int MainGameProc::Impl::seat_of(int object) const {
  for (std::size_t i = 0; i < chair_objects.size(); ++i) {
    if (chair_objects[i] == object) return static_cast<int>(i);
  }
  return -1;
}

ob::ChairTarget MainGameProc::Impl::chair_target(int seat) const {
  ob::ChairTarget c;
  if (seat < 0 || seat >= static_cast<int>(chair_objects.size())) return c;
  c.seat = seat;
  c.object = chair_objects[static_cast<std::size_t>(seat)];
  const auto& m = map.flm.objects[static_cast<std::size_t>(c.object)].matrix;  // object world
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) c.world.m[i][j] = m[static_cast<std::size_t>(i * 4 + j)];
  }
  return c;
}

// (the D3D cursor image CURSOR_%03d.BMP; blinking ids 2..9 alternate).
void MainGameProc::Impl::set_cursor(int id) {
  if (cursor == id) return;
  if ((cursor == 3 && id == 2) || (cursor == 5 && id == 4)) return;
  cursor = id;
}

// The hover part (every message, before the switch).
void MainGameProc::Impl::hover(int x, int y) {
  if (ui_blocks()) {
    hovered_seat = -1;
    if (chair_marker) chair_marker->set_visible(false);
    set_cursor(0);
    return;
  }
  int id = 0;
  if (avatar && !avatar->seated()) {
    chair_hover = false;
    const ob::Ray ray = ob::screen_ray(x, y, camera, kScreenW, kScreenH);
    const int obj = ob::pick_first_sphere(chair_spheres(), ray);
    if (obj >= 0) {
      chair_hover = true;
      const int seat = seat_of(obj);
      if (hovered_seat != seat) {
        hovered_seat = seat;
        if (chair_marker) {
          chair_marker->set_visible(true);
          chair_marker->set_world(chair_target(seat).world);
        }
      }
      id = 1;
      if (lui) lui->clear_hover();
    } else {
      // (bait name object), cook tiles, bait / NPC
      // spots: the collection and cooking lanes (cursors 2, 4, 6, 8).
      hovered_seat = -1;
      if (chair_marker) chair_marker->set_visible(false);
      if (lui) id = lui->hover(ray);  // LUI: bait spot 2, cooking tile 4, quest NPC 6, repair NPC 8
    }
  }
  set_cursor(id);
}

// what a left click in the world aims at.
bool MainGameProc::Impl::pick_target(int x, int y) {
  if (!avatar || ui_blocks() || avatar->sub() == ob::MyAvatar::kEmote) return false;
  avatar->clear_pick();
  const ob::Ray ray = ob::screen_ray(x, y, camera, kScreenW, kScreenH);
  const int obj = ob::pick_first_sphere(chair_spheres(), ray);
  if (obj >= 0) {
    const int seat = seat_of(obj);
    int text = kTextNeedRod;
    const net::GameGlobals& gg = g();
    if (gg.selected_server_slot != 0 || seat != 0x33 || gg.player.info.level > 99) {
      if (body_adapter.has_rod()) {  // (no event flag in the rewrite yet)
        avatar->set_chair_target(chair_target(seat));
        return true;
      }
    } else {
      text = kTextSeatLevel;
    }
    env.session->system_chat(text);
    return false;
  }
  if (lui) {  // LUI: the quest and repair NPCs
    const MainGameLui::Pick p = lui->pick(ray);
    if (p == MainGameLui::Pick::kHandled) return false;
    if (p == MainGameLui::Pick::kWalk) {
      if (chair_marker) chair_marker->set_visible(false);
      return true;
    }
  }
  if (auto p = ob::pick_height_mesh(map.flm, height_mesh_spheres(), ray)) {
    avatar->set_ground_target(*p);
    if (chair_marker) chair_marker->set_visible(false);
    return true;
  }
  if (chair_marker) chair_marker->set_visible(false);
  ob::Vec3 hit;
  std::vector<std::uint8_t> listed(map.flm.terrain.tiles.size(), 0);
  for (int t : world.terrain().visible_tiles()) {
    if (t >= 0 && t < static_cast<int>(listed.size())) listed[static_cast<std::size_t>(t)] = 1;
  }
  const bool any_listed = !world.terrain().visible_tiles().empty();
  const int tile = ob::pick_terrain(
      map.flm.terrain, ray, [&](int i) { return !any_listed || listed[static_cast<std::size_t>(i)] != 0; }, hit);
  if (tile < 0) return false;
  const std::int32_t attr = map.flm.terrain.tiles[static_cast<std::size_t>(tile)].attribute();
  avatar->set_cooking_click(attr / 100 == 4);
  if (attr == 1) {
    avatar->force_stop();
    return false;
  }
  avatar->set_ground_target(hit);
  return true;
}

void MainGameProc::mouse_message(int type, int x, int y, int z) {
  Impl& d = *d_;
  if (!d.ok || !d.avatar) return;
  d.mouse_x = x;
  d.mouse_y = y;
  d.hover(x, y);
  switch (type) {
    case 1:
      if (d.rdrag) {
        d.camera.rotate(static_cast<float>(x - d.rdrag_x) * kCameraDragScale);
        d.rdrag_x = x;
      }
      break;  // (aim while seated) is the fishing core's cursor input
    case 2:
      d.camera.zoom(z > 0);
      break;
    case 3: {
      bool picked = false;
      d.avatar->lbutton_down(x, y, [&d, &picked, x, y] { return picked = d.pick_target(x, y); });
      if (d.lui) d.lui->clicked(picked);
      d.l_down = true;
      break;
    }
    case 4:
      d.l_up = true;  // (the fishing core's click)
      break;
    case 6:
      d.rdrag_x = x;
      d.rdrag = true;
      d.r_down = true;
      break;
    case 7:
      d.rdrag = false;
      d.r_up = true;
      break;
    default:
      break;
  }
}

// (the G3 part; the hot keys belong to the HUD)
void MainGameProc::per_frame() {
  Impl& d = *d_;
  if (d.env.hud) d.env.hud->per_frame();
  if (!d.ok || !d.avatar || !d.env.input) return;
  // Ctrl (DIK 0x1D, keyboard "pressed") stands up while seated
  // toggles walking / running otherwise.
  if (d.env.input->keyboard().pressed(platform::dik::LCONTROL)) {
    if (d.avatar->seated()) stand_up();
    else d.avatar->toggle_run();
  }
}

// (Ctrl) / (STAND UP): leave the chair.
void MainGameProc::stand_up() {
  Impl& d = *d_;
  if (!d.ok || !d.avatar || !d.avatar->seated()) return;
  const int s = d.avatar->state();
  if (s == fishing::kHookSet) return;  // S5: refused
  if (s == fishing::kFight) {
    // S6: gives the fight up (FightingFinishReq 0).
    if (d.fight) d.fight->give_up();
    return;
  }
  // tension off, cast cursor hidden, line HUD off
  // the camera back to mode 0.
  d.visuals.show_cursor(false);
  d.debug_cast.reset();
  d.cork_window.set_visible(false);
  d.env.app->ui_broadcast(0x2082130, 1, 0, 0);  // ... and the frame hidden
  d.camera.set_mode(0);
  d.camera.update(d.avatar->position(), d.avatar->forward());
  net::send_rise_chair(d.env.session->net());
}

// ---------------------------------------------------------------- Update

void MainGameProc::update(float dt) {
  Impl& d = *d_;
  if (!d.ok) return;
  d.dt = dt;
  d.now_ms += static_cast<std::uint64_t>(dt * 1000.0f + 0.5f);
  d.world.update(dt);  // NPC idle clips (loop), sky
  // The avatars: FSM tick, then animate (frames = dt * 30).
  fishing::FrameInput in;
  in.dt = dt;
  in.cursor_x = d.mouse_x;
  in.cursor_y = d.mouse_y;
  in.lbutton_down = d.l_down;
  in.lbutton_up = d.l_up;
  in.rbutton_down = d.r_down;
  in.rbutton_up = d.r_up;
  in.game_hour = d.game_hour();
  // G4a: time(NULL) for the original's srand(time()) sites. The fixed-step test runs use the
  // app's own clock so a seeded run repeats (A-G4A-04).
  in.wall_time = static_cast<std::uint32_t>(d.now_ms / 1000);
  if (d.avatar) {
    ob::Vec3 cam = d.camera.dir();
    cam.y = 0.0f;
    in.aim_facing_positive = 0.0f < ob::dot(ob::normalize(cam), ob::forward_of(d.avatar->seated_world()));
  }
  if (d.env.input && d.avatar && d.avatar->seated()) {
    auto& kb = d.env.input->keyboard();
    for (int k = 1; k < 256; ++k) {
      const auto key = static_cast<platform::Dik>(k);
      if (kb.live_down(key)) in.key_down.set(static_cast<std::size_t>(k));
    }
    // LeInputDI8 "pressed" of the keys the fishing code reads: Space
    // W / UP, S / DOWN, 1 (fight block).
    for (int k : {fishing::dik::kSpace, fishing::dik::kW, fishing::dik::kUp, fishing::dik::kS,
                  fishing::dik::kDown, fishing::dik::k1}) {
      if (kb.pressed(static_cast<platform::Dik>(k))) in.key_pressed.set(static_cast<std::size_t>(k));
    }
  }
  d.l_down = d.l_up = d.r_down = d.r_up = false;
  d.sync_core_inputs();
  const int fsm_before = d.avatar ? d.avatar->state() : 0;
  if (d.fight && d.avatar && d.avatar->seated()) d.fight->fill_input(in);  // G4b: Generate snapshot, W key
  if (d.avatar) d.avatar->update(dt, in, d.ev);
  // FIX5 (A-FIX5-03): the else branch of avatar (no fight running): the
  // timer adds dt; s (ctor) it restarts at 0 and the HP grows by
  // clamped to the maximum.
  if (d.avatar && !(d.core && d.core->tension_running())) {
    d.hp_regen_t += dt;
    if (0.4f <= d.hp_regen_t) {
      d.hp_regen_t = 0.0f;
      net::CharSlot& me = d.env.session->globals().player.info;
      me.hp = std::min(me.hp + 1, me.hp_max);
    }
  }
  // G4b extra test path (`front fish core hook`): hook the next bite without the strike gesture.
  if (d.auto_hook && d.core && d.core->state() == fishing::kBite && d.core->debug_force_hook(d.ev)) {
    d.auto_hook = false;
    log::line("MainGame: debug hook (front fish core hook): StrikeFishTrade 1");
  }
  // (S6 begin): the fighting sound bank; S6 end releases it.
  if (d.avatar && d.avatar->state() == fishing::kFight && fsm_before != fishing::kFight) d.env.app->sound().load_fighting();
  d.drain_events();
  if (d.fight) d.fight->after_update(dt);  // G4b
  if (d.avatar && d.avatar->seated() && !d.was_seated) {
    d.visuals.seat(d.avatar->seated_world());  // seated forward
  }
  d.was_seated = d.avatar && d.avatar->seated();
  const int line_mode = d.core && d.was_seated ? d.core->line_mode() : 6;
  d.visuals.advance_cursor(dt, line_mode);
  if (d.lui) d.lui->update(fsm_before);  // LUI: collection branch, cooking-area stop
  if (d.body) {
    d.body->set_world(d.avatar->world());
    // the rod and bag ride while the cork has landed.
    d.body->set_cast_world(d.avatar->cast_world_active() ? &d.avatar->cast_world() : nullptr);
    d.body->animate_seconds(dt);
    if (d.was_seated) d.visuals.update(dt, *d.body, line_mode, d.game_hour(), d.has_chemilight(), in.wall_time);
  }
  if (d.avatar) {  // FLCorkWindow update every frame
    ob::CorkWindow::Input ci;
    ci.cork = d.visuals.cork();
    ci.cast_world = d.avatar->cast_world();
    ci.game_hour = d.game_hour();
    ci.ambient = d.world.sun().ambient();
    ci.water = d.world.water_texture();
    d.cork_window.update(ci);
  }
  d.beginner_cue();
  if (d.others) d.others->update(dt, in.game_hour);  // L6c: the other avatars (list)
  d.update_fx(dt, in);  // X1
  if (d.chair_marker && d.chair_marker->visible()) d.chair_marker->advance_seconds(dt);
}

// G4a: what the core reads from the player info every frame (slots 10/11/12, the rod's
// keep-net room, level, stats), and the cast point =
// the cast cursor's position (reads world).
void MainGameProc::Impl::sync_core_inputs() {
  if (!core) return;
  const net::GameGlobals& gg = g();
  const auto& eq = gg.player.equipment;
  fishing::CastEquipment& ce = core->equipment();
  ce.slot10 = eq[10].item_key != 0;
  ce.slot11 = eq[11].item_key != 0;
  ce.slot12 = eq[12].item_key != 0;
  ce.rod_value = eq[8].durability;
  bool room = false;  // a -1 entry within the keep-net capacity
  const int cap = std::min<int>(gg.player.keep_net_capacity, net::PlayerInfo::kBagItems);
  for (int i = 0; i < cap && !room; ++i) room = gg.player.keep_net[static_cast<std::size_t>(i)].fish_id == -1;
  ce.keep_net_free = room;
  fishing::PlayerStats& ps = core->player();
  ps.level = gg.player.info.level;
  ps.s0 = gg.player.info.strength;
  ps.s1 = gg.player.info.luck;
  ps.s2 = gg.player.info.focus_power;
  ps.s3 = gg.player.info.focus_rate;
  if (!core->tension_running()) {  // the fight owns the HP while it runs (G4b)
    ps.hp = gg.player.info.hp;
    ps.max_hp = gg.player.info.hp_max;
  }
  if (debug_cast) {  // G4b extra test path: the point `front fish core cast` chose (until stand-up)
    core->set_cast_point(debug_cast->x, debug_cast->z);
  } else if (avatar && avatar->seated() && visuals.cursor()) {
    const ob::Vec3 c = visuals.cursor_point();
    core->set_cast_point(c.x, c.z);
  }
}

// (the cue part): with the beginner flag, below level 21, outside the
// aquarium, while the bite-wait clip 0xF plays and the cork's bite clip runs, the cork window's
// hint shows whether the cork frame is inside its strike window (3) or not (2); skipped at night
// without a chemilight like the cork itself.
void MainGameProc::Impl::beginner_cue() {
  if (!core || !fight || !avatar || !avatar->seated()) return;
  const render::ModelInstance* cork = visuals.cork();
  if (!core->config().beginner_flag || !cork || !cork->playing()) return;
  if (core->player().level >= 0x15 || core->anim() != fishing::tables::anim::kBiteWait) return;
  if (!has_chemilight() && ob::night_hour(game_hour())) return;
  const float f = cork->clip_time().frame;
  const fishing::CorkBiteState& cb = core->cork();
  fight->panel_message(0xDB3C48, (f <= cb.win_min || cb.win_max <= f) ? 2 : 3);
}

// on the light object: chemilights in use (the ItemUse light, phase G6).
bool MainGameProc::Impl::has_chemilight() const { return env.session->chemilight_count() > 0; }

// The fishing core's output: messages through the original senders, then every event.
void MainGameProc::Impl::drain_events() {
  if (!ev.messages.empty()) fishing::send_all(env.session->net(), ev.messages);
  for (const fishing::Event& e : ev.events) handle_event(e);
  ev.clear();
}

void MainGameProc::Impl::handle_event(const fishing::Event& e) {
  if (e.kind == fishing::Ev::kFishState && core) {
    // G4c: FLFish's state lists: the hooked state swims.
    const fishing::FishOnHook& f = core->fish();
    visuals.fish_state(e.a, ob::SwimFish{f.fish_id, f.size_group, f.size_rank, f.flag28},
                       static_cast<std::uint32_t>(now_ms / 1000));  // time(NULL), A-G4A-04
    if (e.a == 2 && e.b == 0 && avatar) {
      // FIX3: the fish model in the hand (FLFish).
      ob::FishingVisuals::FishLift l;
      l.group = f.size_group;
      l.fish_id = f.fish_id;
      l.size = f.raw_size;
      if (env.models && f.fish_id >= 0) l.rec = env.models->tables().fish.find(static_cast<std::uint16_t>(f.fish_id));
      l.avatar_world = avatar->world();
      l.seated_world = avatar->seated_world();
      l.main_game = true;
      visuals.fish_lift(l);
    } else if (e.a == 2 && e.b == 1) {
      visuals.fish_lift_play_once();
    }
  }
  if (e.kind == fishing::Ev::kRodVisible) {
    // FIX3: avatar -> +4 (the shown rod model).
    if (body && body->rod()) body->rod()->set_visible(e.a != 0);
    log::linef("MainGame: rod model {} (S8, avatar +0xA7C -> +4 +0xA0)", e.a != 0 ? "shown" : "hidden");
    return;
  }
  if (fight && fight->on_event(e)) return;  // G4b: sounds (Play-while-playing), effects, fight keys, hints
  SoundHook& snd = env.app->sound();
  switch (e.kind) {
    case fishing::Ev::kAvatarAnim:
      // The avatar clip already went through the AnimationPort.: the cast (S3 begin)
      // fades the BGM out.
      if (e.a >= fishing::tables::anim::kCastBase && e.a <= fishing::tables::anim::kCastBoss) snd.bgm_fade_out();
      break;
    case fishing::Ev::kCamera:
      camera.set_mode(e.a);
      if (avatar) camera.update(avatar->position(), avatar->forward());
      break;
    case fishing::Ev::kUi:
      // UI 0x2082130 2 / 1 (hiding also runs).
      if (e.a == 0x2082130) {
        cork_window.set_visible(e.b == 2);
        if (e.b != 2) {  // 64 (the frame's last drop, G4c)
          const ui::Point p = ui::fight::CorkWindowFramePanel::saved_pos();
          cork_window.set_frame_pos(p.x, p.y);
        }
      }
      // Ids > are panels the original looks up by address (cork window, bite
      // cue, boss): G4b's HUD. The rest are UI broadcasts.
      // (G4b, A-G4B-08: only are addresses; the GameInUI tags 0x2082xxx go out.)
      if (e.a < 0xDB0000 || e.a > 0xDBFFFF) env.app->ui_broadcast(static_cast<std::uint32_t>(e.a), e.b, 0, 0);
      else if (fight) fight->panel_message(e.a, e.b);  // G4b: cork window, bite cue
      break;
    case fishing::Ev::kText:
      if (e.a < 0x1000) env.session->system_chat(e.a);
      break;
    case fishing::Ev::kLog:
      log::line(e.s);
      break;
    // ---- G4a: models, line, cursor, ring
    case fishing::Ev::kVisibility:
      visuals.set_visibility(e.a, body.get());
      break;
    case fishing::Ev::kCastCursor:
      visuals.show_cursor(e.a != 0);
      break;
    case fishing::Ev::kCorkClip:  // on the cork: already played through the AnimationPort
      break;
    case fishing::Ev::kCorkWave:
      if (e.a != 0 && core) visuals.wave_begin(e.f, core->cast_x(), core->cast_z());
      else visuals.wave_end();
      break;
    case fishing::Ev::kAvatarYaw:  // aim (b = 0 step, 1 clamp)
      if (avatar) visuals.aim_turn(avatar->seated_world(), e.f, e.b != 0);
      break;
    case fishing::Ev::kTurnToCork:
      if (!avatar || !core) break;
      if (e.a == 0) visuals.cursor_reset(avatar->seated_world(), core->aim_angle());
      else avatar->turn_to_cast_point({core->cast_x(), fishing::tables::kCorkLandingY, core->cast_z()});
      break;
    case fishing::Ev::kCursorMode:  // FLMouse cursor mode (hardware cursor images: later phase)
      set_cursor(e.a == 1 ? 0 : cursor);
      break;
    // ---- sounds (S1's FLSoundMgr)
    case fishing::Ev::kSound:
      snd.play_effect(e.a, e.b != 0);
      break;
    case fishing::Ev::kSoundStop:
      snd.stop_effect(e.a);
      break;
    case fishing::Ev::kSoundLoop:
      snd.play_stream_exclusive(e.a);
      break;
    case fishing::Ev::kSfx:  // (SFXE\SFX%02d)
      snd.play_sfx(e.a);
      break;
    case fishing::Ev::kFightSound:  // (the bank is loaded at S6 begin)
      snd.play_fighting(e.a, e.b != 0);
      break;
    case fishing::Ev::kFightSoundStop:  // (-1: all)
      if (e.a < 0) snd.release_fighting();
      else snd.stop_fighting(e.a);
      break;
    // ---- not drawn yet: logged so runs show them (A-G4A-05)
    case fishing::Ev::kTip:       // (guide popup)
      log::linef("Fishing tip {}", e.a);
      break;
    case fishing::Ev::kAnnounce:  // (EFFECT.FOB effect, FL_SFX: X1)
      log::linef("Fishing effect {}", e.a);
      break;
    case fishing::Ev::kAvatarStep:  // S7's arc back from the chair
      if (avatar) avatar->rise_step(e.f);
      break;
    // kHint (the guide object's fields) and kFishState (FLFish) are MainGameFight's.
    default:
      break;
  }
}

// ---------------------------------------------------------------- handlers

void MainGameProc::fishing_event(net::FishingEvent e, std::int32_t object_id, std::int32_t value) {
  Impl& d = *d_;
  if (!d.ok || !d.avatar) return;
  const net::GameGlobals& gg = d.g();
  const bool me = object_id == gg.my_object_id;
  switch (e) {
    case net::FishingEvent::kTakeChairReply:  // (every status)
      if (!me) break;
      d.avatar->on_take_chair_reply(value);
      if (value == 1) {
        // (collection marker), no chair hover.
        d.chair_hover = false;
      }
      break;
    case net::FishingEvent::kRiseChair:  // (seat = the notify flag)
      if (me) d.avatar->on_rise_chair(d.chair_target(value), d.ev);
      break;
    case net::FishingEvent::kCorkLanded:
      if (me && d.core) {
        d.core->on_throw_cork_reply(1, static_cast<float>(d.hour) + d.minute / 60.0f,
                                    d.env.session->chemilight_count() > 0, d.ev);
      }
      break;
    case net::FishingEvent::kBite:
      if (me && d.core) {
        const int anim = d.core->anim();
        d.core->on_bite(object_id, gg.fishing.bite_a, static_cast<std::uint32_t>(value), gg.fishing.bite_size_raw, d.ev);
        // a bite that is not ignored (reel-in clip 0x11) and not fish 94
        // copies into the avatar world unless the impatience clip 0xD plays.
        namespace A = fishing::tables::anim;
        // (G4c): the hooked fish's swim frame at the cast point, turned to the
        // avatar's forward before the copy below; fish 94 is the boss lane (A-GC-07).
        if (anim != A::kReelIn && value != 0x5E && d.avatar->seated()) {
          d.visuals.set_fish_frame(d.avatar->world(), {d.core->cast_x(), fishing::tables::kCorkLandingY, d.core->cast_z()});
        }
        if (anim != A::kReelIn && anim != A::kImpatient && value != 0x5E && d.avatar->seated()) d.avatar->restore_cast_world();
      }
      break;
    case net::FishingEvent::kFightStart:
      if (me && d.core) {
        fishing::StrikeReplyData r;
        r.fish_id = gg.fishing.strike_fish_id;
        r.size = gg.fishing.strike_size;
        r.gauge_a = static_cast<std::int16_t>(gg.fishing.gauge_a);
        r.gauge_b = gg.fishing.gauge_b;
        r.p0 = static_cast<std::uint16_t>(gg.fishing.strike_p_raw[0]);
        r.p1 = static_cast<std::uint16_t>(gg.fishing.strike_p_raw[1]);
        r.p2 = static_cast<std::uint16_t>(gg.fishing.strike_p_raw[2]);
        r.p3 = static_cast<std::uint16_t>(gg.fishing.strike_p_raw[3]);
        r.p4 = static_cast<std::int16_t>(gg.fishing.strike_p_raw[4]);
        r.flag = static_cast<std::uint8_t>(gg.fishing.strike_flag_raw);
        d.core->on_strike_reply(r, d.ev);
      }
      break;
    case net::FishingEvent::kCaught:
    case net::FishingEvent::kLost:
    case net::FishingEvent::kFinishError:
      if (me && d.core) {
        fishing::CatchRecord rec;
        rec.fish_id = gg.fishing.last_catch.fish_id;
        rec.length_cm = gg.fishing.last_catch.length_cm;
        rec.caught_time = gg.fishing.last_catch.caught_time;
        rec.value = gg.fishing.last_catch.value;
        rec.category = gg.fishing.last_catch.category;
        rec.slot = gg.fishing.last_catch.slot;
        rec.reward_item_key = gg.fishing.last_catch.reward_item_key;
        const int status = e == net::FishingEvent::kCaught ? 1 : e == net::FishingEvent::kLost ? 2 : gg.fishing.finish_status;
        d.core->on_fighting_finish_reply(static_cast<std::uint8_t>(status), rec, d.ev);
      }
      break;
    case net::FishingEvent::kLevelUp:  // effects 8 and 9 on that avatar (X1)
      d.effects.level_up(object_id);
      break;
    default:
      break;  // kReady (other avatars), kSeated / kSeatRefused (kTakeChairReply covers them), ...
  }
  d.drain_events();
}

// LUI: the bait / cooking handlers' avatar side (MainGameLui::cook_event).
bool MainGameProc::cook_event(net::CookEvent e, std::int32_t object_id, std::int32_t value) {
  Impl& d = *d_;
  if (!d.ok || !d.lui) return false;
  const bool r = d.lui->cook_event(e, object_id, value);
  d.drain_events();
  return r;
}

void MainGameProc::bait_progress(int& done, int& total) const {
  done = total = 0;
  if (d_->lui) d_->lui->bait_progress(done, total);
}

// in state 7: (lamps, sun), (sky).
void MainGameProc::game_time_changed(int hour, int minute) {
  Impl& d = *d_;
  d.hour = hour;
  d.minute = minute;
  if (d.ok) d.world.set_clock(hour, minute);
}

// ---------------------------------------------------------------- Render

void MainGameProc::render(render::FfpDevice& device) {
  Impl& d = *d_;
  if (!d.ok || !d.avatar) return;
  // the zone is drawn only in the zone view (MainGame mode 4);
  // the shops switch it to 1 and leaving them back to 4, so
  // only the shop background (ShopBG.mpd, background page) shows.
  if (const auto* items = ui::items::GameInItemsUi::active(); items && items->shop_kind() != 0) return;
  // The avatar list between the objects and the water;
  // the PickedChair marker with it.
  const bool seated = d.avatar->seated();
  const int line_mode = d.core && seated ? d.core->line_mode() : 6;
  // X1: the shadow texture's casters (every avatar's models), the effect passes.
  d.effects.install(d.world, d.camera, [&d](render::FfpDevice& dev) {
    if (d.body) d.body->draw(dev);
    if (d.others) d.others->draw_bodies(dev);
  });
  if (d.others) {
    d.others->before_draw = [&d](render::FfpDevice& dev, const ob::Vec3& p) { return d.effects.begin_avatar(dev, p); };
    d.others->after_draw = [&d](render::FfpDevice& dev) { d.effects.end_avatar(dev); };
  }
  d.world.draw_avatars = [&d, seated](render::FfpDevice& dev) {
    const bool lit = d.effects.begin_avatar(dev, d.avatar->position());  // X1: lamp light
    if (d.body) d.body->draw(dev);
    if (lit) d.effects.end_avatar(dev);
    d.visuals.draw(dev, seated);  // cork, bait, line while seated (G4a)
    if (d.others) d.others->draw(dev);  // L6c: the other avatars
  };
  // after the water: the cast cursor and the CKWAVE ring (G4a),
  // then markers: the PickedChair marker only while standing and hovering a chair
  d.world.draw_avatars_late = [&d, seated, line_mode](render::FfpDevice& dev) {
    d.visuals.draw_late(dev, seated, line_mode);
    d.effects.draw_late(dev);  // X1: (fight sparks, FGTWAVE rings)
    if (d.others) d.others->draw_late(dev);  // L6c
    if (!seated && d.chair_hover && d.chair_marker && d.chair_marker->visible()) {
      dev.set_texture_stage_state(0, render::d3d9::tss::ALPHAOP, render::d3d9::top::SELECTARG1);
      dev.set_texture_stage_state(0, render::d3d9::tss::ALPHAARG1, render::d3d9::ta::TEXTURE);
      d.chair_marker->draw(dev);
    }
  };
  d.world.render(device, d.camera, d.avatar->position(), d.now_ms, d.dt);
  d.world.draw_avatars = nullptr;
  d.world.draw_avatars_late = nullptr;
  d.effects.uninstall(d.world);
  if (d.others) d.others->before_draw = nullptr, d.others->after_draw = nullptr;
  if (d.fight) d.fight->render(device);  // G4b: tension HUD, then the effect list
  d.effects.draw_overlay(device);  // X1: snow, rod trail (avatars')
  d.draw_name_tags(device);  // L6c (the avatar list's)
  d.cork_window.draw(device);            // FLCorkWindow, before the UI
}

// ---------------------------------------------------------------- probes

int MainGameProc::fsm_state() const { return d_->avatar ? d_->avatar->state() : 0; }
bool MainGameProc::seated() const { return d_->avatar && d_->avatar->seated(); }
bool MainGameProc::busy() const { return d_->avatar && d_->avatar->busy(); }
bool MainGameProc::cooking_area() const { return d_->avatar && d_->avatar->cooking_area(); }
bool MainGameProc::tension_on() const { return d_->core && seated() && d_->core->tension_running(); }
bool MainGameProc::fighting() const { return fsm_state() == fishing::kFight; }

bool MainGameProc::pose(float& x, float& z, float& yaw) const {
  if (!d_->ok || !d_->avatar) return false;
  const ob::Vec3 p = d_->avatar->position();
  const render::Matrix& m = d_->avatar->world();
  x = p.x;
  z = p.z;
  yaw = std::atan2(m.m[0][2], m.m[0][0]);  // 0 for the spawn matrix (identity)
  return true;
}

std::optional<std::pair<int, int>> MainGameProc::chair_screen_pos(int seat,
                                                                  const std::function<bool(int, int)>& covered) const {
  const Impl& d = *d_;
  if (!d.ok || seat < 0 || seat >= static_cast<int>(d.chair_objects.size())) return std::nullopt;
  const int obj = d.chair_objects[static_cast<std::size_t>(seat)];
  const auto& objs = d.world.objects().objects();
  if (obj < 0 || obj >= static_cast<int>(objs.size())) return std::nullopt;
  const ob::MapObject& o = objs[static_cast<std::size_t>(obj)];
  const render::Matrix vp = d.camera.view() * d.camera.projection();
  auto project = [&](const ob::Vec3& p) -> std::optional<std::pair<int, int>> {
    const float x = p.x * vp.m[0][0] + p.y * vp.m[1][0] + p.z * vp.m[2][0] + vp.m[3][0];
    const float y = p.x * vp.m[0][1] + p.y * vp.m[1][1] + p.z * vp.m[2][1] + vp.m[3][1];
    const float w = p.x * vp.m[0][3] + p.y * vp.m[1][3] + p.z * vp.m[2][3] + vp.m[3][3];
    if (w <= 0.0f) return std::nullopt;
    const int sx = static_cast<int>(std::lround((x / w + 1.0f) * 0.5f * kScreenW));
    const int sy = static_cast<int>(std::lround((1.0f - y / w) * 0.5f * kScreenH));
    if (sx < 0 || sy < 0 || sx >= kScreenW || sy >= kScreenH) return std::nullopt;
    return std::pair{sx, sy};
  };
  const auto centre = project(o.centre);
  if (!centre) return std::nullopt;
  // The click must pick THIS chair: takes the first chair of the list whose sphere the
  // ray passes. Search around the centre for such a pixel (the centre usually is one).
  const auto spheres = d.chair_spheres();
  for (int r = 0; r <= 120; r += 2) {
    for (int dy = -r; dy <= r; dy += 2) {
      for (int dx = -r; dx <= r; dx += 2) {
        if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
        const int x = centre->first + dx, y = centre->second + dy;
        if (x < 0 || y < 0 || x >= kScreenW || y >= kScreenH) continue;
        if (covered && covered(x, y)) continue;  // the UI would take the click
        if (ob::pick_first_sphere(spheres, ob::screen_ray(x, y, d.camera, kScreenW, kScreenH)) == obj) {
          return std::pair{x, y};
        }
      }
    }
  }
  return std::nullopt;
}

std::optional<std::pair<int, int>> MainGameProc::lui_screen_pos(int target,
                                                                const std::function<bool(int, int)>& covered) const {
  const Impl& d = *d_;
  if (!d.ok || !d.lui) return std::nullopt;
  ob::Vec3 c;
  if (!d.lui->target_centre(target, c)) return std::nullopt;
  const render::Matrix vp = d.camera.view() * d.camera.projection();
  const float px = c.x * vp.m[0][0] + c.y * vp.m[1][0] + c.z * vp.m[2][0] + vp.m[3][0];
  const float py = c.x * vp.m[0][1] + c.y * vp.m[1][1] + c.z * vp.m[2][1] + vp.m[3][1];
  const float pw = c.x * vp.m[0][3] + c.y * vp.m[1][3] + c.z * vp.m[2][3] + vp.m[3][3];
  if (pw <= 0.0f) return std::nullopt;
  const int cx = static_cast<int>(std::lround((px / pw + 1.0f) * 0.5f * kScreenW));
  const int cy = static_cast<int>(std::lround((1.0f - py / pw) * 0.5f * kScreenH));
  for (int r = 0; r <= 160; r += 2) {
    for (int dy = -r; dy <= r; dy += 2) {
      for (int dx = -r; dx <= r; dx += 2) {
        if (std::max(std::abs(dx), std::abs(dy)) != r) continue;
        const int x = cx + dx, y = cy + dy;
        if (x < 0 || y < 0 || x >= kScreenW || y >= kScreenH) continue;
        if (covered && covered(x, y)) continue;
        // a chair in front would take the click (tests the chairs first)
        const ob::Ray ray = ob::screen_ray(x, y, d.camera, kScreenW, kScreenH);
        if (ob::pick_first_sphere(d.chair_spheres(), ray) >= 0) continue;
        if (d.lui->target_hit(target, ray)) return std::pair{x, y};
      }
    }
  }
  return std::nullopt;
}

std::string MainGameProc::avatar_json() const {
  const Impl& d = *d_;
  nlohmann::json j;
  j["ready"] = d.ok;
  if (d.ok && d.avatar) {
    const ob::Vec3 p = d.avatar->position();
    const ob::Vec3 t = d.avatar->target();
    const ob::Vec3 c = d.avatar->click_point();
    j["map"] = d.map.map_index;
    j["fsm"] = d.avatar->state();
    j["sub"] = d.avatar->sub();
    j["seated"] = d.avatar->seated();
    j["seat"] = d.avatar->seat();
    j["running"] = d.avatar->running();
    j["pos"] = {p.x, p.y, p.z};
    j["target"] = {t.x, t.y, t.z};
    j["click"] = {c.x, c.y, c.z};
    j["dist_to_target"] = std::sqrt((t.x - p.x) * (t.x - p.x) + (t.z - p.z) * (t.z - p.z));
    j["dist_to_click"] = std::sqrt((c.x - p.x) * (c.x - p.x) + (c.z - p.z) * (c.z - p.z));
    j["moves"] = d.avatar->moves_sent();
    j["hovered_seat"] = d.hovered_seat;
    j["cursor"] = d.cursor;
    j["camera_mode"] = d.camera.mode();
    j["chairs"] = d.chair_objects.size();
    j["anim"] = d.body ? d.body->animation() : -1;
    {  // FIX7: the animated NPCs of the map (flag 0x4000; clip choice, advance)
      nlohmann::json npcs = nlohmann::json::array();
      for (const ob::MapObject& o : d.world.objects().objects()) {
        if (!o.anim_npc || !o.inst) continue;
        const auto* clip = o.inst->clip();
        const auto& b0 = o.inst->node_matrix(0).m[3];  // the first bone, model space
        npcs.push_back({{"index", o.index}, {"model", o.model}, {"visible", o.visible},
                        {"clip", clip ? clip->name : std::string()}, {"frame", clip ? o.inst->clip_time().frame : -1.0f},
                        {"starts", o.clip_starts}, {"played", o.frames_played}, {"bone0", {b0[0], b0[1], b0[2]}},
                        {"pos", {o.position.x, o.position.y, o.position.z}}});
      }
      j["npcs"] = npcs;
    }
    if (d.lui) j["lui"] = d.lui->json();
    if (d.fight) j["fight"] = d.fight->json();  // G4b
    if (d.others) j["others"] = d.others->json();  // L6c
    j["fx"] = d.effects.json();                           // X1
    if (d.name_tags) {
      nlohmann::json tags = nlohmann::json::array();
      for (const auto& tg : d.name_tags->drawn()) tags.push_back({{"name", text::cp949_to_utf8(tg.name_cp949)}, {"rect", {tg.left, tg.top, tg.right, tg.bottom}}});
      j["tags"] = tags;
    }
    // G4a: the fishing visuals and the cork's strike window.
    if (d.core) {
      const fishing::CorkBiteState& cb = d.core->cork();
      const render::ModelInstance* cork = d.visuals.cork();
      const float cf = cork && cork->clip_index() >= 0 ? cork->clip_time().frame : -1.0f;
      const auto* clip = cork ? cork->clip() : nullptr;
      j["line_mode"] = d.core->line_mode();
      j["cork_landed"] = d.core->cork_landed();
      j["aim"] = d.core->aim_angle();
      j["cast_point"] = {d.core->cast_x(), d.core->cast_z()};
      j["cork_row"] = d.visuals.cork_row();
      j["cork_clip"] = clip ? clip->name : std::string();
      j["cork_frame"] = cf;
      j["cork_visible"] = cork && cork->visible();
      // The bite clip's window (bite cue): open while min < frame < max.
      j["cork_window"] = cb.a != 0 && cf >= 0.0f && cb.win_min < cf && cf < cb.win_max;
      j["cursor_visible"] = d.visuals.cursor() && d.visuals.cursor()->visible();
      const ob::Vec3 cp = d.visuals.cursor_point();
      j["cursor_point"] = {cp.x, cp.y, cp.z};
      j["line_visible"] = d.visuals.line_visible();
      const ob::LinePoints& lp = d.visuals.line();
      j["line"] = {{lp.p0.x, lp.p0.y, lp.p0.z}, {lp.p1.x, lp.p1.y, lp.p1.z}, {lp.p2.x, lp.p2.y, lp.p2.z}};
      j["wave"] = {{"active", d.visuals.wave().active}, {"done", d.visuals.wave().done}, {"frame", d.visuals.wave().frame}};
      const render::Matrix& w = d.avatar->world();
      j["facing"] = {-w.m[2][0], -w.m[2][2]};
      // G4b: the hooked fish (FLFish) and the cork mini window's 3D view.
      const ob::Vec3 fp = d.visuals.fish_position();
      j["fish_pos"] = {fp.x, fp.y, fp.z};
      if (const ob::FishSwim* sw = d.visuals.swim()) {  // G4c: FLFish's hooked state
        const render::Matrix& sf = sw->frame();
        j["swim"] = {{"active", sw->active()},       {"level", sw->level()},
                     {"last_level", sw->last_level()}, {"period", sw->period()},
                     {"t", sw->t()},                 {"transition", sw->transition()},
                     {"amp", {sw->amp_x(), sw->amp_z()}}, {"freq", {sw->freq_x(), sw->freq_z()}},
                     {"burst", sw->burst()},         {"bursts", sw->bursts()},  {"rolls", sw->rolls()},
                     {"rings", sw->rings().size()},  {"rings_started", sw->rings_started()},
                     {"particles", d.visuals.fight_particles() ? d.visuals.fight_particles()->count() : 0},
                     {"frame_pos", {sf.m[3][0], sf.m[3][1], sf.m[3][2]}},
                     {"offset", std::hypot(fp.x - sf.m[3][0], fp.z - sf.m[3][2])},
                     {"line_at_fish", lp.p1.x == fp.x && lp.p1.y == fp.y && lp.p1.z == fp.z && lp.p2.x == fp.x &&
                                          lp.p2.z == fp.z}};
      }
      {  // FIX3: FLFish's model in the hand (S8) and the shown rod
        const ob::FishModel& fm = d.visuals.fish_model();
        const render::Matrix& fw = fm.world();
        const render::Matrix& bm = d.body ? d.body->bag_matrix() : render::Matrix{};
        const render::ModelInstance* mi = fm.model();
        j["fish_model"] = {{"loaded", fm.loaded()},
                           {"state", d.visuals.fish_state_now()},
                           {"group", d.visuals.lift_group()},
                           {"scale", fm.hold().scale},
                           {"lift", fm.hold().lift},
                           {"dummy_node", fm.dummy_node()},
                           {"updates", fm.updates()},
                           {"draws", fm.draws()},
                           {"clip", mi && mi->clip() ? mi->clip()->name : std::string()},
                           {"pos", {fw.m[3][0], fw.m[3][1], fw.m[3][2]}},
                           {"hand_dist", std::hypot(fw.m[3][0] - bm.m[3][0], fw.m[3][1] - bm.m[3][1], fw.m[3][2] - bm.m[3][2])}};
        const render::ModelInstance* rod = d.body ? d.body->rod() : nullptr;
        j["rod_visible"] = rod && rod->visible();
      }
      const ob::CorkWindow& cw = d.cork_window;
      j["cork_view"] = {{"visible", cw.visible()},
                        {"drawn", cw.visible() && cw.has_cork()},
                        {"sprite", cw.sprite_ok()},
                        {"colour", cw.colour()},
                        {"viewport", {cw.viewport().x, cw.viewport().y, cw.viewport().width, cw.viewport().height}},
                        {"eye", {cw.camera().eye.x, cw.camera().eye.y, cw.camera().eye.z}},
                        {"target", {cw.camera().target.x, cw.camera().target.y, cw.camera().target.z}}};
    }
  }
  return j.dump();
}

// L9: the options page's OK sets, which the original reads live.
void MainGameProc::set_reel_scheme(int scheme) {
  if (d_ && d_->core) d_->core->set_control_scheme(scheme);
}

// G4b debug path for scenarios before G4a lands (see the header).
bool MainGameProc::debug_fishing(const std::vector<std::string>& w, std::string& error) {
  Impl& d = *d_;
  if (!d.ok || !d.avatar || !d.core) {
    error = "no zone";
    return false;
  }
  if (w.size() == 1 && w[0] == "cast") {
    const ob::Vec3 p = d.avatar->position();
    const ob::Vec3 f = d.avatar->forward();
    d.debug_cast = ob::Vec3{p.x + f.x * 5.0f, 0.0f, p.z + f.z * 5.0f};  // kept over the cursor's point
    d.core->set_cast_point(d.debug_cast->x, d.debug_cast->z);
    d.l_up = true;  // MainGame mouse message 4 -> (casts when the ready clip 7 runs)
    return true;
  }
  if (w.size() == 1 && w[0] == "hook") {
    d.auto_hook = true;
    return true;
  }
  if (w.size() == 2 && w[0] == "scheme" && (w[1] == "0" || w[1] == "1" || w[1] == "2")) {
    d.core->set_control_scheme(w[1][0] - '0');
    return true;
  }
  error = "usage: front fish core cast | hook | scheme <0|1|2>";
  return false;
}

// ---------------------------------------------------------------- L6c: other avatars, name tags

void MainGameProc::Impl::create_others() {
  fl_main::OtherAvatarsView::Env e;
  e.device = env.device;
  e.models = env.models;
  e.textures = textures.get();
  e.vfs = env.vfs;
  e.map = &map;
  e.others = &env.session->others();
  e.ui = env.ui;
  e.seed = env.seed;
  e.chair = [this](int seat) -> std::optional<render::Matrix> {
    if (seat < 0 || seat >= static_cast<int>(chair_objects.size())) return std::nullopt;
    return chair_target(seat).world;
  };
  others = std::make_unique<fl_main::OtherAvatarsView>(std::move(e));
  others->begin();
  if (env.device) {
    name_tags = std::make_unique<fl_main::NameTags>();
    std::string err;
    if (!name_tags->create(*env.device, *env.vfs, err)) {
      log::line("Name tag init FAILED! " + err);
      name_tags.reset();
    }
  }
}

// per avatar (the local one first).
// Drawn after the world (the original draws them inside the avatar pass, A-L6C-08).
void MainGameProc::Impl::draw_name_tags(render::FfpDevice& dev) {
  if (!name_tags || !avatar) return;
  std::vector<fl_main::NameTagEntry> tags;
  const net::GameGlobals& gg = g();
  fl_main::NameTagEntry me;
  me.name_cp949 = gg.player.info.name;
  me.level = gg.player.info.level;
  me.grade = gg.player.info.grade;
  if (!avatar->seated()) {
    const int kind = gg.zone_char_slot >= 1 ? gg.zone_char_slot - 1 : static_cast<int>(gg.selected_char);
    const auto [fx, fy] = fl_main::NameTags::local_fixed(kind, camera.zoom0_step());
    me.fixed = true;
    me.fixed_x = fx;
    me.fixed_y = fy;
  } else {
    me.anchor = fl_main::NameTags::anchor(body.get(), avatar->position());
  }
  tags.push_back(std::move(me));
  if (others) others->tags(tags);
  name_tags->draw(dev, camera, tags);
}

// ---------------------------------------------------------------- X1: effects

// the effect anchor of an avatar (the local one or an FLOtherAvatar).
std::optional<ob::Vec3> MainGameProc::Impl::effect_anchor(std::int32_t object_id) const {
  if (!avatar) return std::nullopt;
  if (object_id == -1 || object_id == g().my_object_id) return sfx::avatar_effect_anchor(body.get(), avatar->world());
  if (others) return others->effect_anchor(object_id);
  return std::nullopt;
}

// The effect parts of MainGame update cookers, snow, the effect list
// FLFish (seated), the rod trail, and the tournament effects that
// TMTRankNotify queued.
void MainGameProc::Impl::update_fx(float frame_dt, const fishing::FrameInput& in) {
  {  // wall clock per frame (the `fx fps` measurement; not part of the original)
    const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    frame_wall.push_back(now);
    if (frame_wall.size() > 2000) frame_wall.erase(frame_wall.begin(), frame_wall.begin() + 1000);
  }
  sfx::WorldEffects::Frame f;
  f.dt = frame_dt;
  f.clock = game_hour();
  f.lamps_on = world.lamps_on();
  f.avatar = avatar_pos();
  f.seated = avatar && avatar->seated();
  f.line_mode = core && f.seated ? core->line_mode() : 6;
  // FLFish (G4b: FishingVisuals::fish_position, the cork's while modes 0..2).
  f.fish = visuals.fish_position();
  if (avatar) f.fish_hooked = avatar->state() == fishing::kHookSet || avatar->state() == fishing::kFight;
  if (core && core->fish().fish_id >= 0) {
    f.fish_id = core->fish().fish_id;
    f.fish_group = core->fish().size_group;
    f.fish_rank = core->fish().size_rank;
  }
  if (body && body->rod_fl()) {
    effects.set_rod_model(body->rod_fl()->resource().name());
    f.rod_fl = body->rod_fl();
  }
  f.wall_time = in.wall_time;
  f.anchor = [this](std::int32_t id) { return effect_anchor(id); };
  // the rank effects TMTRankNotify queued since the last frame.
  const net::TmtClient& t = g().tmt;
  if (t.effects_total > tmt_effects_seen) {
    const std::uint64_t n = std::min<std::uint64_t>(t.effects_total - tmt_effects_seen, t.effects.size());
    for (std::size_t i = t.effects.size() - static_cast<std::size_t>(n); i < t.effects.size(); ++i) {
      effects.play_effect(t.effects[i].kind, t.effects[i].object_id);
    }
    tmt_effects_seen = t.effects_total;
  }
  effects.update(f);
}

void MainGameProc::play_effect(int row, std::int32_t object_id) {
  if (!d_->ok) return;
  d_->effects.play_effect(row, object_id);  // world rows; the screen rows are G4b's (0x5C70 list)
}

void MainGameProc::weather_changed(int type, int value) {
  if (!d_->ok) return;
  d_->effects.weather(type, value);  // (types 4..6)
}

// `front fx ...`: the effects' debug commands (docs/effects.md), plus the scenario helpers
// `time <h> <m>` (the clock as GameTimeNotify sets it), `goto <x> <z>` (place the standing avatar)
// and `cooker` (stand 2 units from the map's first cooker). "me" stands for the local object id.
bool MainGameProc::fx_command(std::string_view args, std::string& error) {
  Impl& d = *d_;
  if (!d.ok || !d.avatar) {
    error = "fx: not in the zone";
    return false;
  }
  std::vector<std::string> w;
  {
    std::string cur;
    for (char c : args) {
      if (c == ' ' || c == '	') {
        if (!cur.empty()) w.push_back(cur), cur.clear();
      } else {
        cur += c;
      }
    }
    if (!cur.empty()) w.push_back(cur);
  }
  std::string joined;
  for (std::string& s : w) {
    if (s == "me") s = std::to_string(d.g().my_object_id);
    joined += (joined.empty() ? "" : " ") + s;
  }
  auto num = [](const std::string& s, float& v) {
    try {
      std::size_t n = 0;
      v = std::stof(s, &n);
      return n == s.size();
    } catch (...) {
      return false;
    }
  };
  // The handlers' entry points, as the network handlers call them: LevelUpNotify
  // (ClientApp::fishing_event kLevelUp), ItemUseReply / cooking (ClientApp::avatar_motion),
  // WeatherNotify (ClientApp::weather_changed), TMTRankNotify (tmt.effects).
  {
    float a1 = 0, a2 = 0;
    if (w.size() >= 2 && w[0] == "levelup" && num(w[1], a1)) {
      fishing_event(net::FishingEvent::kLevelUp, static_cast<std::int32_t>(a1), d.g().player.info.level);
      return true;
    }
    if (w.size() >= 3 && w[0] == "motion" && num(w[1], a1) && num(w[2], a2)) {
      play_effect(static_cast<int>(a1), static_cast<std::int32_t>(a2));
      return true;
    }
    if (w.size() >= 3 && w[0] == "weather" && num(w[1], a1) && num(w[2], a2)) {
      weather_changed(static_cast<int>(a1), static_cast<int>(a2));
      return true;
    }
    if (w.size() >= 3 && w[0] == "tmt" && num(w[1], a1) && num(w[2], a2)) {
      net::TmtClient& t = d.env.session->globals().tmt;
      t.effects.push_back({static_cast<int>(a1), static_cast<std::int32_t>(a2)});
      ++t.effects_total;
      return true;
    }
  }
  if (!w.empty() && w[0] == "fps") {  // the wall-clock frame rate of the last N frames (default 300)
    float n = 300;
    if (w.size() >= 2) num(w[1], n);
    const std::size_t k = std::min<std::size_t>(static_cast<std::size_t>(n), d.frame_wall.size() - 1);
    if (d.frame_wall.size() < 2 || k == 0) {
      error = "fx fps: not enough frames yet";
      return false;
    }
    const std::size_t e = d.frame_wall.size() - 1, b = e - k;
    double worst = 0;
    for (std::size_t i = b + 1; i <= e; ++i) worst = std::max(worst, d.frame_wall[i] - d.frame_wall[i - 1]);
    const double avg = static_cast<double>(k) / (d.frame_wall[e] - d.frame_wall[b]);
    log::linef("fx fps: map {} ({}), {} frames: {:.1f} fps average, slowest frame {:.2f} ms ({:.1f} fps), effects {}",
               d.map.map_index, d.map.file_name, k, avg, worst * 1000.0, 1.0 / worst, d.effects.json().dump());
    return true;
  }
  if (!w.empty() && w[0] == "time" && w.size() >= 3) {
    float h = 0, m = 0;
    if (!num(w[1], h) || !num(w[2], m)) {
      error = "fx time <hour> <minute>";
      return false;
    }
    game_time_changed(static_cast<int>(h), static_cast<int>(m));
    return true;
  }
  if (!w.empty() && w[0] == "goto" && w.size() >= 3) {
    float x = 0, z = 0;
    if (!num(w[1], x) || !num(w[2], z) || d.avatar->seated()) {
      error = "fx goto <x> <z> (standing only)";
      return false;
    }
    float y = assets::terrain_height(d.map.flm.terrain, x, z);
    if (y == assets::kNoHeight) y = 0;
    d.avatar->spawn({x, y, z});
    return true;
  }
  if (!w.empty() && w[0] == "cooker") {
    const auto& cookers = d.world.objects().cookers();
    if (cookers.empty() || d.avatar->seated()) {
      error = "fx cooker: no cooker on this map (or seated)";
      return false;
    }
    const ob::MapObject& c = d.world.objects().objects()[static_cast<std::size_t>(cookers.front())];
    const float x = c.position.x, z = c.position.z + 2.0f;
    float y = assets::terrain_height(d.map.flm.terrain, x, z);
    if (y == assets::kNoHeight) y = 0;
    d.avatar->spawn({x, y, z});
    log::linef("fx cooker: object {} at ({:.2f}, {:.2f}, {:.2f})", c.index, c.position.x, c.position.y, c.position.z);
    return true;
  }
  return d.effects.act(joined, error);
}

}  // namespace fc
