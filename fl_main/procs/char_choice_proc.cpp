// CharChoiceProc (state 4): the preview avatars of character select / create. See the header.
#include "fl_main/procs/char_choice_proc.h"

#include <cmath>
#include <format>

#include "engine/core/log.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "engine/render/model.h"
#include "fl_main/front_end.h"
#include "fl_network/handlers/game_globals.h"
#include "fl_objects/avatar_model_mng.h"
#include "fl_objects/base_avatar.h"

namespace fc {

namespace {
constexpr const char* kProcCpp = "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_MAIN\\Procedure\\FLCharChoiceProc.cpp";

render::Matrix rotation_y(float a) {
  render::Matrix m;
  const float c = std::cos(a), s = std::sin(a);
  m.m[0][0] = c;
  m.m[0][2] = -s;
  m.m[2][0] = s;
  m.m[2][2] = c;
  return m;
}
}  // namespace

CharChoiceProc::CharChoiceProc(FrontEnd* front, objects::AvatarModelMng* models, const net::GameGlobals* globals)
    : front_(front), models_(models), g_(globals) {
  pos_.fill(kSelectPos);
}

CharChoiceProc::CharChoiceProc() { pos_.fill(kSelectPos); }

CharChoiceProc::~CharChoiceProc() = default;

const objects::BaseAvatar* CharChoiceProc::avatar(int i) const {
  return i >= 0 && i < 6 ? avatars_[static_cast<std::size_t>(i)].get() : nullptr;
}

// (called by the background render in state 4): eye (0, 0.8, -6),
// direction (0, 0, 1).
render::Matrix CharChoiceProc::view_matrix() {
  const float eye[3] = {0.0f, 0.8f, -6.0f};
  const float at[3] = {0.0f, 0.8f, -5.0f};
  const float up[3] = {0.0f, 1.0f, 0.0f};
  return render::look_at_lh(eye, at, up);
}

// the aspect comes from the back buffer.
render::Matrix CharChoiceProc::projection_matrix(float aspect) {
  return render::perspective_fov_lh(0.7853982f, aspect, 0.1f, 150.0f);
}

// CharChoiceProc::Init.
bool CharChoiceProc::init() {
  // the avatar model manager (FrontScreens initialised it once, it logs failures).
  if (models_ && g_) {
    if (!build_avatars()) log::linef("{}(253): ERROR: Avatar Create FAILED!", kProcCpp);
  }
  // camera: view_matrix / projection_matrix (render);
  // cursor, light direction (0, -1, 1), ambient 0.7
  // render::char_select_lighting (R2).
  set_mode(0);
  if (front_) front_->request_ui_state(4);    // character select UI
  return true;
}

// one FLBasicBaseAvatar per enabled CHARACTER row, init with the
// row's body, placed at the select position, dressed.
bool CharChoiceProc::build_avatars() {
  selected_ = static_cast<int>(g_->selected_char);
  for (int i = 0; i < 6; ++i) {
    avatars_[static_cast<std::size_t>(i)].reset();
    if (objects::kCharacterEnabled[static_cast<std::size_t>(i)] == 0) continue;
    if (i >= static_cast<int>(models_->tables().characters.characters.size())) continue;
    auto a = std::make_unique<objects::BaseAvatar>();
    std::string err;
    if (!a->init(*models_, i, err)) {
      log::linef("{}(268): ERROR: {} Avatar Init FAILED! ({})", kProcCpp,
                 models_->character(i).body, err);
      return false;
    }
    avatars_[static_cast<std::size_t>(i)] = std::move(a);
    yaw_[static_cast<std::size_t>(i)] = 0.0f;
    place(i, kSelectPos);
    dress(i);
  }
  return true;
}

void CharChoiceProc::place(int i, const float pos[3]) {
  pos_[static_cast<std::size_t>(i)] = pos;
  auto& a = avatars_[static_cast<std::size_t>(i)];
  if (!a) return;
  render::Matrix w = rotation_y(yaw_[static_cast<std::size_t>(i)]);
  w.m[3][0] = pos[0];  // the translation row
  w.m[3][1] = pos[1];
  w.m[3][2] = pos[2];
  a->set_world(w);
}

// equipment slots 1..13 of the character; an empty slot wears
// the default only for slot 1 (hair); an item wears its ITEM category.
void CharChoiceProc::dress(int slot) {
  if (!g_ || !models_ || slot < 0 || slot >= 6) return;
  auto& a = avatars_[static_cast<std::size_t>(slot)];
  if (!a) return;
  for (int k = 1; k < 0xE; ++k) {
    std::int32_t key = 0;
    if (slot < net::kCharSlots && k < net::kEquipSlotsPerChar) {
      key = g_->char_equipment[static_cast<std::size_t>(slot)][static_cast<std::size_t>(k)].item.item_key;
    }
    const int idx = key == 0 ? -1 : models_->find_item(static_cast<std::uint32_t>(key));
    std::string err;
    if (idx == -1) {
      if (k == 1 && !a->wear(1, -1, err)) log::linef("Avatar wear default hair failed: {}", err);
      continue;
    }
    const int cat = models_->tables().items.records[static_cast<std::size_t>(idx)].category();
    if (!a->wear(cat, idx, err)) {
      log::linef("{}(456): ERROR: Avatar wear FAILED! ({})", kProcCpp, err);
    }
  }
}

void CharChoiceProc::set_mode(int mode) {
  mode_ = mode;
  if (mode == 0) {
    for (int i = 0; i < 6; ++i) {
      const bool has = g_ && i < net::kCharSlots && g_->chars[static_cast<std::size_t>(i)].slot != 0;
      if (has && avatars_[static_cast<std::size_t>(i)]) {
        yaw_[static_cast<std::size_t>(i)] = 0.0f;
        place(i, kSelectPos);
      }
    }
    rotation_ = 2;
    return;
  }
  if (mode == 1) {
    selected_ = 0xFF;
    for (int i = 0; i < 6; ++i) {
      if (avatars_[static_cast<std::size_t>(i)]) place(i, kCreatePos);
    }
    rotation_ = 2;
  }
}

void CharChoiceProc::select(int avatar) {
  if (avatar < 0 || avatar >= 6) return;
  if (mode_ == 0) {
    place(avatar, kSelectPos);
  } else if (mode_ == 1) {
    selected_ = avatar;
    place(avatar, kCreatePos);
  }
}

int CharChoiceProc::shown() const {
  if (mode_ == 0) return g_ ? static_cast<int>(g_->selected_char) : 0xFF;
  if (mode_ == 1) return selected_;
  return 0xFF;
}

// the shown avatar turns by step * frames about its up axis.
void CharChoiceProc::rotate(float frames, float step) {
  const int i = shown();
  if (i < 0 || i >= 6 || !avatars_[static_cast<std::size_t>(i)]) return;
  yaw_[static_cast<std::size_t>(i)] += frames * step;
  place(i, pos_[static_cast<std::size_t>(i)]);
}

// CharChoiceProc::Update (the UI update and the cursor run in
// the main loop; frames = dt * 30).
void CharChoiceProc::update(float dt) {
  const float frames = dt * 30.0f;
  switch (rotation_) {
    case 1: rotate(frames, 0.03f); break;
    case 2: rotate(frames, -0.03f); break;
    case 3: rotate(frames, 0.06f); break;
    case 4: rotate(frames, -0.06f); break;
    default: break;
  }
  for (auto& a : avatars_) {
    if (a) a->animate(frames);
  }
  // sound manager tick (S1)
}

// CharChoiceProc::Render (after the background page; camera
// LIGHTING on from FLApp): stage 0 alpha = texture, the shown avatar.
void CharChoiceProc::render(render::FfpDevice& dev) {
  using namespace render::d3d9;
  const int i = shown();
  if (i < 0 || i >= 6 || !avatars_[static_cast<std::size_t>(i)]) return;
  const render::Viewport& vp = dev.get_viewport();
  const float aspect = vp.height > 0 ? static_cast<float>(vp.width) / static_cast<float>(vp.height) : 4.0f / 3.0f;
  dev.set_transform(ts::VIEW, view_matrix());
  dev.set_transform(ts::PROJECTION, projection_matrix(aspect));
  dev.set_render_state(rs::ZENABLE, 1);
  dev.set_render_state(rs::ZWRITEENABLE, 1);
  dev.set_render_state(rs::LIGHTING, 1);
  render::apply_scene_lighting(dev, render::char_select_lighting());
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  avatars_[static_cast<std::size_t>(i)]->draw(dev);
}

// CharChoiceProc::Release: cursor, camera, the avatars
// the background page (200: "CharSelBG.mpd Release!!").
void CharChoiceProc::release() {
  for (auto& a : avatars_) a.reset();
  if (front_) front_->release_background();
}

}  // namespace fc
