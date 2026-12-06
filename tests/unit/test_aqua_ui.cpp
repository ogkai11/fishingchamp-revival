// L1c: the aquarium UI logic that needs no screen: FLAquaControl's fish status checks
// (through) on a fake AquaGame.
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>

#include "fl_2dui/aqua_game.h"
#include "fl_2dui/managers/aqua_control.h"
#include "fl_2dui/ui_root.h"

namespace {

using namespace fc::ui;

// A tank with up to 20 fish; every value the checks read is settable.
class FakeGame final : public AquaGame {
 public:
  std::array<AquaFishView, 50> fish{};
  int capacity = 10;
  int index = 0;
  std::int32_t tank_key = 0xE0009;
  float water = 0.0f;
  int page_ = 0;
  std::array<int, 100> diet{};       // FISH per fish id
  std::array<int, 100> tolerance{};  // FISH per fish id

  int net_capacity() const override { return 20; }
  int net_count() const override { return 0; }
  AquaFishView net_fish(int) const override { return {}; }
  int aqua_capacity() const override { return capacity; }
  int aqua_count() const override {
    int n = 0;
    for (int i = 0; i < capacity; ++i) n += fish[static_cast<std::size_t>(i)].empty() ? 0 : 1;
    return n;
  }
  AquaFishView aqua_fish(int slot) const override {
    return slot >= 0 && slot < 50 ? fish[static_cast<std::size_t>(slot)] : AquaFishView{};
  }
  void clear_aqua_bag() override { fish.fill({}); }
  void save_aqua_bag() override {}
  void restore_aqua_bag() override {}
  std::int64_t gold() const override { return 1000; }
  std::int64_t cash() const override { return 0; }
  int tank_count() const override { return 1; }
  AquaTankView tank(int) const override {
    AquaTankView t;
    t.key = 513;
    t.tank_item = tank_key;
    t.water = water;
    return t;
  }
  int ranking_count() const override { return 0; }
  AquaTankView ranking(int) const override { return {}; }
  int favourite_count() const override { return 0; }
  AquaTankView favourite(int) const override { return {}; }
  std::string fish_name(int) const override { return "fish"; }
  int fish_f5111(int id) const override { return id >= 0 && id < 100 ? diet[static_cast<std::size_t>(id)] : 0; }
  int fish_f5112(int id) const override { return id >= 0 && id < 100 ? tolerance[static_cast<std::size_t>(id)] : 0; }
  AquaTankItem tank_item(std::int32_t) const override { return {}; }
  std::int32_t shop_key(int, int) const override { return 0; }
  const fc::render::Texture* fish_icon(int) override { return nullptr; }
  const fc::render::Texture* fish_picture(int) override { return nullptr; }
  const fc::render::Texture* dead_fish_icon() override { return nullptr; }
  const fc::render::Texture* common_texture(int) override { return nullptr; }
  bool name_allowed(const std::string&) const override { return true; }
  bool waiting() const override { return false; }
  void set_waiting(bool) override {}
  int pending() const override { return 0; }
  void set_pending(int) override {}
  int list_index() const override { return index; }
  void set_list_index(int i) override { index = i; }
  int feed(int) const override { return 0; }
  void set_feed(int, int) override {}
  int exhibit() const override { return 0; }
  void set_exhibit(int) override {}
  std::uint32_t status_time() const override { return 0; }
  void set_status_time(std::uint32_t) override {}
  int page() const override { return page_; }
  void set_page(int p) override { page_ = p; }
  std::uint32_t now_ms() const override { return 0; }
  std::uint32_t viewed_key() const override { return 0; }
  std::int32_t viewed_tank() const override { return 0; }
  std::uint32_t viewed_recommends() const override { return 0; }
  void set_proc_mode(int) override {}
  int proc_mode() const override { return 1; }
  void load_tank(std::int32_t) override {}
  void leave_to_char_select(int) override {}
  int camera() const override { return 0; }
  void set_camera(int) override {}
  int camera_count() const override { return 5; }
  void sound(int) override {}
  void send_item_move(int, int, int, int, int) override {}
  void send_item_delete(std::int32_t, int, int) override {}
  void send_buy(std::int32_t, int, const std::string&) override {}
  void send_aqua_select(int) override {}
  void send_aqua_status(std::uint32_t) override {}
  void send_aqua_upgrade(int) override {}
  void send_aqua_ranking() override {}
  void send_aqua_view(std::uint32_t) override {}
  void confirm_replace_water() override {}
  void confirm_feed() override {}
  void confirm_add_favourite() override {}
  void confirm_recommend() override {}

  void put(int slot, int id, float len, float fresh, float food = 0.0f, float f1c = 0.0f) {
    AquaFishView& f = fish[static_cast<std::size_t>(slot)];
    f.fish_id = id;
    f.length_cm = len;
    f.freshness = fresh;
    f.food = food;
    f.f1c = f1c;
  }
};

}  // namespace

TEST_CASE("unit.aqua_status_hunger", "[unit][aqua]") {
  // food 0 -> icon 2 (hungry, counted), 1..50 -> 0, 51..90 -> 3, 90..100 -> 1
  // (full, counted); a dead fish -> 100. The flag is set when one was counted.
  UiRoot root;
  FakeGame g;
  AquaControl c(root, &g);
  g.put(0, 36, 15.0f, 50.0f, 0.0f);
  g.put(1, 36, 15.0f, 50.0f, 25.0f);
  g.put(2, 36, 15.0f, 50.0f, 60.0f);
  g.put(3, 36, 15.0f, 50.0f, 95.0f);
  g.put(4, 36, 15.0f, 0.0f, 0.0f);
  c.status_check(6);
  CHECK(c.fish_status[0] == 2);
  CHECK(c.fish_status[1] == 0);
  CHECK(c.fish_status[2] == 3);
  CHECK(c.fish_status[3] == 1);
  CHECK(c.fish_status[4] == 100);
  CHECK(c.status_on[5] == 1);
}

TEST_CASE("unit.aqua_status_diet_conflict", "[unit][aqua]") {
  // carnivores (FISH) and herbivores (2) together light page 7; the feed
  // panel shows only the diets present.
  UiRoot root;
  FakeGame g;
  AquaControl c(root, &g);
  g.diet[36] = 1;
  g.diet[5] = 2;
  g.put(0, 36, 15.0f, 50.0f);
  c.status_check(7);
  CHECK(c.has_carnivore == 1);
  CHECK(c.has_herbivore == 0);
  CHECK(c.status_on[6] == 0);
  CHECK(c.fish_status[0] == 0xD);
  g.put(1, 5, 15.0f, 50.0f);
  c.status_check(7);
  CHECK(c.has_herbivore == 1);
  CHECK(c.status_on[6] == 1);
  CHECK(c.fish_status[1] == 0xB);
}

TEST_CASE("unit.aqua_status_size_crowding_disease", "[unit][aqua]") {
  UiRoot root;
  FakeGame g;
  AquaControl c(root, &g);
  c.max_length = 30;
  g.capacity = 10;
  // a living fish at least as long as the tank allows
  g.put(0, 36, 30.0f, 50.0f);
  g.put(1, 36, 10.0f, 50.0f);
  c.status_check(5);
  CHECK(c.fish_status[0] == 0xC);
  CHECK(c.fish_status[1] == 100);
  CHECK(c.status_on[4] == 1);
  // crowded when capacity - capacity / 10 <= count (10 - 1 = 9)
  c.status_check(1);
  CHECK(c.status_on[0] == 0);
  for (int i = 2; i < 9; ++i) g.put(i, 36, 10.0f, 50.0f);
  c.status_check(1);
  CHECK(c.status_on[0] == 1);
  CHECK(c.fish_status[0] == 5);
  // disease when >= 70
  g.put(3, 36, 10.0f, 50.0f, 0.0f, 75.0f);
  c.status_check(8);
  CHECK(c.fish_status[3] == 4);
  CHECK(c.status_on[7] == 1);
}

TEST_CASE("unit.aqua_status_water_and_pages", "[unit][aqua]") {
  // the water band (<= 20: 1, 21..40: 2, 41..70: 3, 71..100: 4) above a fish's
  // tolerance (FISH) gives icon 7 / 8 / 9 by the difference.
  UiRoot root;
  FakeGame g;
  AquaControl c(root, &g);
  g.tolerance[36] = 1;
  g.put(0, 36, 10.0f, 50.0f);
  g.water = 10.0f;
  c.status_check(2);
  CHECK(c.fish_status[0] == 100);
  CHECK(c.status_on[1] == 0);
  g.water = 80.0f;
  c.status_check(2);
  CHECK(c.fish_status[0] == 9);
  CHECK(c.status_on[1] == 1);
  // the same page twice closes it; stores the page
  c.toggle_status_page(2);
  CHECK(g.page() == 2);
  c.toggle_status_page(2);
  CHECK(g.page() == 0);
  // temperature / oxygen marks for the Basic Tank .. Waterweed 9 / 7
  c.status_check(3);
  CHECK(c.status_on[2] == 1);
  CHECK(c.fish_status[0] == 10);
  g.tank_key = 0xE0014;  // Waterweed11
  c.status_check(4);
  CHECK(c.status_on[3] == 0);
}
