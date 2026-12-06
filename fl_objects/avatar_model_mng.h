// FLAvatarModelMng (FL_OBJECTS\FLAvatarModelMng.cpp, init, ctor):
// preloads the avatar models of the playable characters and hands out per-avatar copies, with a
// per-slot cache of every worn part.
//
// Paths are the original folders under the game folder (FLGameInfo path table):
//   Models\Character\ (+ "<code>\": "%s%s\\")
//   Models\Item\ with FishingRod\, SunGlasses\, Bag\
// Models\Item\Cork\ (Cork_Ani_%03d.i3d), Models\Item\Cooker\ (Cooker%03d.i3d)
#pragma once

#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "engine/render/model.h"
#include "fl_data/item_manager.h"

namespace fc::assets {
class Vfs;
}

namespace fc::objects {

// which CHARACTER rows get models (C01..C04 yes, C05/C06 no).
inline constexpr std::array<int, 6> kCharacterEnabled = {1, 1, 1, 1, 0, 0};

// The animation name table FLApp fills.
// SetAnimation(i) plays the clip of this name.
inline constexpr std::array<const char*, 67> kAnimationNames = {
    "FB000", "FM001", "FM002", "FM003", "FA001", "FA002", "CA001", "PB000", "PC001", "PC002",
    "PC003", "PC004", "PB001", "PA001", "PA002", "PA003", "PA004", "PA005", "PA006", "PA007",
    "PF101", "PF102", "PF201", "PF202", "PF301", "PF302", "PF006", "PF007", "PF008", "PF009",
    "PL101", "PL102", "PL201", "PL202", "PL301", "PL302", "PL401", "PL402", "CM001", "CM002",
    "CM003", "BC001", "BC002", "BC003", "BC004", "BC005", "BC006", "FC001", "FC002", "FC003",
    "FC004", "FC005", "FC006", "FC007", "SM000", "SM001", "SM002", "SM003", "FC011", "IA001",
    "IA002", "IA003", "CA001", "MA001", "MA002", "MA003", "CA002"};
inline constexpr int kAnimIdle = 0x36;  // SM000: what falls back to when a clip ends

// Equipment categories (ITEM key byte 0; switch).
enum Category : int {
  kHair = 1, kCoat = 2, kPants = 3, kGloves = 4, kShoes = 5, kGlasses = 6, kBag = 7, kRod = 8,
};

class AvatarModelMng {
 public:
  using ResourcePtr = std::shared_ptr<const render::ModelResource>;
  using InstancePtr = std::unique_ptr<render::ModelInstance>;

  // bodies, heads, rods C0x_FB000
  // Cork_Ani_000..002, Cooker000..005. A file that fails is logged and
  // left empty, like the original; the result is false when any of them failed.
  // `textures` is the global texture manager every model registers in (it must outlive this).
  bool init(ID3D11Device* device, render::TextureCache& textures, const assets::Vfs& vfs,
            const data::ItemManager& tables, std::string& error);

  const data::ItemManager& tables() const { return *tables_; }
  ID3D11Device* device() const { return device_; }
  // The global texture manager the models register in (G4a: MainGame Init copies LoadMap's
  // colour-key state into it, A-G4A-07).
  render::TextureCache* texture_cache() const { return textures_; }
  // Row of ITEM.FOB whose 3 key bytes, as (k0 << 16) | (k1 << 8) | k2, equal `key`; -1 if none.
  int find_item(std::uint32_t key) const;
  const data::CharacterRecord& character(int char_idx) const {
    return tables_->characters.characters[char_idx];
  }

  // A copy of the preloaded body / default head of a character.
  InstancePtr body(int char_idx, std::string& error);
  InstancePtr head(int char_idx, std::string& error);
  // C0x_FB000: the rod skeleton whose clips the worn rod plays ([char]).
  ResourcePtr rod_animation(int char_idx) const;

  // load (or take from the slot cache) <dir><file> and return a new instance.
  // `category`/`flag` pick the cache slot. Slot 6 (the rod's FL model) plays
  // the clips of the character's C0x_FB000.
  InstancePtr load_part(const std::string& dir, const std::string& file, int category, int flag,
                        int char_idx, std::string& error);

  // Model folder paths (relative to the game folder, '\' separated like the original).
  // "Models\\Character\\C01\\" for C01.
  static std::string character_dir(const data::CharacterRecord& c);
  static constexpr const char* kItemRodDir = "Models\\Item\\FishingRod\\";
  static constexpr const char* kItemGlassesDir = "Models\\Item\\SunGlasses\\";
  static constexpr const char* kItemBagDir = "Models\\Item\\Bag\\";

  // category (+ flag) -> slot of the per-slot model cache; -1 when unknown.
  static int category_slot(int category, int flag);

  // Every resource loaded so far (tests: missing-texture warnings).
  std::vector<ResourcePtr> loaded() const;
  // Loads (cached by lower-case path) one model file; nullptr + error when it fails.
  ResourcePtr load_resource(const std::string& rel_path, std::string& error);

 private:
  InstancePtr instance_of(const ResourcePtr& res, std::string& error);

  ID3D11Device* device_ = nullptr;
  render::TextureCache* textures_ = nullptr;
  const assets::Vfs* vfs_ = nullptr;
  const data::ItemManager* tables_ = nullptr;
  std::array<ResourcePtr, 6> bodies_{};
  std::array<ResourcePtr, 6> heads_{};
  std::array<ResourcePtr, 6> rods_{};     // (C0x_FB000)
  std::array<ResourcePtr, 3> cork_ani_{};
  std::array<ResourcePtr, 6> cookers_{};
  std::map<std::string, ResourcePtr> cache_;  // lower-case relative path -> resource
};

}  // namespace fc::objects
