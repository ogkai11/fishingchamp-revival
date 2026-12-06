// The aquarium in the visual app (phase L1c): the AquaGame behind FLAquaControl's panels, the
// state-5 proc factory, the 3D room of the tank view and the shop preview, and the glue between
// the Aqua* handlers (net::AquaGlobals::events) and the screens.
//
// What it ports or wires:
//   LoadAquarium: the tank item's AQU (ITEM model string), the fish of the
//             aquarium bag (aquarium_fish_list, L1a) on FLAquaFishMng with their _A.i3d models
//   the frame: fish, room water/particles, the 10-minute AquaStatusReq
//   the draw of modes 5/6 (full screen) and 2 (the shop window 0x243,0xDE 0x15C x 0xB4)
//   EXIT: the selected character slot takes the player info back, state 4
//   the OK of the aquarium's two-button boxes (99, 0x65, 0x66, 0x67, 1000, 0x3E9)
//   the formatted box texts 0x4D, 1000, 0x3E9
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "engine/core/msvc_rand.h"
#include "engine/render/texture.h"
#include "fl_2dui/aqua_game.h"
#include "fl_objects/aqua/aqua_fish_mng.h"
#include "fl_objects/aqua/aqua_render.h"
#include "fl_objects/aqua/aqua_tank.h"

namespace fc::assets {
class Vfs;
}
namespace fc::data {
struct GameData;
struct ShopLists;
}  // namespace fc::data
namespace fc::render {
class FfpDevice;
}
namespace fc::ui {
class UiRoot;
class AquaControl;
}  // namespace fc::ui

namespace fc {

class ClientSession;
class FLApp;
class AquariumProc;
class Proc;

struct AquariumHostEnv {
  FLApp* app = nullptr;
  ClientSession* session = nullptr;
  ui::UiRoot* ui = nullptr;
  render::FfpDevice* device = nullptr;
  const assets::Vfs* vfs = nullptr;
  const data::GameData* data = nullptr;
  std::uint32_t seed = 1;
  std::function<std::uint32_t()> clock_ms;  // timeGetTime (the game clock in scripted runs)
};

class AquariumHost final : public ui::AquaGame {
 public:
  explicit AquariumHost(const AquariumHostEnv& env);
  ~AquariumHost() override;
  AquariumHost(const AquariumHost&) = delete;
  AquariumHost& operator=(const AquariumHost&) = delete;

  // FrontScreens' factory for state 5 (visual runs).
  std::unique_ptr<Proc> make_proc();

  // ---- the proc's calls
  void proc_init(AquariumProc* proc);
  void proc_release();
  void proc_mode_changed(int mode);
  void frame(float dt);
  void render(render::FfpDevice& dev);
  ui::AquaControl* control() const;

  // scenario / tests
  int fish_in_room() const { return static_cast<int>(fish_.size()); }
  bool room_loaded() const { return room_ && room_->loaded(); }
  const aqua::AquaRoom* room() const { return room_.get(); }

  // ---- ui::AquaGame
  int net_capacity() const override;
  int net_count() const override;
  ui::AquaFishView net_fish(int slot) const override;
  int aqua_capacity() const override;
  int aqua_count() const override;
  ui::AquaFishView aqua_fish(int slot) const override;
  void clear_aqua_bag() override;
  void save_aqua_bag() override;
  void restore_aqua_bag() override;
  std::int64_t gold() const override;
  std::int64_t cash() const override;
  int tank_count() const override;
  ui::AquaTankView tank(int index) const override;
  int ranking_count() const override;
  ui::AquaTankView ranking(int index) const override;
  int favourite_count() const override;
  ui::AquaTankView favourite(int index) const override;
  std::string fish_name(int fish_id) const override;
  int fish_f5111(int fish_id) const override;
  int fish_f5112(int fish_id) const override;
  ui::AquaTankItem tank_item(std::int32_t key) const override;
  std::int32_t shop_key(int category, int index) const override;
  const render::Texture* fish_icon(int fish_id) override;
  const render::Texture* fish_picture(int fish_id) override;
  const render::Texture* dead_fish_icon() override;
  const render::Texture* common_texture(int n) override;
  bool name_allowed(const std::string& cp949) const override;
  bool waiting() const override;
  void set_waiting(bool on) override;
  int pending() const override;
  void set_pending(int n) override;
  int list_index() const override;
  void set_list_index(int i) override;
  int feed(int i) const override;
  void set_feed(int i, int v) override;
  int exhibit() const override;
  void set_exhibit(int v) override;
  std::uint32_t status_time() const override;
  void set_status_time(std::uint32_t t) override;
  int page() const override;
  void set_page(int p) override;
  std::uint32_t now_ms() const override;
  std::uint32_t viewed_key() const override;
  std::int32_t viewed_tank() const override;
  std::uint32_t viewed_recommends() const override;
  void set_proc_mode(int mode) override;
  int proc_mode() const override;
  void load_tank(std::int32_t tank_item) override;
  void leave_to_char_select(int list_index) override;
  int camera() const override { return camera_; }
  void set_camera(int n) override { camera_ = n; }
  int camera_count() const override;
  void sound(int id) override;
  void send_item_move(int dst_c, int dst_slot, int src_c, int src_slot, int n) override;
  void send_item_delete(std::int32_t key, int container, int slot) override;
  void send_buy(std::int32_t item_key, int qty, const std::string& name_cp949) override;
  void send_aqua_select(int index) override;
  void send_aqua_status(std::uint32_t key) override;
  void send_aqua_upgrade(int index) override;
  void send_aqua_ranking() override;
  void send_aqua_view(std::uint32_t key) override;
  void confirm_replace_water() override;
  void confirm_feed() override;
  void confirm_add_favourite() override;
  void confirm_recommend() override;

 private:
  // with the AQU of `tank_item` (the fish only when `with_fish`).
  bool load_scene(std::int32_t tank_item, bool with_fish);
  void free_scene();
  void drain_events();                          // net::AquaGlobals::events -> FLAquaControl
  bool box_text(int text_id, std::string& out);  // (aquarium texts)
  bool box_ok(int text_id);                       // (aquarium texts)
  void select_aquarium();                         // (box 1000 OK)
  const render::Texture* item_icon(const std::string& name);

  AquariumHostEnv env_;
  AquariumProc* proc_ = nullptr;
  std::unique_ptr<aqua::AquaRoom> room_;
  aqua::AquaTank tank_;
  aqua::AquaFishMng fish_;
  MsvcRand rng_;
  int camera_ = 0;
  std::int32_t scene_item_ = 0;
  std::unique_ptr<data::ShopLists> aqua_shop_;  // FLShop slot 7 (AQUASHOP.FOB)
  struct SavedBag;
  std::unique_ptr<SavedBag> saved_;             // (the exhibit's copy of the bag)
  std::uint32_t last_ms_ = 0;
};

}  // namespace fc
