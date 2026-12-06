#include "fl_2dui/panels/item_ui.h"

#include <algorithm>
#include <cctype>
#include <format>

#include "engine/assets/image.h"
#include "engine/assets/vfs.h"
#include "fl_data/game_data.h"

namespace fc::ui::items {

namespace {
ItemUi* g_item_ui = nullptr;

std::string upper(std::string_view s) {
  std::string u(s);
  for (char& c : u) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return u;
}

constexpr const char* kCommonTextures[] = {"ItemBG.tga", "BuyShopBG.tga", "FishBG.tga", "TradeItem.tga"};
}  // namespace

ItemUi* ItemUi::get() { return g_item_ui; }
void ItemUi::set(ItemUi* ui) { g_item_ui = ui; }

ItemUi::ItemUi(const assets::Vfs* vfs, const data::GameData* data) : vfs_(vfs), data_(data) {}
ItemUi::~ItemUi() {
  if (g_item_ui == this) g_item_ui = nullptr;
}

// ---------------------------------------------------------------- lookups

// index of the record whose code equals the key.
const data::ItemRecord* ItemUi::item_record(std::int32_t key) const {
  if (!data_ || key == 0) return nullptr;
  const int i = data_->items.items.find_by_code(static_cast<std::uint32_t>(key));
  return i < 0 ? nullptr : &data_->items.items.records[static_cast<std::size_t>(i)];
}

const data::FishRecord* ItemUi::fish_record(int fish_id) const {
  if (!data_ || fish_id < 0) return nullptr;
  return data_->items.fish.find(static_cast<std::uint16_t>(fish_id));
}

std::string ItemUi::item_name(std::int32_t key) const {
  const data::ItemRecord* r = item_record(key);
  if (!r) return {};
  std::string n = r->name;
  while (!n.empty() && (n.back() == '\n' || n.back() == '\r')) n.pop_back();
  return n;
}

int ItemUi::equip_slot_of(std::int32_t key) const {
  const data::ItemRecord* r = item_record(key);
  return r ? r->key[0] : 0;  // (+4)
}

int ItemUi::avatar_of(std::int32_t key) const {
  const data::ItemRecord* r = item_record(key);
  return r ? r->key[1] : 0;  // (+5)
}

int ItemUi::level_of(std::int32_t key) const {
  const data::ItemRecord* r = item_record(key);
  return r ? r->kind : 0;
}

// ---------------------------------------------------------------- textures

// The item textures load from archive slot 3 = ItemIcon.IGD ((3)); the name is
// upper-cased first (_strupr).
const render::Texture* ItemUi::icon_texture(std::string_view name) {
  if (name.empty()) return nullptr;
  const std::string key = upper(name);
  auto it = textures_.find(key);
  if (it != textures_.end()) return it->second.get();
  std::unique_ptr<render::Texture> tex;
  if (vfs_ && device_) {
    std::vector<std::uint8_t> bytes;
    std::string err;
    assets::Image img;
    if (vfs_->read(assets::ArchiveId::ItemIcon, key, bytes, err) && assets::decode_image(bytes, img, err, key)) {
      tex = std::make_unique<render::Texture>();
      render::TextureDesc d;
      d.width = img.width;
      d.height = img.height;
      if (!tex->create(device_, d, img.bgra.data(), img.width * 4, err)) tex.reset();
    }
    if (!tex) logf(std::format("Item texture {} not found ({})", key, err));
  }
  const render::Texture* out = tex.get();
  textures_.emplace(key, std::move(tex));
  return out;
}

const render::Texture* ItemUi::bag_icon(std::int32_t key) {
  const data::ItemRecord* r = item_record(key);
  return r ? icon_texture(r->texture) : nullptr;
}

const render::Texture* ItemUi::shop_icon(std::int32_t key) {
  const data::ItemRecord* r = item_record(key);
  return r ? icon_texture(r->icon) : nullptr;
}

const render::Texture* ItemUi::fish_image(int fish_id) {
  const data::FishRecord* f = fish_record(fish_id);
  return f ? icon_texture(f->texture) : nullptr;  // FISH
}

const render::Texture* ItemUi::common(int n) {
  if (n < 0 || n >= static_cast<int>(std::size(kCommonTextures))) return nullptr;
  return icon_texture(kCommonTextures[n]);
}

// ---------------------------------------------------------------- FIX3 fish info

void ItemUi::set_fish_info(std::int32_t fish_id, std::int32_t slot) {
  if (fish_id == -1) {
    clear_fish_info();
    return;
  }
  fish_info_ = FishInfo{};
  fish_info_.fish_id = fish_id;
  fish_info_.slot = slot;
  const FishView f = state_ ? state_->fish(slot & 0xFF) : FishView{};
  fish_info_.caught_time = f.caught_time;
  if (const data::FishRecord* r = fish_record(fish_id)) {  // FISH
    fish_info_.named = true;
    fish_info_.name = r->name;
  }
  fish_info_.length_cm = f.length_cm;
  fish_info_.place = f.value;
  fish_info_.date = f.date;
}

// ---------------------------------------------------------------- picked item / hand

void ItemUi::set_picked(const ItemView& item, int container, int slot) {
  // count byte 0 -> the 0x20 dwords are cleared.
  if (item.count == 0 || item.key == 0) {
    picked_ = Picked{};
    return;
  }
  picked_.item = item;
  picked_.container = container;
  picked_.slot = slot;
}

ItemView ItemUi::hand() const { return state_ ? state_->item(kHandContainer, kHandSlot) : ItemView{}; }

// ---------------------------------------------------------------- shop lists

bool ItemUi::ensure_shop() {
  if (!data_ || !state_) return false;
  const int zone = state_->selected_char();
  const int map = state_->map_index();
  if (zone < 0 || zone > 3) return false;
  if (shop_ && shop_zone_ == zone && shop_map_ == map) return true;
  shop_ = data::build_shop_lists(data_->shops[static_cast<std::size_t>(zone)], map);
  shop_zone_ = zone;
  shop_map_ = map;
  logf(std::format("Shop lists: {} map {} ({} items)", data::shop_file_name(zone), map, shop_->placed));
  return true;
}

int ItemUi::shop_count(int category) {
  if (!ensure_shop() || category < 1 || category > data::kShopCategories) return 0;
  return static_cast<int>(shop_->lists[static_cast<std::size_t>(category - 1)].size());
}

std::int32_t ItemUi::shop_key(int category, int index) {
  if (index < 0 || index >= shop_count(category)) return 0;
  const auto& e = shop_->lists[static_cast<std::size_t>(category - 1)][static_cast<std::size_t>(index)];
  return e ? static_cast<std::int32_t>(e->item_key) : 0;
}

int ItemUi::shop_quantity(int category, int index) {
  if (index < 0 || index >= shop_count(category)) return 0;
  const auto& e = shop_->lists[static_cast<std::size_t>(category - 1)][static_cast<std::size_t>(index)];
  return e ? e->b54 : 0;
}

// ---------------------------------------------------------------- sell list

// an empty entry (no item and no fish) is refused (the caller shows GAMEIN 0x13).
int ItemUi::add_to_sell_list(const SellEntry& e) {
  if (e.item.empty() && e.fish.empty()) return 0;
  if (static_cast<int>(sell_list_.size()) >= kSellListMax) return 0;
  sell_list_.push_back(e);
  return 1;
}

// one list per sell
// tab, every filled place of its container in slot order (walks bag 1 up to the
// capacity).
std::vector<SellEntry> ItemUi::sell_candidates(int kind) const {
  std::vector<SellEntry> out;
  if (!state_) return out;
  if (kind == 3) {
    const int cap = std::min(state_->capacity(kKeepNet), kBagSlots);
    for (int s = 0; s < cap; ++s) {
      const FishView f = state_->fish(s);
      if (f.empty()) continue;
      SellEntry e;
      e.kind = 3;
      e.container = kKeepNet;
      e.slot = s;
      e.fish = f;
      out.push_back(e);
    }
    return out;
  }
  const int container = kind == 1 ? kBagClothes : kind == 2 ? kBagTackle : kind == 4 ? kBagConsumables : 0;
  if (container == 0) return out;
  const int cap = std::min(state_->capacity(container), kBagSlots);
  for (int s = 0; s < cap; ++s) {
    const ItemView it = state_->item(container, s);
    if (it.empty()) continue;
    SellEntry e;
    e.kind = kind;
    e.container = container;
    e.slot = s;
    e.item = it;
    out.push_back(e);
  }
  return out;
}

std::string group_digits(std::int64_t v) {
  std::string s = std::format("{}", v);
  const int len = static_cast<int>(s.size());
  if (len > 3 && v >= 0) {
    int pos = len % 3;
    if (pos == 0) pos = 3;
    // insert(pos, ','), pos += 4 while pos < the original length.
    while (pos < len) {
      s.insert(static_cast<std::size_t>(pos), 1, ',');
      pos += 4;
    }
  }
  return s;
}

}  // namespace fc::ui::items
