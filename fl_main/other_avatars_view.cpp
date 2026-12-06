#include "fl_main/other_avatars_view.h"

#include "fl_sfx/world_effects.h"

#include <algorithm>
#include <format>

#include "engine/core/log.h"
#include "engine/core/text.h"
#include "engine/render/ffp_device.h"
#include "fl_2dui/ui_root.h"
#include "fl_2dui/widgets/control.h"
#include "fl_main/load_map.h"
#include "fl_network/generated/messages.h"
#include "fl_network/handlers/presence_handlers.h"
#include "fl_objects/avatar_model_mng.h"
#include "fl_objects/base_avatar.h"
#include "fl_objects/other_avatar.h"
#include "fl_objects/fish_swim.h"
#include "fl_objects/fish_model.h"
#include "fl_objects/fishing_visuals.h"

namespace fc::fl_main {
namespace {

namespace ob = fc::objects;
namespace msg = fc::net::msg;

constexpr std::uint32_t kFishRelayPanel = 0x2082131;  // FlCFishRelayPannel (GameInUI.mpd)

// The FLOtherAvatar's model (FLBaseAvatar); cork,
// bait, line and the CKWAVE ring are G4a's FishingVisuals (one per avatar, like).
class Body final : public ob::OtherAvatarBody {
 public:
  ob::BaseAvatar* body = nullptr;
  ob::FishingVisuals* vis = nullptr;
  int anim = -1;
  bool bag = true, cork = false, bait = false, line_on = false;
  void set_animation(int id, bool loop) override {
    anim = id;
    if (body) body->set_animation(id, loop);
  }
  bool playing() const override { return body && body->body() && body->body()->playing(); }
  float frame() const override { return body && body->body() ? body->body()->clip_time().frame : 0.0f; }
  void set_fishing_mode(bool on) override {
    if (body) body->set_fishing_mode(on);
    apply();
  }
  void set_parts(bool b, bool c, bool t, bool l) override {
    bag = b, cork = c, bait = t, line_on = l;
    apply();
  }
  void hide_cork_and_line() override {
    cork = false;
    line_on = false;
    apply();
  }
  void cork_wave(const ob::Vec3& c) override {
    if (vis) vis->wave_begin(ob::kWaveSize, c.x, c.z);
  }
  void cork_wave_end() override {
    if (vis) vis->wave_end();
  }
  void apply() {
    const int bits = (bag ? 1 : 0) | (cork ? 2 : 0) | (bait ? 4 : 0) | (line_on ? 8 : 0);
    if (vis) vis->set_visibility(bits, body);
    else if (body && body->bag()) body->bag()->set_visible(bag);
  }
};

}  // namespace

struct OtherAvatarsView::Obj {
  std::int32_t id = 0;
  std::string name;
  int level = 0, grade = 0, kind = 0;
  std::unique_ptr<ob::BaseAvatar> model;
  std::unique_ptr<ob::FishingVisuals> vis;
  Body body;
  std::unique_ptr<ob::OtherAvatar> fsm;
  bool lifted = false;  // FIX3: state 8's fish in the hand
};

OtherAvatarsView::OtherAvatarsView(Env env) : env_(std::move(env)) {}

OtherAvatarsView::~OtherAvatarsView() { end(); }

void OtherAvatarsView::begin() {
  if (!env_.others) return;
  hooked_ = true;
  env_.others->on_event = [this](const net::OtherAvatar& a, std::uint16_t op, const net::Vec3& p, int v) {
    on_event(a, op, p.x, p.y, p.z, v);
  };
  // the handlers' chair lookup (position + the seated yaw) from the MainGame chairs.
  env_.others->chair_lookup = [this](int seat) -> std::optional<net::ChairPose> {
    if (!env_.chair) return std::nullopt;
    const auto m = env_.chair(seat);
    if (!m) return std::nullopt;
    net::ChairPose c;
    c.pos = net::Vec3{m->m[3][0], m->m[3][1], m->m[3][2]};
    return c;
  };
  for (const net::OtherAvatar& a : env_.others->list) adopt(a);
  fish_up_shown_ = static_cast<int>(env_.others->notices.size());
}

void OtherAvatarsView::end() {
  if (hooked_ && env_.others) {
    env_.others->on_event = nullptr;
    env_.others->chair_lookup = nullptr;
  }
  hooked_ = false;
  objs_.clear();
}

// (the object part): new FLOtherAvatar, model of the kind, equipment, position.
OtherAvatarsView::Obj* OtherAvatarsView::create(const net::OtherAvatar& a) {
  auto o = std::make_unique<Obj>();
  o->id = a.object_id;
  o->name = a.name;
  o->level = a.level;
  o->grade = a.grade;
  o->kind = a.kind;
  if (env_.device && env_.models) {
    std::string err;
    o->model = std::make_unique<ob::BaseAvatar>();
    // the kind's model (C01..C04; 5 / 6 have none, A-L6C-02).
    if (!o->model->init(*env_.models, std::clamp(a.kind, 0, 3), err)) {
      log::linef("Other avatar {} model FAILED! {}", a.object_id, err);
      o->model.reset();
    } else {
      o->model->set_idle_fallback(false);  // FLBaseAvatar
      o->vis = std::make_unique<ob::FishingVisuals>();
      ob::FishingVisuals::Init vi;
      vi.device = env_.device->d3d();
      vi.textures = env_.textures;
      vi.vfs = env_.vfs;
      vi.models = env_.models;
      if (!o->vis->create(vi, err)) {
        log::line("Other avatar fishing visuals FAILED! " + err);
        o->vis.reset();
      }
      // per AddPC item, then for no hair.
      for (int slot = 1; slot < 0xE; ++slot) {
        const std::int32_t key = a.equipment[static_cast<std::size_t>(slot)];
        if (key == 0) {
          if (slot == 1 && !o->model->wear(1, -1, err)) log::line("Other avatar default hair failed: " + err);
          continue;
        }
        const int idx = env_.models->find_item(static_cast<std::uint32_t>(key));
        if (idx < 0) continue;
        const int cat = env_.models->tables().items.records[static_cast<std::size_t>(idx)].category();
        if (cat >= 1 && cat <= 8) {
          if (!o->model->wear(cat, idx, err)) log::line("Other avatar wear FAILED! " + err);
        } else if (cat == 10 && o->vis) {
          o->vis->wear_bait(idx, false);
        } else if (cat == 11 && o->vis) {
          o->vis->wear_float(idx, false);
        }
      }
      o->body.body = o->model.get();
      o->body.vis = o->vis.get();
    }
  }
  ob::OtherAvatar::Config cfg;
  if (env_.map) {
    const LoadedMap* map = env_.map;
    cfg.ground = [map](float x, float y, float z) {
      const WalkSample s = walk_sample(*map, x, y, z);
      ob::GroundInfo gi;
      gi.on_height_mesh = s.on_height_mesh;
      gi.tile = s.tile;
      gi.y = s.y;
      gi.blocked = s.blocked;
      gi.cooking_area = s.cooking_area;
      return gi;
    };
  }
  cfg.body = &o->body;
  cfg.kind = std::clamp(a.kind, 0, 3);
  cfg.seed = env_.seed ^ static_cast<std::uint32_t>(a.object_id);
  o->fsm = std::make_unique<ob::OtherAvatar>(cfg);
  o->fsm->place(ob::Vec3{a.pos.x, a.pos.y, a.pos.z});
  // Line modes 3/4 end at the fish: FLFish follows the cork, then rises to -0.4
  // FLBaseAvatar code, so FishingVisuals does it for every avatar; G4b join, A-L6C-03.
  Obj* raw = o.get();
  objs_[a.object_id] = std::move(o);
  return raw;
}

// A record that existed before the MainGame view: rebuild the state the handlers reached.
void OtherAvatarsView::adopt(const net::OtherAvatar& a) {
  Obj* o = create(a);
  ob::OtherAvatar& f = *o->fsm;
  const auto chair = env_.chair ? env_.chair(a.seat) : std::nullopt;
  const ob::Vec3 cork{a.cork.x, a.cork.y, a.cork.z};
  switch (a.fsm) {
    case net::OtherFsm::kWalk:
      f.move_to(ob::Vec3{a.target.x, a.target.y, a.target.z}, a.run ? 2 : 1);
      break;
    case net::OtherFsm::kStand:
      break;
    default:
      if (chair) f.sit_on_chair(*chair);
      f.set_cork(cork);
      if (o->vis) o->vis->seed_fish_position(cork);  // no cork line ran yet for an adopted fight
      if (a.fsm == net::OtherFsm::kSeated) {
        f.set_step(6);
        f.ready();
      } else if (a.fsm == net::OtherFsm::kCast) {
        f.cast();
      } else if (a.fsm == net::OtherFsm::kBite) {
        f.bite();
      } else if (a.fsm == net::OtherFsm::kHookSet) {
        f.hook();
      } else if (a.fsm == net::OtherFsm::kFight) {
        f.fight();
      } else {
        f.caught_state();
      }
      break;
  }
}

void OtherAvatarsView::on_event(const net::OtherAvatar& a, std::uint16_t op, float px, float py, float pz, int v) {
  const ob::Vec3 p{px, py, pz};
  if (op == msg::FishUpNotify::kOpcode) {
    fish_up(v);
    return;
  }
  if (op == msg::AddPCNotify::kOpcode) {
    if (!objs_.count(a.object_id)) create(a);
    return;
  }
  auto it = objs_.find(a.object_id);
  if (it == objs_.end()) return;
  Obj& o = *it->second;
  ob::OtherAvatar& f = *o.fsm;
  auto chair = [&](int seat) { return env_.chair ? env_.chair(seat) : std::nullopt; };
  switch (op) {
    case msg::DeleteObjectNotify::kOpcode:
      objs_.erase(it);
      return;
    case msg::MoveNotify::kOpcode:
      f.move_to(p, v);
      break;
    case msg::MoveCompleteNotify::kOpcode:
      f.move_complete(p, v);
      break;
    case msg::TakeChairNotify::kOpcode:
      if (auto c = chair(v)) f.take_chair(*c);
      break;
    case msg::ThrowCorkNotify::kOpcode:
      f.set_cork(p);
      break;
    case msg::FishingReadyNotify::kOpcode:
      f.ready();
      break;
    case msg::BiteFishNotify::kOpcode:
      if (static_cast<int>(a.fish_id) != ob::OtherAvatar::kBossFish) f.bite();
      f.set_fish(static_cast<int>(a.fish_id), a.fish_size);
      break;
    case msg::StrikeFishTrade::kOpcode:
      f.strike(v);
      break;
    case msg::FightingStartTrade::kOpcode:
      f.hook();
      break;
    case msg::FightingMotionTrade::kOpcode:
      f.motion(v, a.animation_flag);
      break;
    case msg::FightingFinishNotify::kOpcode:
      f.finish(v != 0);
      break;
    case msg::RiseChairNotify::kOpcode:
      if (auto c = chair(v)) f.rise(*c);
      break;
    case msg::PCStateNotify::kOpcode: {
      const auto c = chair(a.seat);
      if (v >= 2) f.set_cork(p);
      if (c) f.sit_on_chair(*c);
      switch (v) {
        case 1: f.set_step(6); f.ready(); break;
        case 2: f.set_step(1); f.cast(); break;
        case 3: f.set_step(2); f.bite(); break;
        case 4: f.set_step(3); f.hook(); break;
        case 5: f.fight(); break;
        case 6: f.set_step(5); f.caught_state(); break;
        default: break;
      }
      if (v >= 3) f.set_fish(static_cast<int>(a.fish_id), a.fish_size);
      break;
    }
    default:
      break;
  }
}

// the notice text into FlCFishRelayPannel's edit box, then the panel is
// shown by the handler's.
void OtherAvatarsView::fish_up(int notice) {
  if (!env_.others || notice < 0 || notice >= static_cast<int>(env_.others->notices.size())) return;
  fish_up_shown_ = notice + 1;
  if (!env_.ui) return;
  ui::Control* panel = env_.ui->find_control("FlCFishRelayPannel");
  if (!panel) return;
  if (auto* edit = dynamic_cast<ui::EditBox*>(panel->find_by_id(1))) {
    edit->set_text_cp949(env_.others->notices[static_cast<std::size_t>(notice)]);
  }
}

void OtherAvatarsView::update(float dt, float game_hour) {
  for (auto& [id, o] : objs_) {
    ob::OtherAvatar& f = *o->fsm;
    f.update(dt);
    // FIX3: state 8's begin lifts the fish (FLFish state 2, the shown rod);
    // its exit releases it (fish 0x5E: clip "005" first) and shows the rod again.
    const bool caught = f.state() == ob::OtherAvatar::kCaught;
    if (caught != o->lifted && o->vis && o->model) {
      o->lifted = caught;
      if (caught) {
        ob::FishingVisuals::FishLift l;
        l.group = f.size_class();
        l.fish_id = f.fish();
        l.size = f.fish_size();
        l.avatar_world = f.world();
        l.seated_world = f.saved();
        l.other_avatar = true;
        o->vis->fish_lift(l);
        ++lifts_;
      } else if (f.fish() == ob::OtherAvatar::kBossFish) {
        o->vis->fish_lift_play_once();
      } else {
        o->vis->fish_state(0, ob::SwimFish{}, 0);
      }
      if (render::ModelInstance* rod = o->model->rod()) rod->set_visible(!caught);
    }
    if (o->model) {
      o->model->set_world(f.world());
      // the bag / rod matrices use the cast world while the cork has landed.
      o->model->set_cast_world(f.cork_landed() ? &f.cast_world() : nullptr);
      o->model->animate_seconds(dt);  // (frames = dt * 30)
      if (o->vis) o->vis->update(dt, *o->model, f.line_mode(), game_hour, false);  // (no chemilight)
    }
    if (env_.others) {
      if (net::OtherAvatar* r = env_.others->find(id)) {
        const ob::Vec3 p = f.position();
        r->pos = net::Vec3{p.x, p.y, p.z};
      }
    }
  }
}

// avatar list: body, attachments, then
// while seated the cork, the bait and the line.
void OtherAvatarsView::draw(render::FfpDevice& dev) const {
  for (const auto& [id, o] : objs_) {
    if (!o->model) continue;
    const bool lit = before_draw && before_draw(dev, o->fsm->position());  // X1: lamp light
    o->model->draw(dev);
    if (lit && after_draw) after_draw(dev);
    if (o->vis) o->vis->draw(dev, o->fsm->seated());
  }
}

// X1: (the avatar models into the shadow texture).
void OtherAvatarsView::draw_bodies(render::FfpDevice& dev) const {
  for (const auto& [id, o] : objs_) {
    if (o->model) o->model->draw(dev);
  }
}

// X1: case 0 for avatar `object_id`.
std::optional<objects::Vec3> OtherAvatarsView::effect_anchor(std::int32_t object_id) const {
  const auto it = objs_.find(object_id);
  if (it == objs_.end() || !it->second->fsm) return std::nullopt;
  const Obj& o = *it->second;
  return sfx::avatar_effect_anchor(o.model.get(), o.fsm->world());
}

// (for an FLOtherAvatar): the CKWAVE ring after the water.
void OtherAvatarsView::draw_late(render::FfpDevice& dev) const {
  for (const auto& [id, o] : objs_) {
    if (o->vis) o->vis->draw_late(dev, o->fsm->seated(), o->fsm->line_mode());
  }
}

void OtherAvatarsView::tags(std::vector<NameTagEntry>& out) const {
  for (const auto& [id, o] : objs_) {
    NameTagEntry t;
    t.name_cp949 = o->name;
    t.level = o->level;
    t.grade = o->grade;
    t.anchor = NameTags::anchor(o->model.get(), o->fsm->position());
    out.push_back(std::move(t));
  }
}

namespace {
nlohmann::json line_pts(const objects::FishingVisuals* v) {
  nlohmann::json j = nlohmann::json::array();
  if (!v) return j;
  for (const auto& p : {v->line().p0, v->line().p1, v->line().p2}) j.push_back({p.x, p.y, p.z});
  return j;
}
}  // namespace

nlohmann::json OtherAvatarsView::json() const {
  nlohmann::json arr = nlohmann::json::array();
  int seated = 0, fishing = 0, fighting = 0, lines = 0, holding = 0;
  for (const auto& [id, o] : objs_) {
    const ob::OtherAvatar& f = *o->fsm;
    const ob::Vec3 p = f.position();
    const bool line = o->vis && o->vis->line_visible() && f.seated();
    seated += f.seated() ? 1 : 0;
    fishing += f.state() >= ob::OtherAvatar::kCast ? 1 : 0;
    fighting += (f.state() == ob::OtherAvatar::kHook || f.state() == ob::OtherAvatar::kFight) ? 1 : 0;
    lines += line ? 1 : 0;
    const bool fish_in_hand = o->vis && o->vis->fish_model().loaded();
    holding += fish_in_hand ? 1 : 0;
    arr.push_back({{"id", id},
                   {"name", text::cp949_to_utf8(o->name)},
                   {"fsm", f.state()},
                   {"sub", f.sub()},
                   {"anim", f.animation()},
                   {"seated", f.seated()},
                   {"line_mode", f.line_mode()},
                   {"line", line},
                   {"model", o->model != nullptr},
                   {"pos", {p.x, p.y, p.z}},
                   {"fwd", {f.forward().x, f.forward().z}},
                   {"cork", {f.cork().x, f.cork().z}},
                   {"line_pts", line_pts(o->vis.get())},
                   {"wave", o->vis && o->vis->wave().visible()},
                   {"fish_in_hand", fish_in_hand},
                   {"size_class", f.size_class()}});
  }
  return {{"list", arr}, {"count", objs_.size()}, {"seated", seated}, {"fishing", fishing},
          {"fighting", fighting}, {"lines", lines}, {"fish_up", fish_up_shown_}, {"holding", holding},
          {"lifts", lifts_}};
}

}  // namespace fc::fl_main
