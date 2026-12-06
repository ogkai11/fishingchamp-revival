#include "fl_objects/avatar_model_mng.h"

#include <format>

#include "engine/assets/i3d.h"
#include "engine/assets/vfs.h"
#include "engine/core/log.h"

namespace fc::objects {

namespace {

std::string lower(std::string s) {
  for (char& c : s)
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  return s;
}

}  // namespace

std::string AvatarModelMng::character_dir(const data::CharacterRecord& c) {
  return std::format("Models\\Character\\{}\\", c.code);  // "%s%s\\"
}

int AvatarModelMng::category_slot(int category, int flag) {
  switch (category) {
    case 1: return 0;
    case 2: return 1;
    case 3: return 3;
    case 4: return 2;
    case 5: return 4;
    case 6: return 5;
    case 7: return 8;
    case 8: return 7 - (flag != 0 ? 1 : 0);
    case 10: return 9;
    case 11: return 10;
    default: return -1;
  }
}

AvatarModelMng::ResourcePtr AvatarModelMng::load_resource(const std::string& rel_path,
                                                          std::string& error) {
  const std::string key = lower(rel_path);
  if (auto it = cache_.find(key); it != cache_.end()) return it->second;
  std::vector<std::uint8_t> bytes;
  if (!vfs_->read_loose(rel_path, bytes, error)) return nullptr;
  auto model = std::make_shared<assets::i3d::Model>();
  if (!assets::i3d::parse_i3d(bytes, *model, error)) {
    error = std::format("{}: {}", rel_path, error);
    return nullptr;
  }
  auto res = std::make_shared<render::ModelResource>();
  if (!res->create(device_, *textures_, model, rel_path, error)) return nullptr;
  for (const std::string& w : res->warnings()) fc::log::linef("Model warning: {}", w);
  cache_[key] = res;
  return res;
}

AvatarModelMng::InstancePtr AvatarModelMng::instance_of(const ResourcePtr& res, std::string& error) {
  if (!res) {
    error = "model not loaded";
    return nullptr;
  }
  auto inst = std::make_unique<render::ModelInstance>();
  if (!inst->create(device_, res, error)) return nullptr;
  return inst;
}

bool AvatarModelMng::init(ID3D11Device* device, render::TextureCache& textures,
                          const assets::Vfs& vfs, const data::ItemManager& tables,
                          std::string& error) {
  device_ = device;
  textures_ = &textures;
  vfs_ = &vfs;
  tables_ = &tables;
  bool ok = true;
  auto load = [&](const std::string& path, ResourcePtr& slot) {
    std::string err;
    slot = load_resource(path, err);
    if (!slot) {
      fc::log::linef("FLAvatarModelMng: {} load failed: {}", path, err);
      error += err + "; ";
      ok = false;
    }
  };
  const auto& chars = tables.characters.characters;
  const std::size_t n = std::min<std::size_t>(chars.size(), kCharacterEnabled.size());
  for (std::size_t i = 0; i < n; ++i) {
    if (!kCharacterEnabled[i]) continue;
    const data::CharacterRecord& c = chars[i];
    load(character_dir(c) + c.body, bodies_[i]);   // "%s%s\\%s"
    load(character_dir(c) + c.head, heads_[i]);
    load(std::string(kItemRodDir) + c.code + "_FB000.i3d", rods_[i]);
  }
  for (int i = 0; i < 3; ++i)  // "%sCork_Ani_%03d.i3d"
    load(std::format("Models\\Item\\Cork\\Cork_Ani_{:03d}.i3d", i), cork_ani_[i]);
  for (int i = 0; i < 6; ++i)  // "%sCooker%03d.i3d"
    load(std::format("Models\\Item\\Cooker\\Cooker{:03d}.i3d", i), cookers_[i]);
  return ok;
}

AvatarModelMng::InstancePtr AvatarModelMng::body(int char_idx, std::string& error) {
  return instance_of(bodies_.at(char_idx), error);
}

AvatarModelMng::InstancePtr AvatarModelMng::head(int char_idx, std::string& error) {
  return instance_of(heads_.at(char_idx), error);
}

AvatarModelMng::ResourcePtr AvatarModelMng::rod_animation(int char_idx) const {
  return rods_.at(char_idx);
}

AvatarModelMng::InstancePtr AvatarModelMng::load_part(const std::string& dir, const std::string& file,
                                                      int category, int flag, int char_idx,
                                                      std::string& error) {
  const int slot = category_slot(category, flag);
  if (slot < 0) {
    error = std::format("unknown equipment category {}", category);
    return nullptr;
  }
  auto res = load_resource(dir + file, error);  // "%s%s"
  if (!res) return nullptr;
  auto inst = instance_of(res, error);
  if (!inst) return nullptr;
  if (slot == 6) {
    inst->share_animation_from(rods_.at(char_idx));  // with [char]
  } else if (slot == 10 && char_idx >= 1 && char_idx <= 3) {
    // Corks: + n*4 = Cork_Ani_(n-1) (the 5th argument is an animation number here).
    inst->share_animation_from(cork_ani_[char_idx - 1]);
  }
  return inst;
}

int AvatarModelMng::find_item(std::uint32_t key) const {
  const auto& t = tables_->items;
  const data::ItemRecord* r = t.find_by_key(static_cast<std::uint8_t>(key >> 16),
                                            static_cast<std::uint8_t>(key >> 8),
                                            static_cast<std::uint8_t>(key));
  return r ? static_cast<int>(r - t.records.data()) : -1;
}

std::vector<AvatarModelMng::ResourcePtr> AvatarModelMng::loaded() const {
  std::vector<ResourcePtr> out;
  for (const auto& [k, v] : cache_) out.push_back(v);
  return out;
}

}  // namespace fc::objects
