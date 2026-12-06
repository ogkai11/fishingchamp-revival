#include "fl_objects/base_avatar.h"

#include <format>

#include "engine/core/log.h"

namespace fc::objects {

namespace {

bool iequals(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    char x = a[i], y = b[i];
    if (x >= 'A' && x <= 'Z') x = static_cast<char>(x - 'A' + 'a');
    if (y >= 'A' && y <= 'Z') y = static_cast<char>(y - 'A' + 'a');
    if (x != y) return false;
  }
  return true;
}

constexpr std::array<const char*, 4> kDummyNames = {"Dum_Hair", "Dum_Glasses", "Dum_Bag", "Dum_Rod"};

// An ITEM name field that names no model: the shipped table uses "B".
bool names_model(const std::string& s) { return !s.empty() && s != "B"; }

}  // namespace

bool BaseAvatar::init(AvatarModelMng& mng, int char_idx, std::string& error,
                      const std::string& body_file) {
  mng_ = &mng;
  char_idx_ = char_idx;
  if (char_idx < 0 || static_cast<std::size_t>(char_idx) >= mng.tables().characters.characters.size() ||
      !kCharacterEnabled.at(char_idx)) {
    error = std::format("character {} has no models", char_idx + 1);
    return false;
  }
  if (body_file.empty()) {
    body_ = mng.body(char_idx, error);
  } else {                              // with "%s\%s"
    auto res = mng.load_resource(AvatarModelMng::character_dir(mng.character(char_idx)) + body_file, error);
    if (res) {
      body_ = std::make_unique<render::ModelInstance>();
      if (!body_->create(mng.device(), res, error)) body_.reset();
    }
  }
  if (!body_) return false;
  dummies_.fill(-1);
  for (const auto& node : body_->model().nodes) {
    for (std::size_t d = 0; d < kDummyNames.size(); ++d) {
      if (iequals(kDummyNames[d], node.name)) dummies_[d] = static_cast<int>(node.id);
    }
  }
  for (std::size_t d = 0; d < kDummyNames.size(); ++d) {
    if (dummies_[d] < 0) {  // (line 0xBA)
      error = std::format("{}: no {} node", body_->resource().name(), kDummyNames[d]);
      return false;
    }
  }
  world_ = render::Matrix::identity();
  set_animation(0, true);  // "FB000", loop
  return true;
}

bool BaseAvatar::wear_defaults(std::string& error) {
  for (int c = kHair; c <= kShoes; ++c) {
    if (!wear(c, -1, error)) return false;
  }
  return true;
}

bool BaseAvatar::wear(int category, int item_index, std::string& error) {
  const bool equip = item_index >= 0;
  const auto& items = mng_->tables().items.records;
  if (equip && static_cast<std::size_t>(item_index) >= items.size()) {
    error = std::format("item index {} out of range", item_index);
    return false;
  }
  const data::CharacterRecord& c = mng_->character(char_idx_);
  // The model name: the ITEM model when equipped, else the CHARACTER default.
  std::string file;
  if (equip) {
    file = items[item_index].model;
  } else {
    switch (category) {
      case kCoat: file = c.top; break;
      case kPants: file = c.bottom; break;
      case kGloves: file = c.gloves; break;
      case kShoes: file = c.shoes; break;
      default: break;
    }
  }
  switch (category) {
    case kHair: return wear_hair(equip, item_index, error);
    case kCoat:
    case kPants:
    case kGloves:
    case kShoes: return wear_part(category, file, error);
    case kGlasses: return wear_glasses(equip, file, error);
    case kBag: return wear_bag(equip, file, error);
    case kRod: return wear_rod(equip, item_index, error);
    default:
      error = std::format("category {} is not worn by the avatar", category);
      return false;
  }
}

// (= FLBaseAvatar): the hair is its own model.
bool BaseAvatar::wear_hair(bool equip, int item_index, std::string& error) {
  InstancePtr h;
  if (!equip) {
    h = mng_->head(char_idx_, error);  // the preloaded CHARACTER head
  } else {
    const data::CharacterRecord& c = mng_->character(char_idx_);
    h = mng_->load_part(AvatarModelMng::character_dir(c), mng_->tables().items.records[item_index].model,
                        kHair, 1, 0, error);
  }
  if (!h) return false;
  head_ = std::move(h);
  head_is_default_ = !equip;
  if (anim_index_ >= 0) set_animation(anim_index_, anim_loop_);
  return true;
}

// (= FLBaseAvatar): coat / pants / gloves / shoes.
bool BaseAvatar::wear_part(int category, const std::string& file, std::string& error) {
  const data::CharacterRecord& c = mng_->character(char_idx_);
  auto part = mng_->load_part(AvatarModelMng::character_dir(c), file, category, 1, 0, error);
  if (!part) return false;
  std::string swap_error;
  const int moved = body_->replace_meshes_from(*part, swap_error);
  if (!swap_error.empty()) fc::log::linef("Avatar wear: {}", swap_error);
  if (moved == 0) {
    error = std::format("{}: no mesh node replaced in the body. {}", file, swap_error);
    return false;
  }
  part_res_[category] = &part->resource();
  parts_[category] = std::move(part);  // the original keeps the (now empty) part model
  return true;
}

// Item\SunGlasses
bool BaseAvatar::wear_glasses(bool equip, const std::string& file, std::string& error) {
  glasses_.reset();
  if (!equip) return true;
  glasses_ = mng_->load_part(AvatarModelMng::kItemGlassesDir, file, kGlasses, 1, 0, error);
  return glasses_ != nullptr;
}

// Item\Bag, shown. FLBaseAvatar hides it while fishing.
bool BaseAvatar::wear_bag(bool equip, const std::string& file, std::string& error) {
  bag_.reset();
  if (!equip) return true;
  bag_ = mng_->load_part(AvatarModelMng::kItemBagDir, file, kBag, 1, 0, error);
  if (!bag_) return false;
  bag_->set_visible(!fishing_mode_);
  return true;
}

// (static rod in hand) + FLBaseAvatar (the animated rod).
bool BaseAvatar::wear_rod(bool equip, int item_index, std::string& error) {
  rod_fs_.reset();
  rod_fl_.reset();
  if (!equip) return true;
  const data::ItemRecord& item = mng_->tables().items.records[item_index];
  rod_fs_ = mng_->load_part(AvatarModelMng::kItemRodDir, item.model, kRod, 0, 0, error);
  if (!rod_fs_) return false;
  if (names_model(item.s9c)) {
    // slot 6, plays C0x_FB000's clips.
    rod_fl_ = mng_->load_part(AvatarModelMng::kItemRodDir, item.s9c, kRod, 1, char_idx_, error);
    if (!rod_fl_) return false;
    // tail: the FL rod's dummies ("Dum_rod_01", "Dum_bait"
    // "Dum_cork"), _stricmp over the node table.
    static constexpr std::array<const char*, 3> kRodDummies = {"Dum_rod_01", "Dum_bait", "Dum_cork"};
    rod_dummies_.fill(-1);
    for (const auto& node : rod_fl_->model().nodes) {
      for (std::size_t d = 0; d < kRodDummies.size(); ++d) {
        if (iequals(kRodDummies[d], node.name)) rod_dummies_[d] = static_cast<int>(node.id);
      }
    }
  } else {
    rod_dummies_.fill(-1);
  }
  if (anim_index_ >= 0) set_animation(anim_index_, anim_loop_);
  return true;
}

void BaseAvatar::set_fishing_mode(bool on) {
  fishing_mode_ = on;
  if (bag_) bag_->set_visible(!on);
}

render::ModelInstance* BaseAvatar::rod() const {
  if (fishing_mode_ && rod_fl_) return rod_fl_.get();
  return rod_fs_.get();
}

const render::ModelResource* BaseAvatar::part_resource(int category) const {
  return category >= 0 && category < static_cast<int>(part_res_.size()) ? part_res_[category] : nullptr;
}

bool BaseAvatar::set_animation(int anim_index, bool loop) {
  if (!body_ || anim_index < 0 || anim_index >= static_cast<int>(kAnimationNames.size())) return false;
  const char* name = kAnimationNames[anim_index];
  if (!body_->set_animation(name, loop)) {  // (line 0x97A logs the miss)
    fc::log::linef("SetAnimation: {} has no clip {}", body_->resource().name(), name);
    return false;
  }
  if (head_ && head_->has_animation_set()) {
    if (!head_->set_animation(name, loop)) head_->set_animation_index(0, false);
  }
  if (rod_fl_) rod_fl_->set_animation(name, loop);  // (a miss leaves no clip)
  anim_index_ = anim_index;
  anim_loop_ = loop;
  return true;
}

bool BaseAvatar::set_animation_guarded(int anim_index, bool loop) {
  if (body_ && body_->playing() && anim_index_ != kAnimIdle) return false;
  return set_animation(anim_index, loop);
}

render::Matrix BaseAvatar::attach_matrix(Dummy d) const {
  return render::to_matrix(body_->node_matrix(static_cast<std::uint32_t>(dummies_[d]))) * world_;
}

// (+ the rod update of FLBaseAvatar in fishing mode)
void BaseAvatar::animate(float frames) {
  if (!body_) return;
  if (idle_fallback_ && !body_->playing()) set_animation_guarded(kAnimIdle, true);
  body_->advance(frames);
  place_attachments(frames);
}

void BaseAvatar::apply_bind_pose() {
  if (!body_) return;
  body_->apply_bind_pose();
  place_attachments(0);
}

void BaseAvatar::place_attachments(float frames) {
  body_->set_world(world_);
  // use the cast world while the cork has landed.
  const render::Matrix& w = cast_world_ ? *cast_world_ : world_;
  bag_m_ = render::to_matrix(body_->node_matrix(static_cast<std::uint32_t>(dummies_[kDumBag]))) * w;
  rod_m_ = render::to_matrix(body_->node_matrix(static_cast<std::uint32_t>(dummies_[kDumRod]))) * w;
  const render::Matrix& bag_m = bag_m_;
  const render::Matrix& rod_m = rod_m_;
  if (head_) {
    head_->advance(frames);
    head_->set_world(attach_matrix(kDumHair));
  }
  if (glasses_) glasses_->set_world(attach_matrix(kDumGlasses));
  if (bag_ && bag_->visible()) bag_->set_world(bag_m);
  if (render::ModelInstance* r = rod()) {
    if (r == rod_fl_.get()) r->advance(frames);
    r->set_world(rod_m);
  }
}

void BaseAvatar::draw(render::FfpDevice& dev) const {
  if (body_) body_->draw(dev);
  if (head_) head_->draw(dev);
  if (bag_) bag_->draw(dev);
  if (glasses_) glasses_->draw(dev);
  if (const render::ModelInstance* r = rod()) r->draw(dev);
}

render::Bounds BaseAvatar::bounds() const {
  render::Bounds b;
  for (const render::ModelInstance* m : {body_.get(), head_.get(), bag_.get(), glasses_.get(), rod()}) {
    if (m) m->bounds(b);
  }
  return b;
}

}  // namespace fc::objects
