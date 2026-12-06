// The item side of the in-game UI (phase G5UI): what the inventory, keep-net, equipment and shop
// panels read and what they send, behind small interfaces so the panels do not depend on
// fl_network (fl_2dui sits below it).
//
//   ItemState    container/slot -> item (key, count, serial, durability), capacities, keep-net
//                fish, gold, level, selected character. fl_main adapts it over net::GameGlobals
//                the original reads the player-info object
//   ItemActions the requests: ItemMoveReq, ItemBuyReq, ItemSellReq
//                SellAllFishReq and the system chat line.
//   ItemUi the UI parts of FLItemManager: the picked item (slot
//                container; set), the info-balloon item (set
//                clear), the common item textures (ItemBG,
//                BuyShopBG, FishBG, TradeItem), the item icons from ItemIcon.IGD bag
//                icon = ITEM shop icon = ITEM fish image = FISH
//                the NPC shop lists (FLShop count, key,
//                quantity) and the sell list (FLItemManager add,
//                clear, entry).
//
// Containers (R03 §6.5, handler): 1, 2, 4 bags (clothes, tackle, consumables), 3 keep-net,
// 5 equipment (slots 1..13), 6 quick slots, 7 the cash/event bag. Slot 0 of container 7 is the
// "hand": the original moves an item by swapping it with (7, 0) (see
// docs/ui_items.md and A-G5U-02).
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "engine/render/texture.h"
#include "fl_data/shop.h"

struct ID3D11Device;

namespace fc::assets {
class Vfs;
}
namespace fc::data {
struct GameData;
struct ItemRecord;
struct FishRecord;
}  // namespace fc::data

namespace fc::ui {
class UiRoot;
}

namespace fc::ui::items {

enum Container : int {
  kBagClothes = 1,
  kBagTackle = 2,
  kKeepNet = 3,
  kBagConsumables = 4,
  kEquipment = 5,
  kQuickSlots = 6,
  kCashBag = 7,
};
inline constexpr int kBagSlots = 50;      // 0x1774 / 0x78 (player info)
inline constexpr int kEquipSlots = 14;    // equipment slots 1..13
inline constexpr int kHandContainer = kCashBag;
inline constexpr int kHandSlot = 0;

// One item record as the panels need it (the 0x78-byte record: [0] key, [1] count,
// [3] serial, [5] durability, [7..10] the four wire stats).
struct ItemView {
  std::int32_t key = 0;
  std::uint8_t count = 0;
  std::int32_t serial = 0;
  std::int32_t durability = 0;
  std::int32_t stats[4] = {0, 0, 0, 0};
  bool empty() const { return key == 0; }
};

// A keep-net entry (player info).
struct FishView {
  std::int32_t fish_id = -1;
  float length_cm = 0.0f;
  std::uint32_t value = 0;         // the MAP INDEX of the catch (TXTDATA ;MapName)
  std::string date;                // slot * 0x40, FIX3
  std::uint32_t caught_time = 0;
  bool empty() const { return fish_id < 0; }
};

// FIX3: one entry of the session's catch list (FLItemManager).
struct CatchView {
  std::int32_t fish_id = -1;
  std::int32_t slot = 0;
};

class ItemState {
 public:
  virtual ~ItemState() = default;
  // Container 1, 2, 4 (bags), 5 (equipment 1..13), 6 (quick slots 0..1), 7 (cash bag).
  virtual ItemView item(int container, int slot) const = 0;
  // (bags), (keep-net). 0 when unknown.
  virtual int capacity(int container) const = 0;
  virtual FishView fish(int slot) const = 0;  // container 3
  virtual std::int64_t gold() const = 0;
  virtual std::int64_t cash() const = 0;        // char (UpdateGoldNotify second field)
  virtual int level() const = 0;
  virtual int selected_char() const = 0;        // (0..3, 0xFF none)
  virtual int map_index() const = 0;            // (channel row map index)
  // FIX3: the catch list (count, entry; -1 -> {0, 0}, past the end ->
  // fish -1).
  virtual int catch_count() const { return 0; }
  virtual CatchView catch_entry(int index) const { (void)index; return {}; }
};

class ItemActions {
 public:
  virtual ~ItemActions() = default;
  virtual void move(int c1, int s1, int c2, int s2) = 0;            // (limiter slot 0)
  virtual void buy(std::int32_t item_key, int qty) = 0;
  virtual void sell(int container, int slot, std::int32_t uid, int qty) = 0;
  virtual void sell_all_fish() = 0;
  // a line in the chat window.
  virtual void system_text(int gamein_id) = 0;
};

// One sell-list entry (FLItemManager, 0x80 bytes: the record, kind, container, slot).
struct SellEntry {
  int kind = 0;        // 1 clothes, 2 tackle, 3 fish, 4 consumables (sell shop tab)
  int container = 0;
  int slot = 0;
  ItemView item;
  FishView fish;
};

// The UI half of FLItemManager plus FLShop's lists. One instance, reached through ItemUi::get()
// like the original's singletons.
class ItemUi {
 public:
  static ItemUi* get();
  static void set(ItemUi* ui);

  ItemUi(const assets::Vfs* vfs, const data::GameData* data);
  ~ItemUi();
  ItemUi(const ItemUi&) = delete;
  ItemUi& operator=(const ItemUi&) = delete;

  void bind(ItemState* state, ItemActions* actions) {
    state_ = state;
    actions_ = actions;
  }
  void set_device(ID3D11Device* device) { device_ = device; }
  ItemState* state() const { return state_; }
  ItemActions* actions() const { return actions_; }
  const data::GameData* data() const { return data_; }
  // Log hook (FL2DUI log lines).
  std::function<void(const std::string&)> log;
  void logf(const std::string& s) const {
    if (log) log(s);
  }

  // --- ITEM / FISH lookups (find by code + the field getters)
  const data::ItemRecord* item_record(std::int32_t key) const;
  const data::FishRecord* fish_record(int fish_id) const;
  std::string item_name(std::int32_t key) const;  // cp949
  int equip_slot_of(std::int32_t key) const;       // (ITEM +4 = key byte 0)
  int avatar_of(std::int32_t key) const;           // (ITEM +5 = key byte 1; 0 = any)
  int level_of(std::int32_t key) const;            // (ITEM)

  // --- textures
  const render::Texture* bag_icon(std::int32_t key);   // ITEM (32x32)
  const render::Texture* shop_icon(std::int32_t key);  // ITEM (64x64)
  const render::Texture* fish_image(int fish_id);      // FISH
  // 0 ItemBG.tga, 1 BuyShopBG.tga, 2 FishBG.tga, 3 TradeItem.tga (table).
  const render::Texture* common(int n);
  // Any ItemIcon.IGD image by name (case-insensitive), cached. nullptr when missing.
  const render::Texture* icon_texture(std::string_view name);

  // --- picked item (FLItemManager record, slot, container)
  struct Picked {
    ItemView item;
    int container = 0;
    int slot = 0;
    bool present() const { return item.key != 0; }
  };
  const Picked& picked() const { return picked_; }
  // a record with count 0 clears the pick.
  void set_picked(const ItemView& item, int container, int slot);
  void clear_picked() { picked_ = Picked{}; }
  // L11: exactly as the album's hover calls it: a record {key, count 1} with
  // container 0, slot 0. Only a count of 0 clears; a key of 0 is stored (an album entry never
  // registered holds fish 0). The fish menu panel reads the key back.
  void set_picked_record(std::int32_t key, int count, int container, int slot) {
    if (count == 0) {
      picked_ = Picked{};
      return;
    }
    picked_ = Picked{};
    picked_.item.key = key;
    picked_.item.count = static_cast<std::uint8_t>(count);
    picked_.container = container;
    picked_.slot = slot;
  }
  // The hand: container 7 slot 0 (FLItemManager in the original).
  ItemView hand() const;

  // --- info balloon (FLItemManager set, clear)
  struct Info {
    std::int32_t key = 0;
    int container = 0;
    int slot = 0;
  };
  const Info& info() const { return info_; }
  void set_info(std::int32_t key, int container, int slot) { info_ = Info{key, container, slot}; }
  void clear_info() { info_ = Info{}; }
  // --- FIX3: the fish info record (FLItemManager set, clear,
  // read) that FlCFishInfoPannel shows.
  struct FishInfo {
    std::int32_t fish_id = 0;
    bool named = false;           // FISH (the name pointer)
    std::string name;
    float length_cm = 0.0f;
    std::uint32_t place = 0;      // (the map index)
    std::string date;
    std::uint32_t caught_time = 0;
    std::int32_t slot = 0;
  };
  const FishInfo& fish_info() const { return fish_info_; }
  // -1 clears; else the keep-net slot's fields.
  void set_fish_info(std::int32_t fish_id, std::int32_t slot);
  void clear_fish_info() { fish_info_ = FishInfo{}; }
  // the keep-net fish of the Fish viewer's highlighted entry (initially -1), the
  // picture FlCFishInfoPannel draws (write it, reads it).
  std::int32_t info_picture_fish = -1;
  // where FlCFishInfoPannel shows
  // FlCFishMenuPannel's anchor (case 0x2082126: y - 0x81).
  int fish_info_x = 0, fish_info_y = 0;

  // Where the balloon shows (FLGameInControl, set).
  int balloon_x = 0, balloon_y = 0;
  // the inventory page last shown (1 clothes, 2 tackle, 4 consumables).
  int inventory_page = 1;
  // The buy shop's category and chosen index the buy popups read
  // and the pending buy (key) / (quantity).
  int shop_category = 1, shop_index = 0;
  std::int32_t pending_key = 0;
  int pending_qty = 0;

  // --- NPC shop (FLShop): lists of the selected character's shop file for the current map.
  // Loads them on first use (and again when the map or character changes).
  bool ensure_shop();
  int shop_count(int category);                    // items in a category
  std::int32_t shop_key(int category, int index);
  int shop_quantity(int category, int index);

  // --- sell list (max 20, GAMEIN 0x12)
  static constexpr int kSellListMax = 20;
  const std::vector<SellEntry>& sell_list() const { return sell_list_; }
  // 0 = the entry cannot be sold, 1 = added. counts.
  int add_to_sell_list(const SellEntry& e);
  void clear_sell_list() { sell_list_.clear(); }
  // The sell-shop lists (rebuilt from the item state): kind 1..4.
  std::vector<SellEntry> sell_candidates(int kind) const;

 private:
  const assets::Vfs* vfs_;
  const data::GameData* data_;
  ItemState* state_ = nullptr;
  ItemActions* actions_ = nullptr;
  ID3D11Device* device_ = nullptr;
  std::map<std::string, std::unique_ptr<render::Texture>> textures_;  // upper-case name -> texture (null = missing)
  Picked picked_;
  Info info_;
  FishInfo fish_info_;
  std::vector<SellEntry> sell_list_;
  std::optional<data::ShopLists> shop_;
  int shop_zone_ = -1, shop_map_ = -1;
};

// Thousands separators the way the panels format gold and prices ("%d" then
// every 3 digits from the left remainder).
std::string group_digits(std::int64_t v);

}  // namespace fc::ui::items
