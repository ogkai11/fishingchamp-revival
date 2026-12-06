// What the aquarium screens (FLAquaControl and its FLCAqua_* panels, phase L1c) read from and ask
// of the rest of the client. fl_2dui sits below fl_network, fl_objects and fl_main, so the
// original's direct reads of the player-info object, the aquarium vectors
// the aquarium proc and the Send* functions go through this
// interface. fl_main implements it over net::GameGlobals + net::AquaGlobals + the AquariumProc
// (fl_main/procs/aquarium_proc_host.cpp).
//
// Original sources:
//   keep-net player info fish ids, lengths, dates,
//                     capacity, count
//   aquarium bag player info fish ids, lengths, values,
//                     dates, capacity, count; the seven aquarium values
//                     freshness, food, ...
//   my aquariums vector of 0x28-byte entries (size, key,
//                     tank item, name, water, recommends)
//   FLAquaControl     the fields the network handlers share with the screens (net::AquaUiState:
//                     waiting, pending, list index, feed amounts,
//                     exhibit, status time, page)
#pragma once

#include <cstdint>
#include <string>

namespace fc::render {
class Texture;
}

namespace fc::ui {

// One fish of the keep-net (container 3) or of the aquarium bag (container 10).
struct AquaFishView {
  std::int32_t fish_id = -1;     // -1 = empty slot
  float length_cm = 0.0f;
  std::uint32_t value = 0;       // aquarium: the ;MapName index of the catch (A-L11-01)
  std::string date;              // "YYYY/MM/DD"
  // aquarium bag only (player info arrays)
  float freshness = 0.0f;        // <= 0: dead (belly up; DIEFISH.TGA icon)
  float f1c = 0.0f;              // (compares it with 70)
  float food = 0.0f;
  bool empty() const { return fish_id < 0; }
};

// One entry of the player's aquarium list or of a ranking/favourite list.
struct AquaTankView {
  std::uint32_t key = 0;
  std::int32_t tank_item = 0;    // (rankings: score)
  std::string name_cp949;
  std::string owner_cp949;
  std::uint32_t v20 = 0;         // recommends
  float water = 0.0f;
};

// The ITEM.FOB fields of a tank item the screens show (record + getters).
struct AquaTankItem {
  bool valid = false;
  std::string name_cp949;
  int equip = 0;                 // byte: the shop category + 0xD
  int level = 0;                 // byte: the upgrade level + 9
  int max_length = 0;            // stat b: largest fish in cm
  int width = 0;
  int height = 0;
  int max_fish = 0;              // (u16)
  float length = 0.0f;
  std::string theme_cp949;
  int price = 0;
  int sale_price = 0;
  std::string aqu_file;          // model string: the AQU scene
};

class AquaGame {
 public:
  virtual ~AquaGame() = default;

  // --- bags (player info)
  virtual int net_capacity() const = 0;
  virtual int net_count() const = 0;
  virtual AquaFishView net_fish(int slot) const = 0;
  virtual int aqua_capacity() const = 0;
  virtual int aqua_count() const = 0;
  virtual AquaFishView aqua_fish(int slot) const = 0;
  // the aquarium bag and its values cleared (a new aquarium is selected).
  virtual void clear_aqua_bag() = 0;
  // the aquarium bag saved / restored around a visit (copy).
  virtual void save_aqua_bag() = 0;
  virtual void restore_aqua_bag() = 0;
  virtual std::int64_t gold() const = 0;
  virtual std::int64_t cash() const = 0;

  // --- my aquariums
  virtual int tank_count() const = 0;
  virtual AquaTankView tank(int index) const = 0;
  // Rankings (UI: 5 week, 5 total, 12 latest) and favourites.
  virtual int ranking_count() const = 0;
  virtual AquaTankView ranking(int index) const = 0;
  virtual int favourite_count() const = 0;
  virtual AquaTankView favourite(int index) const = 0;

  // --- tables
  virtual std::string fish_name(int fish_id) const = 0;  // FISH (cp949)
  virtual int fish_f5111(int fish_id) const = 0;         // FISH (diet)
  virtual int fish_f5112(int fish_id) const = 0;         // FISH
  virtual AquaTankItem tank_item(std::int32_t key) const = 0;
  // on the aquarium shop (FLShop slot 7, AQUASHOP.FOB): the item
  // key of the record, 0 when none.
  virtual std::int32_t shop_key(int category, int index) const = 0;
  virtual const render::Texture* fish_icon(int fish_id) = 0;     // (FISH)
  virtual const render::Texture* fish_picture(int fish_id) = 0;  // (FISH BMP)
  virtual const render::Texture* dead_fish_icon() = 0;           // DIEFISH.TGA (UI)
  virtual const render::Texture* common_texture(int n) = 0;      // 2 = FishBG
  // the word filter (true = the name is allowed).
  virtual bool name_allowed(const std::string& cp949) const = 0;

  // --- the shared FLAquaControl fields (net::AquaUiState)
  virtual bool waiting() const = 0;
  virtual void set_waiting(bool on) = 0;
  virtual int pending() const = 0;
  virtual void set_pending(int n) = 0;
  virtual int list_index() const = 0;
  virtual void set_list_index(int i) = 0;
  virtual int feed(int i) const = 0;
  virtual void set_feed(int i, int v) = 0;
  virtual int exhibit() const = 0;
  virtual void set_exhibit(int v) = 0;
  virtual std::uint32_t status_time() const = 0;   // (timeGetTime of the last status)
  virtual void set_status_time(std::uint32_t t) = 0;
  virtual int page() const = 0;
  virtual void set_page(int p) = 0;
  virtual std::uint32_t now_ms() const = 0;        // timeGetTime (game clock in scripted runs)
  virtual std::uint32_t viewed_key() const = 0;
  virtual std::int32_t viewed_tank() const = 0;
  virtual std::uint32_t viewed_recommends() const = 0;

  // --- the aquarium proc and the state machine
  virtual void set_proc_mode(int mode) = 0;        // 1 select, 2 shop, 4 exhibit, 6 tank
  virtual int proc_mode() const = 0;
  virtual void load_tank(std::int32_t tank_item) = 0;  // with the item's AQU (shop preview)
  // the selected character's slot takes the player info back (list
  // index, the aquarium bag copy) and the app goes to state 4 (character select).
  virtual void leave_to_char_select(int list_index) = 0;
  virtual int camera() const = 0;                  // tank view camera
  virtual void set_camera(int n) = 0;
  virtual int camera_count() const = 0;            // the UI short (camera presets)
  virtual void sound(int id) = 0;

  // --- requests (Send*)
  virtual void send_item_move(int dst_c, int dst_slot, int src_c, int src_slot, int n) = 0;
  virtual void send_item_delete(std::int32_t key, int container, int slot) = 0;
  virtual void send_buy(std::int32_t item_key, int qty, const std::string& name_cp949) = 0;
  virtual void send_aqua_select(int index) = 0;
  virtual void send_aqua_status(std::uint32_t key) = 0;
  virtual void send_aqua_upgrade(int index) = 0;
  virtual void send_aqua_ranking() = 0;
  virtual void send_aqua_view(std::uint32_t key) = 0;
  virtual void confirm_replace_water() = 0;
  virtual void confirm_feed() = 0;
  virtual void confirm_add_favourite() = 0;
  virtual void confirm_recommend() = 0;
};

}  // namespace fc::ui
