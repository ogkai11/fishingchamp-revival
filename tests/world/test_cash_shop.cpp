// L5 acceptance (ctest -L world): the offline cash shop, item use, the +20% effects (exp via W4's
// catch formula, fish price via W3's sale), the lucky box, renames, the Kinyo unlock of the create
// screen and persistence - between the REAL client handlers (cash_handlers.cpp) and the world
// service, on the REAL tables of the install (ITEM.FOB, the four CASHSHOP files, GAMEINMESSAGE,
// the maps' chairs). Every request and reply goes through the bytes of the links.
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "fishing_test_support.h"
#include "fl_network/generated/messages.h"
#include "fl_network/generated/senders.h"
#include "fl_network/handlers/cash_handlers.h"
#include "fl_network/handlers/fishing_handlers.h"
#include "fl_network/handlers/item_handlers.h"
#include "fl_network/handlers/register.h"
#include "fl_network/packet_manager.h"
#include "fl_network/stream.h"
#include "headless_client.h"
#include "world/cash_shop.h"
#include "world/inventory.h"
#include "world/item_use.h"
#include "world/world_service.h"

namespace fs = std::filesystem;
namespace msg = fc::net::msg;
namespace fw = fc::world;
using fc::test::HeadlessClient;
using fc::test::real_data;
using fc::test::real_vfs;
using fw::WorldConfig;
using fw::WorldService;

namespace {

constexpr std::time_t kT0 = 1180699200;  // 2007-06-01 12:00 UTC

fs::path temp_profile(const std::string& name) {
  const fs::path dir = fs::temp_directory_path() / "fc_world_tests" / ("l5_" + name);
  std::error_code ec;
  fs::remove_all(dir, ec);
  fs::create_directories(dir);
  return dir;
}

// The world clock of a test: `clock` seconds (advanced by the test; no fixed hour so it moves).
WorldConfig config_for(const fs::path& dir, std::time_t* clock) {
  WorldConfig cfg;
  cfg.save_file = dir / "profile.json";
  cfg.now = [clock] { return *clock; };
  cfg.data = &real_data();
  cfg.seats = fw::flm_seat_source(real_vfs());
  cfg.seed = 7;
  return cfg;
}

std::vector<std::string> since(const std::vector<std::string>& v, std::size_t from) {
  return std::vector<std::string>(v.begin() + static_cast<std::ptrdiff_t>(std::min(from, v.size())), v.end());
}

bool has_box(const HeadlessClient& c, int text, std::size_t from = 0) {
  for (std::size_t i = from; i < c.ui_.size(); ++i) {
    if (c.ui_[i].msg == 0x2089000u && c.ui_[i].a == 2 && c.ui_[i].b == text) return true;
  }
  return false;
}
bool has_chat(const HeadlessClient& c, int id, std::size_t from = 0) {
  return std::find(c.chat_.begin() + static_cast<std::ptrdiff_t>(std::min(from, c.chat_.size())), c.chat_.end(), id) !=
         c.chat_.end();
}

void login_to_map(HeadlessClient& c, int map = 0) {
  REQUIRE(c.connect_login());
  c.frame(3);
  REQUIRE(c.click_slot(map));
  c.frame(3);
  REQUIRE(c.state_ == 4);
}

void create(HeadlessClient& c, int avatar, const std::string& name) {
  msg::CharCreateReq req;
  req.avatar_slot_1to4 = static_cast<std::uint8_t>(avatar);
  req.name = name;
  REQUIRE(fc::net::send_char_create_req(c.net_, req) == fc::net::SendResult::kSent);
  c.frame(2);
}

void select(HeadlessClient& c, const std::string& name) {
  for (std::uint32_t i = 0; i < 4; ++i) {
    if (c.g_.chars[i].name == name) c.g_.selected_char = i;
  }
  msg::CharSelectReq sel;
  sel.name = name;
  REQUIRE(fc::net::send_char_select_req(c.net_, sel) == fc::net::SendResult::kSent);
  c.frame(4);
  REQUIRE(c.state_ == 7);
}

const fw::CharacterRecord& char_of(const WorldService& w, int slot) {
  const auto& c = w.profile().chars[static_cast<std::size_t>(slot - 1)];
  REQUIRE(c.has_value());
  return *c;
}

// CashItemBuyReq {key, column}; returns the reply's status.
int cash_buy(HeadlessClient& c, std::uint32_t key, int column) {
  const std::size_t mark = c.received_.size();
  REQUIRE(fc::net::send_cash_item_buy(c.net_, c.g_, static_cast<std::int32_t>(key), column) == fc::net::SendResult::kSent);
  c.frame(1);
  const auto got = since(c.received_, mark);
  REQUIRE(got == std::vector<std::string>{"CashItemBuyReply"});
  CHECK(c.g_.cash.waiting == 0);
  return c.g_.cash.last_cash_buy_status;
}

// The client's bag-4 slot holding `key`, or -1.
int bag4_slot(const HeadlessClient& c, std::uint32_t key) {
  for (int s = 0; s < fc::net::PlayerInfo::kBagItems; ++s) {
    if (c.g_.player.bags[4][static_cast<std::size_t>(s)].item_key == static_cast<std::int32_t>(key)) return s;
  }
  return -1;
}

// ItemUseReq through the client's sender (its own checks first). Returns the received names.
std::vector<std::string> use(HeadlessClient& c, std::uint32_t key, int container, int slot, bool expect_sent = true) {
  const std::size_t mark = c.received_.size();
  const bool sent = fc::net::send_item_use(c.net_, c.g_, c, static_cast<std::int32_t>(key), container, slot);
  REQUIRE(sent == expect_sent);
  if (sent) CHECK(c.g_.cash.bag_use_pending + c.g_.cash.quick_use_pending == 1);
  c.frame(1);
  if (sent) CHECK(c.g_.cash.bag_use_pending + c.g_.cash.quick_use_pending == 0);  // UsedItemNotify cleared it
  return since(c.received_, mark);
}

// A raw ItemUseReq (bypassing the client's checks) - the world's own rules.
std::vector<std::string> use_raw(HeadlessClient& c, std::uint32_t key, int container, int slot) {
  const std::size_t mark = c.received_.size();
  msg::ItemUseReq m;
  m.item_uid = static_cast<std::int32_t>(key);
  m.container = static_cast<std::uint8_t>(container);
  m.slot = static_cast<std::uint8_t>(slot);
  REQUIRE(fc::net::send_item_use_req(c.net_, m) == fc::net::SendResult::kSent);
  c.frame(1);
  return since(c.received_, mark);
}

int sit_cast_wait_bite(HeadlessClient& c, WorldService& w, int seat) {
  REQUIRE(fc::net::send_take_chair(c.net_, seat) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(c.g_.fishing.seated);
  REQUIRE(fc::net::send_fishing_ready(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  const auto& seats = w.fishing().seats_of(w.state_json()["session"]["map_index"].get<int>());
  REQUIRE(seats.has_value());
  const auto& si = (*seats)[static_cast<std::size_t>(seat)];
  const int bites = c.g_.fishing.bite_count;
  REQUIRE(fc::net::send_throw_cork(c.net_, si.x + 4.0f, si.z + 4.0f, 2.4f) == fc::net::SendResult::kSent);
  c.frame(1);
  int frames = 0;
  while (c.g_.fishing.bite_count == bites && frames < 60 * 30) {
    c.frame(1);
    ++frames;
  }
  REQUIRE(c.g_.fishing.bite_count == bites + 1);
  return frames;
}

// Every frame the world sent, decoded with the client's codec and encoded again.
struct FrameCheck {
  std::vector<std::vector<std::uint8_t>> frames;
  void attach(WorldService& w) {
    w.set_frame_tap([this](const std::string&, std::span<const std::uint8_t> f) { frames.emplace_back(f.begin(), f.end()); });
  }
  std::map<std::string, int> verify() const {
    fc::net::PacketManager pm;
    fc::net::register_client_packets(pm);
    std::map<std::string, int> seen;
    for (const auto& f : frames) {
      REQUIRE(f.size() >= 4);
      const auto opcode = static_cast<std::uint16_t>(f[0] | (f[1] << 8));
      const auto body_len = static_cast<std::uint16_t>(f[2] | (f[3] << 8));
      INFO("opcode 0x" << std::hex << opcode);
      REQUIRE(f.size() == 4u + body_len);
      auto m = pm.create_packet(opcode);
      REQUIRE(m);
      fc::net::StreamReader r(std::span<const std::uint8_t>(f.data() + 4, body_len));
      REQUIRE(m->deserialize(r));
      REQUIRE(r.ok());
      CHECK(r.consumed() == body_len);
      std::vector<std::uint8_t> again;
      REQUIRE(fc::net::encode_frame(*m, again));
      CHECK(again == f);
      ++seen[std::string(m->get_name())];
    }
    return seen;
  }
};

}  // namespace

// ---------------------------------------------------------------------------------------------

TEST_CASE("world.cash_rules_data", "[world]") {
  const auto& d = real_data();
  const auto& rules = fw::default_rules();
  const fw::CashRules& cr = rules.cash;
  REQUIRE(cr.enabled);
  CHECK(cr.start_balance > 0);
  // Container 7 is the mouse-cursor item: food and cash items live in bag 4 (A-L5-01).
  CHECK(fw::home_container(17) == fw::kBag4);
  CHECK(fw::home_container(20) == fw::kBag4);

  // Every item the client sends ItemUseReq for with a use kind it checks (4, 5, 6, 7)
  // has a rule, and its kind is the reply kind handles for it.
  const std::set<int> hp_texts = {10, 30, 50, 60, 80, 100, 130, 150, 200, 250, 300};  // GAMEIN 0xEC..0xF6
  int usable = 0;
  for (const auto& r : d.items.items.records) {
    const int use = static_cast<int>(r.v78);
    if (use < 4 || use > 7) continue;
    ++usable;
    INFO("ITEM " << std::hex << r.code << " " << r.name << " use " << use);
    const fw::ItemUseRule* u = cr.use_rule(r.code);
    REQUIRE(u != nullptr);
    switch (use) {
      case 4:
        CHECK(u->kind == fw::kUseHp);
        CHECK(hp_texts.count(u->amount) == 1);
        // the amount is the description's "(recovers N HP)"
        CHECK(r.desc.find(std::to_string(u->amount)) != std::string::npos);
        break;
      case 5: CHECK((u->kind == fw::kUseExpBonus || u->kind == fw::kUsePingBonus)); break;
      case 6: CHECK(u->kind == fw::kUseScan); break;
      case 7: CHECK(u->kind == fw::kUseShoestring); break;
    }
    CHECK(fw::home_container(r.key[0]) == fw::kBag4);
  }
  CHECK(usable == 18);  // 14 HP items, Scan, ExpPower, PingPower, Shoestring
  CHECK(cr.use_rule(0x110014)->kind == fw::kUseExpBonus);
  CHECK(cr.use_rule(0x110015)->kind == fw::kUsePingBonus);
  for (std::uint32_t k = 0x110001; k <= 0x110004; ++k) {  // the four stat foods ("Increases Power" ...)
    const fw::ItemUseRule* u = cr.use_rule(k);
    REQUIRE(u != nullptr);
    CHECK(u->kind == static_cast<int>(k - 0x110000));
    CHECK(fw::item_info(d.items.items, k).has_value());
  }
  // Lucky boxes: use kinds 0x11/0x12 (the bag-4 window opens them); every prize exists
  // and lands in a bag the client's finish reply fills (1, 2, 4).
  REQUIRE(cr.lucky_box_keys.size() == 2);
  for (const auto k : cr.lucky_box_keys) {
    const auto i = fw::item_info(d.items.items, k);
    REQUIRE(i.has_value());
    CHECK((i->use_kind == 0x11 || i->use_kind == 0x12));
  }
  REQUIRE_FALSE(cr.lucky_box.empty());
  for (const auto& p : cr.lucky_box) {
    const auto i = fw::item_info(d.items.items, p.key);
    REQUIRE(i.has_value());
    const int bag = fw::home_container(i->category);
    CHECK((bag == 1 || bag == 2 || bag == 4));
    CHECK((p.count == 1 || i->stack > 1));
  }
  // Every cash-shop record sells a known item for a price, into bag 1, 2 or 4.
  int records = 0;
  for (int zone = 0; zone < 4; ++zone) {
    for (const auto& rec : d.cash_shops[static_cast<std::size_t>(zone)].records) {
      ++records;
      const auto i = fw::item_info(d.items.items, rec.v20);
      REQUIRE(i.has_value());
      CHECK(i->is_cash);
      CHECK(rec.v18 > 0);
      const int bag = fw::home_container(i->category);
      CHECK((bag == 1 || bag == 2 || bag == 4));
    }
  }
  CHECK(records == 51 + 51 + 116 + 116);
  // Kinyo's unlock item (FlCCharKinyoFrame buys 0x140001 for avatar 3).
  const fw::CharacterUnlock* kinyo = cr.unlock_of(3);
  REQUIRE(kinyo != nullptr);
  CHECK(kinyo->item_key == 0x140001);
  const auto ki = fw::item_info(d.items.items, 0x140001);
  REQUIRE(ki.has_value());
  CHECK(ki->name == "Kinyo");
  CHECK(ki->category == 20);
  CHECK(cr.unlock_of(4) != nullptr);
  CHECK(cr.unlock_of(1) == nullptr);
}

TEST_CASE("world.cash_buy", "[world]") {
  std::time_t clock = kT0;
  const fs::path dir = temp_profile("buy");
  WorldConfig cfg = config_for(dir, &clock);
  cfg.rules.bag4 = 3;
  WorldService w(std::move(cfg));
  std::string err;
  REQUIRE(w.load(err));
  FrameCheck fc_;
  fc_.attach(w);
  HeadlessClient c(w, &real_data());
  login_to_map(c);
  create(c, 1, "Buyer");
  select(c, "Buyer");
  const std::int64_t start = fw::default_rules().cash.start_balance;
  // World entry: UpdateGoldNotify carries the account's cash (the second field).
  CHECK(c.g_.player.info.second_currency == start);

  // The shop opens: CashRefreshReq -> CashRefreshReply {1, cash}.
  c.g_.player.info.second_currency = 0;
  REQUIRE(fc::net::send_cash_refresh(c.net_, c.g_) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(c.g_.player.info.second_currency == start);
  CHECK(c.g_.cash.waiting == 0);

  // ExpPower for 7 days (EORICASHSHOP tab 0 row 5 column 0: 500 cash) -> bag 4, rental expiry.
  REQUIRE(cash_buy(c, 0x110014, 0) == fw::kCashBuyOk);
  CHECK(has_box(c, 0xDF));  // " purchased."
  CHECK(w.state_json()["cash"]["balance"] == start - 500);
  CHECK(c.g_.player.info.second_currency == start - 500);
  const int s_exp = bag4_slot(c, 0x110014);
  REQUIRE(s_exp >= 0);
  CHECK(c.g_.player.bags[4][static_cast<std::size_t>(s_exp)].param_c == static_cast<std::uint32_t>(kT0 + 7 * 86400));
  // The Inline Helmet for 30 days (column 1: 250) -> bag 1 (hair).
  REQUIRE(cash_buy(c, 0x010164, 1) == fw::kCashBuyOk);
  CHECK(c.g_.player.bags[1][0].item_key == 0x010164);
  CHECK(c.g_.player.bags[1][0].param_c == static_cast<std::uint32_t>(kT0 + 30 * 86400));
  // Rod of Smiting (7 days, 86) -> bag 2 with the cash rod's durability ITEM (9000).
  REQUIRE(cash_buy(c, 0x080164, 0) == fw::kCashBuyOk);
  CHECK(c.g_.player.bags[2][0].item_key == 0x080164);
  CHECK(c.g_.player.bags[2][0].durability == 9000);
  // Beef Jerky x20 (tab 3, 50 cash) twice: one stack of 40 in bag 4.
  REQUIRE(cash_buy(c, 0x11000F, 0) == fw::kCashBuyOk);
  REQUIRE(cash_buy(c, 0x11000F, 0) == fw::kCashBuyOk);
  const int s_jerky = bag4_slot(c, 0x11000F);
  REQUIRE(s_jerky >= 0);
  CHECK(c.g_.player.bags[4][static_cast<std::size_t>(s_jerky)].count == 40);
  CHECK(w.state_json()["cash"]["balance"] == start - 500 - 250 - 86 - 100);
  // Not in this avatar's file / no such column: status 0 (silent).
  const std::size_t boxes = c.ui_.size();
  CHECK(cash_buy(c, 0x010264, 0) == fw::kCashBuyFailed);  // Somi's cap
  CHECK(cash_buy(c, 0x110014, 4) == fw::kCashBuyFailed);
  CHECK_FALSE(has_box(c, 0x0C, boxes));
  // Bag 4 holds 3 records: ExpPower, Jerky, then PingPower; a 4th item -> 0x11 "Inventory is full."
  REQUIRE(cash_buy(c, 0x110015, 0) == fw::kCashBuyOk);
  CHECK(cash_buy(c, 0x110016, 0) == fw::kCashBuyBagFull);
  CHECK(has_box(c, 0x0C));
  const auto balance_before = w.state_json()["cash"]["balance"].get<std::int64_t>();

  // Offline top-up: CashChargeInfoReq adds the free charge_amount (no browser, ever).
  REQUIRE(fc::net::send_cash_charge_info(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(w.state_json()["cash"]["balance"] == balance_before + fw::default_rules().cash.charge_amount);
  REQUIRE(c.charge_pages_.size() == 1);
  CHECK(c.charge_pages_[0].rfind("offline:", 0) == 0);
  CHECK(c.g_.player.info.second_currency == balance_before + fw::default_rules().cash.charge_amount);

  // Not enough cash: 7 -> "Insufficient cash." (a poor account).
  {
    std::time_t clock2 = kT0;
    const fs::path dir2 = temp_profile("buy_poor");
    WorldConfig cfg2 = config_for(dir2, &clock2);
    cfg2.rules.cash.start_balance = 60;
    WorldService w2(std::move(cfg2));
    REQUIRE(w2.load(err));
    HeadlessClient c2(w2, &real_data());
    login_to_map(c2);
    create(c2, 1, "Poor");
    select(c2, "Poor");
    CHECK(cash_buy(c2, 0x110014, 0) == fw::kCashBuyNoCash);
    CHECK(has_box(c2, 0x0B));
    CHECK(w2.state_json()["cash"]["balance"] == 60);
  }

  const auto seen = fc_.verify();
  CHECK(seen.at("CashItemBuyReply") == 9);
  CHECK(seen.at("CashRefreshReply") == 1);
  CHECK(seen.at("CashChargeInfoReply") == 1);
  CHECK(c.net_.game().stats().frames_skipped_unknown == 0);
  CHECK(c.net_.game().stats().frames_bad_body == 0);
}

TEST_CASE("world.item_use_effects", "[world]") {
  std::time_t clock = kT0;
  const fs::path dir = temp_profile("use");
  WorldService w(config_for(dir, &clock));
  std::string err;
  REQUIRE(w.load(err));
  FrameCheck fc_;
  fc_.attach(w);
  HeadlessClient c(w, &real_data());
  login_to_map(c);
  create(c, 1, "User");
  select(c, "User");

  // ---- ExpPower (kind 5): until the item's own 7-day expiry.
  REQUIRE(cash_buy(c, 0x110014, 0) == fw::kCashBuyOk);
  int s = bag4_slot(c, 0x110014);
  auto got = use(c, 0x110014, 4, s);
  CHECK(got == std::vector<std::string>{"ItemUseReply", "UsedItemNotify"});
  CHECK(c.g_.cash.last_item_use_kind == fw::kUseExpBonus);
  CHECK(c.g_.exp_bonus == 1);
  CHECK(c.g_.cash.special.active[0] == 1);
  CHECK(c.g_.cash.special.expiry[0] == static_cast<std::uint32_t>(kT0 + 7 * 86400));
  CHECK(has_chat(c, 0xF8));    // "You have earned 20% bonus experience."
  CHECK(bag4_slot(c, 0x110014) < 0);  // used up (UsedItemNotify status 1)
  CHECK(w.state_json()["cash"]["exp_bonus"] == true);
  // A second one: the client refuses ("Already in use.", 0xFD); a raw request is refused too, and
  // still gets its UsedItemNotify (the unchanged record frees the use lock).
  REQUIRE(cash_buy(c, 0x110014, 0) == fw::kCashBuyOk);  // another 7-day one
  s = bag4_slot(c, 0x110014);
  const std::size_t chats = c.chat_.size();
  CHECK(use(c, 0x110014, 4, s, /*expect_sent=*/false).empty());
  CHECK(has_chat(c, 0xFD, chats));
  got = use_raw(c, 0x110014, 4, s);
  CHECK(got == std::vector<std::string>{"ItemUseReply", "UsedItemNotify"});
  CHECK(bag4_slot(c, 0x110014) == s);  // still there

  // ---- PingPower (6) and Shoestring (9).
  REQUIRE(cash_buy(c, 0x110015, 0) == fw::kCashBuyOk);
  use(c, 0x110015, 4, bag4_slot(c, 0x110015));
  CHECK(c.g_.ping_bonus == 1);
  CHECK(c.g_.cash.special.active[1] == 1);
  CHECK(has_chat(c, 0xF9));
  REQUIRE(cash_buy(c, 0x110016, 0) == fw::kCashBuyOk);
  use(c, 0x110016, 4, bag4_slot(c, 0x110016));
  CHECK(c.g_.cash.shoe_bonus == 1);
  CHECK(c.g_.cash.special.active[2] == 1);
  CHECK(has_chat(c, 0x100));  // "Using Shoelaces."

  // ---- Stat foods (kinds 1..4): +5/+10/+100/+15 for 600 s, then back (ExpiredFunctionNotify).
  const auto& ch = char_of(w, 1);
  const int str0 = ch.strength, luck0 = ch.luck, fp0 = ch.focus_power, fr0 = ch.focus_rate;
  const int amounts[4] = {5, 10, 100, 15};
  for (int k = 1; k <= 4; ++k) {
    const auto g = w.cash().grant_item(0x110000u + static_cast<std::uint32_t>(k), 1);
    REQUIRE(g.has_value());
    REQUIRE(g->first.container == fw::kBag4);
    got = use(c, 0x110000u + static_cast<std::uint32_t>(k), 4, g->first.slot);
    CHECK(got == std::vector<std::string>{"ItemUseReply", "UsedItemNotify"});
    CHECK(c.g_.cash.last_item_use_kind == k);
    CHECK(has_chat(c, 0xE7 + k));  // 0xE8..0xEB
    CHECK(c.g_.cash.stat_bars[static_cast<std::size_t>(k - 1)].steps == 100);
    CHECK(c.g_.cash.stat_bars[static_cast<std::size_t>(k - 1)].step_s == 6.0f);  // 600 * 0.01
  }
  CHECK(c.g_.player.info.strength == str0 + amounts[0]);
  CHECK(c.g_.player.info.luck == luck0 + amounts[1]);
  CHECK(c.g_.player.info.focus_power == fp0 + amounts[2]);
  CHECK(c.g_.player.info.focus_rate == fr0 + amounts[3]);
  CHECK(ch.strength == str0 + amounts[0]);
  CHECK(ch.focus_power == fp0 + amounts[2]);

  // ---- HP items: full HP -> the client refuses ("Your HP is already full.", 0xFC).
  REQUIRE(c.g_.player.info.hp == c.g_.player.info.hp_max);
  REQUIRE(cash_buy(c, 0x11000F, 0) == fw::kCashBuyOk);  // Beef Jerky x20 (+50 HP)
  const int s_jerky = bag4_slot(c, 0x11000F);
  CHECK(use(c, 0x11000F, 4, s_jerky, false).empty());
  CHECK(has_chat(c, 0xFC));
  // Scan off the seat: the client refuses ("Useable while fishing.", 0xE2) and so does the world.
  REQUIRE(cash_buy(c, 0x110013, 0) == fw::kCashBuyOk);  // Scan x20
  const int s_scan = bag4_slot(c, 0x110013);
  CHECK(use(c, 0x110013, 4, s_scan, false).empty());
  CHECK(has_chat(c, 0xE2));
  got = use_raw(c, 0x110013, 4, s_scan);
  CHECK(c.g_.player.bags[4][static_cast<std::size_t>(s_scan)].count == 20);

  // ---- Time passes: the stat foods end (601 s), the specials stay (7 days).
  const std::size_t mark = c.received_.size();
  clock += 601;
  c.frame(2);
  const auto ended = since(c.received_, mark);
  CHECK(std::count(ended.begin(), ended.end(), "ExpiredFunctionNotify") == 4);
  CHECK(c.g_.player.info.strength == str0);
  CHECK(c.g_.player.info.luck == luck0);
  CHECK(c.g_.player.info.focus_power == fp0);
  CHECK(c.g_.player.info.focus_rate == fr0);
  CHECK(char_of(w, 1).strength == str0);
  CHECK(c.g_.exp_bonus == 1);
  // ... and 7 days later the specials end too, and the 30-day / 7-day rentals in the bags.
  REQUIRE(cash_buy(c, 0x010164, 0) == fw::kCashBuyOk);  // helmet, 7 days
  const std::size_t mark2 = c.received_.size();
  clock = kT0 + 7 * 86400 + 700;
  c.frame(2);
  const auto ended2 = since(c.received_, mark2);
  CHECK(std::count(ended2.begin(), ended2.end(), "ExpiredFunctionNotify") == 3);
  CHECK(std::count(ended2.begin(), ended2.end(), "ExpiredItemNotify") == 1);
  CHECK(std::count(ended2.begin(), ended2.end(), "RemoveItemListNotify") == 1);
  CHECK(c.g_.exp_bonus == 0);
  CHECK(c.g_.ping_bonus == 0);
  CHECK(c.g_.cash.shoe_bonus == 0);
  CHECK(c.g_.cash.special.shown == false);
  CHECK(w.state_json()["cash"]["exp_bonus"] == false);
  CHECK(c.g_.player.bags[1][0].item_key == 0);         // the 7-day helmet is gone
  CHECK(bag4_slot(c, 0x110014) < 0);                   // the unused 7-day ExpPower expired too
  CHECK(std::any_of(c.g_.cash.expired_items.begin(), c.g_.cash.expired_items.end(),
                    [](const auto& e) { return e.first == 0x010164; }));
  CHECK(bag4_slot(c, 0x11000F) >= 0);                  // permanent items stay

  const auto seen = fc_.verify();
  CHECK(seen.at("ItemUseReply") >= 9);
  CHECK(seen.at("UsedItemNotify") >= 9);
  CHECK(seen.at("ExpiredFunctionNotify") == 7);
  CHECK(seen.at("ExpiredItemNotify") == 1);
  CHECK(c.net_.game().stats().frames_bad_body == 0);
}

TEST_CASE("world.item_use_exp_bonus_fishing", "[world]") {
  // ExpPower on -> a catch credits base + ftol(base * 0.2f), the same number the
  // client prints; HP items on and off the seat; Scan while fishing; PingPower on the sale.
  std::time_t clock = kT0;
  const fs::path dir = temp_profile("exp_fishing");
  WorldService w(config_for(dir, &clock));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  login_to_map(c);
  create(c, 1, "Angler");
  select(c, "Angler");
  REQUIRE(cash_buy(c, 0x110014, 0) == fw::kCashBuyOk);
  REQUIRE(cash_buy(c, 0x110015, 0) == fw::kCashBuyOk);
  REQUIRE(cash_buy(c, 0x11000F, 0) == fw::kCashBuyOk);  // Beef Jerky (+50 HP) x20
  REQUIRE(cash_buy(c, 0x110013, 0) == fw::kCashBuyOk);  // Scan x20
  use(c, 0x110014, 4, bag4_slot(c, 0x110014));
  REQUIRE(c.g_.exp_bonus == 1);

  const std::uint32_t exp0 = char_of(w, 1).exp;
  sit_cast_wait_bite(c, w, 0);
  // Scan while fishing (kind 8).
  const int s_scan = bag4_slot(c, 0x110013);
  auto got = use(c, 0x110013, 4, s_scan);
  CHECK(got == std::vector<std::string>{"ItemUseReply", "UsedItemNotify"});
  CHECK(c.g_.cash.scan_shown);
  CHECK(has_chat(c, 0xF7));
  CHECK(c.g_.player.bags[4][static_cast<std::size_t>(s_scan)].count == 19);
  const auto bite = c.g_.fishing;
  REQUIRE(fc::net::send_strike(c.net_, c.g_, true) == fc::net::SendResult::kSent);
  c.frame(1);
  c.g_.player.info.hp = 40;  // the fight drained the client's HP; FightingFinishReq reports it
  REQUIRE(fc::net::send_fighting_finish(c.net_, c.g_, true, static_cast<std::uint32_t>(bite.fish_id), 1.0f) ==
          fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(c.g_.fishing.finish_status == 1);
  // Q1 (A-Q1-03): the catch's UpdateGoldNotify carries the account's cash, not 0.
  CHECK(c.g_.player.info.second_currency == w.profile().cash.balance);
  const auto& sp = *w.fishing().species().find(static_cast<std::uint32_t>(c.g_.fishing.last_catch.fish_id));
  const int base = fc::net::catch_line_exp(c.g_.fishing.last_catch.length_cm, sp.f5105, sp.f5107, false);
  const int bonus = static_cast<int>(static_cast<float>(base) * 0.2f);
  CHECK(c.g_.fishing.last_exp_display == base + bonus);  // the client's line
  CHECK(char_of(w, 1).exp - exp0 == static_cast<std::uint32_t>(base + bonus));  // == the server's credit
  CHECK(c.g_.player.info.exp == char_of(w, 1).exp);
  std::printf("exp bonus: base %d + %d = %d exp for %.2f cm\n", base, bonus, base + bonus,
              static_cast<double>(c.g_.fishing.last_catch.length_cm));
  CHECK(char_of(w, 1).hp == 40);  // the server took the client's HP (A-L5-04)

  // HP item on the seat: the client adds, the world too; no UpdateAbility.
  const int s_jerky = bag4_slot(c, 0x11000F);
  got = use(c, 0x11000F, 4, s_jerky);
  CHECK(got == std::vector<std::string>{"ItemUseReply", "UsedItemNotify"});
  CHECK(has_chat(c, 0xEE));  // "You have recovered 50 hitpoints"
  CHECK(c.g_.player.info.hp == 90);
  CHECK(char_of(w, 1).hp == 90);
  CHECK(c.g_.cash.hp_item_cooldown == 10.0f);
  // At once again: the client's 10 s cooldown ("You may use the item in 10 seconds.").
  CHECK(use(c, 0x11000F, 4, s_jerky, false).empty());
  CHECK(has_chat(c, 0xFA));
  // Raw: the world's cooldown too.
  use_raw(c, 0x11000F, 4, s_jerky);
  CHECK(char_of(w, 1).hp == 90);
  // Off the seat, 11 s later: the client SETS hp = 50, the world follows with the
  // true HP (UpdateAbilityNotify): 90 + 50 = 140 (the maximum is 300 since FIX5, A-FIX5-02).
  REQUIRE(fc::net::send_rise_chair(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE_FALSE(c.g_.fishing.seated);
  clock += 11;
  fc::net::tick_item_cooldown(c.g_, 11.0f);
  got = use(c, 0x11000F, 4, s_jerky);
  CHECK(got == std::vector<std::string>{"ItemUseReply", "UsedItemNotify", "UpdateAbilityNotify"});
  CHECK(char_of(w, 1).hp == 140);
  CHECK(c.g_.player.info.hp == 140);
  CHECK(c.g_.player.bags[4][static_cast<std::size_t>(s_jerky)].count == 18);

  // PingPower on: the keep-net sells for value + ftol(value * 0.2f). Since L11 the
  // value is computed at sale time (without the flag, A-L11-01).
  use(c, 0x110015, 4, bag4_slot(c, 0x110015));
  REQUIRE(c.g_.ping_bonus == 1);
  const auto& kn = char_of(w, 1).inventory.keep_net();
  std::uint64_t expect = 0;
  for (const auto& f : kn) {
    if (!f) continue;
    const auto& fs = *w.fishing().species().find(f->fish_id);
    const std::uint32_t value = fw::fish_sell_price(fs.f5108, fs.f5105, f->length_cm, false);
    expect += value + static_cast<std::uint32_t>(static_cast<std::int32_t>(static_cast<float>(value) * 0.2f));
    // Composes with O1's price (A-O1-06): without the flag, paid = with it.
    CHECK(fw::fish_sale_price(fw::ShopContext{nullptr, nullptr, -1, {}, true, 0.2f}, value) ==
          fw::fish_sell_price(fs.f5108, fs.f5105, f->length_cm, true));
  }
  REQUIRE(expect > 0);
  const std::int32_t gold0 = char_of(w, 1).gold;
  REQUIRE(fc::net::send_sell_all_fish(c.net_) == fc::net::SendResult::kSent);
  c.frame(1);
  CHECK(char_of(w, 1).gold - gold0 == static_cast<std::int32_t>(expect));
  CHECK(c.g_.player.info.gold == char_of(w, 1).gold);
}

TEST_CASE("world.kinyo_unlock_lucky_box_rename", "[world]") {
  std::time_t clock = kT0;
  const fs::path dir = temp_profile("kinyo");
  {
    WorldService w(config_for(dir, &clock));
    std::string err;
    REQUIRE(w.load(err));
    FrameCheck fc_;
    fc_.attach(w);
    HeadlessClient c(w, &real_data());
    login_to_map(c);
    const std::int64_t start = fw::default_rules().cash.start_balance;
    const std::int64_t price = fw::default_rules().cash.unlock_of(3)->price;
    create(c, 1, "Tester");
    // Kinyo cannot be created with a plain CharCreateReq: status 0 -> "Invalid character name."
    std::size_t boxes = c.ui_.size();
    create(c, 3, "Kinyo");
    CHECK(has_box(c, 6, boxes));
    CHECK(c.g_.chars[2].name.empty());
    CHECK_FALSE(w.profile().chars[2].has_value());

    // Create screen, index 2: CashRefreshGameClientReq + "Please wait." -> the Kinyo frame.
    c.g_.player.info.second_currency = 0;
    REQUIRE(fc::net::send_cash_refresh_game_client(c.net_, c.g_, c) == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(c.g_.cash.kinyo_frame_shown);
    CHECK(c.g_.player.info.second_currency == start);
    // The frame's purchase with a taken / an invalid name: boxes 7 / 6, nothing bought.
    boxes = c.ui_.size();
    REQUIRE(fc::net::send_kinyo_buy(c.net_, c.g_, c, "tester") == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(c.g_.cash.kinyo_status == fw::kGcBuyNameTaken);
    CHECK(has_box(c, 7, boxes));
    c.clock_.advance(4100);  // limiter slot 10 (the original reply resets it; 4 s anyway)
    REQUIRE(fc::net::send_kinyo_buy(c.net_, c.g_, c, "bad name") == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(c.g_.cash.kinyo_status == fw::kGcBuyBadName);
    CHECK(has_box(c, 6, boxes));
    CHECK(w.state_json()["cash"]["balance"] == start);
    // A good name: {1, 1, cash}, the frame closes, the character appears in slot 3.
    const std::size_t mark = c.received_.size();
    REQUIRE(fc::net::send_kinyo_buy(c.net_, c.g_, c, "Kinyo") == fc::net::SendResult::kSent);
    c.frame(2);
    CHECK(since(c.received_, mark) == std::vector<std::string>{"CashItemBuyGameClientReply", "CharCreateReply",
                                                               "CharCreateNotify", "UpdateAbilityNotify",
                                                               "ItemListNotify"});
    CHECK(c.g_.cash.kinyo_status == 1);
    CHECK(c.g_.cash.kinyo_billing == 1);
    CHECK_FALSE(c.g_.cash.kinyo_frame_shown);
    CHECK(c.g_.player.info.second_currency == start - price);
    CHECK(c.g_.chars[2].name == "Kinyo");
    CHECK(c.g_.chars[2].slot == 3);
    CHECK(char_of(w, 3).name == "Kinyo");
    CHECK(w.state_json()["cash"]["unlocked_avatars"] == nlohmann::json::array({3}));
    CHECK(w.state_json()["cash"]["balance"] == start - price);

    // Into the world as Kinyo: the KINYO cash shop sells the Renamer and the cash Lucky Box.
    select(c, "Kinyo");
    REQUIRE(cash_buy(c, 0x110017, 0) == fw::kCashBuyOk);  // Renamer, 1500
    REQUIRE(cash_buy(c, 0x11001A, 0) == fw::kCashBuyOk);  // Lucky Box, 1000
    REQUIRE(cash_buy(c, 0x11001A, 0) == fw::kCashBuyOk);

    // ---- Lucky box: start {token, key, 4, slot} -> {1, value}; finish {value ^ token}.
    int s_box = bag4_slot(c, 0x11001A);
    REQUIRE(s_box >= 0);
    std::size_t m2 = c.received_.size();
    REQUIRE(fc::net::send_lucky_box_start(c.net_, c.g_, c, 1234, 0x11001A, s_box) == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(since(c.received_, m2) == std::vector<std::string>{"LuckyBoxUsedStartReply"});
    CHECK(c.g_.cash.lucky_panel_shown);
    CHECK(c.g_.cash.lucky_box_anim == 1);
    CHECK(w.state_json()["cash"]["lucky_open"] == true);
    m2 = c.received_.size();
    REQUIRE(fc::net::send_lucky_box_finish(c.net_, c.g_, c) == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(since(c.received_, m2) == std::vector<std::string>{"UsedItemNotify", "LuckyBoxUsedFinishReply"});
    CHECK(c.g_.cash.bag_use_pending == 0);
    CHECK(c.g_.cash.lucky_box_anim == 2);
    const auto prize = c.g_.cash.lucky_prize;
    REQUIRE(prize.item_key != 0);
    REQUIRE(c.g_.cash.lucky_prize_container == 4);
    const auto& pz = c.g_.player.bags[4][static_cast<std::size_t>(c.g_.cash.lucky_prize_slot)];
    CHECK(pz.item_key == prize.item_key);
    CHECK_FALSE(c.g_.cash.lucky_prize_line.empty());
    const auto wp = char_of(w, 3).inventory.at(4, c.g_.cash.lucky_prize_slot);
    REQUIRE((wp && *wp));
    CHECK((*wp)->key == static_cast<std::uint32_t>(prize.item_key));
    CHECK((*wp)->count == pz.count);
    std::printf("lucky box prize: %06x x%d (%s)\n", static_cast<unsigned>(prize.item_key), pz.count,
                c.g_.cash.lucky_prize_line.c_str());
    // The second box with a wrong token: refused, the box stays.
    s_box = bag4_slot(c, 0x11001A);
    REQUIRE(s_box >= 0);
    REQUIRE(fc::net::send_lucky_box_start(c.net_, c.g_, c, 77, 0x11001A, s_box) == fc::net::SendResult::kSent);
    c.frame(1);
    c.g_.cash.lucky_token ^= 1;
    REQUIRE(fc::net::send_lucky_box_finish(c.net_, c.g_, c) == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(bag4_slot(c, 0x11001A) == s_box);
    CHECK(char_of(w, 3).inventory.at(4, s_box)->has_value());

    // ---- Rename: the Renamer opens the window; name check; change.
    const int s_ren = bag4_slot(c, 0x110017);
    REQUIRE(s_ren >= 0);
    fc::net::open_rename_window(c.g_, c, s_ren);
    REQUIRE(fc::net::send_char_name_check(c.net_, "Tester") == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(c.g_.cash.name_check_status == 2);  // taken
    c.clock_.advance(4100);  // limiter slot 7 (the reply resets slot 0x26A, A-W1-06)
    REQUIRE(fc::net::send_char_name_check(c.net_, "Renamed") == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(c.g_.cash.name_check_status == 1);
    // A wrong slot (the lucky box) -> 4 INVALID_ITEMID.
    c.g_.cash.rename_slot = s_box;
    REQUIRE(fc::net::send_char_change_name(c.net_, c.g_, "Renamed") == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(c.g_.cash.rename_status == 4);
    c.g_.cash.rename_slot = s_ren;
    c.clock_.advance(4100);  // limiter slot 8
    m2 = c.received_.size();
    REQUIRE(fc::net::send_char_change_name(c.net_, c.g_, "Renamed") == fc::net::SendResult::kSent);
    c.frame(1);
    CHECK(since(c.received_, m2) == std::vector<std::string>{"UsedItemNotify", "CharChangeNameReply"});
    CHECK(c.g_.cash.rename_status == 1);
    CHECK(has_box(c, 0xFE));
    CHECK(c.g_.chars[2].name == "Renamed");
    CHECK(c.g_.player.info.name == "Renamed");
    CHECK(c.renamed_ == std::vector<std::string>{"Renamed"});
    CHECK(char_of(w, 3).name == "Renamed");
    CHECK(bag4_slot(c, 0x110017) < 0);
    // ExpPower on for the persistence check below.
    REQUIRE(cash_buy(c, 0x110014, 0) == fw::kCashBuyOk);
    use(c, 0x110014, 4, bag4_slot(c, 0x110014));

    const auto seen = fc_.verify();
    CHECK(seen.at("CashRefreshGameClientReply") == 1);
    CHECK(seen.at("CashItemBuyGameClientReply") == 3);
    CHECK(seen.at("LuckyBoxUsedStartReply") == 2);
    CHECK(seen.at("LuckyBoxUsedFinishReply") == 2);
    CHECK(seen.at("CharNameCheckReply") == 2);
    CHECK(seen.at("CharChangeNameReply") == 2);
    CHECK(c.net_.game().stats().frames_bad_body == 0);
    CHECK(c.net_.game().stats().frames_skipped_unknown == 0);
  }

  // ---- Persistence: a new world on the same profile.json.
  {
    WorldService w(config_for(dir, &clock));
    std::string err;
    REQUIRE(w.load(err));
    const auto st = w.state_json();
    const std::int64_t start = fw::default_rules().cash.start_balance;
    const std::int64_t price = fw::default_rules().cash.unlock_of(3)->price;
    CHECK(w.profile().cash.balance == start - price - 1500 - 1000 - 1000 - 500);
    CHECK(w.profile().cash.unlocked(3));
    CHECK(char_of(w, 3).name == "Renamed");
    CHECK(char_of(w, 3).effects.active(fw::kUseExpBonus, clock));
    HeadlessClient c(w, &real_data());
    login_to_map(c);
    CHECK(c.g_.chars[2].name == "Renamed");
    select(c, "Renamed");
    // World entry: FunctionListNotify restores the +20% exp flag and its icon.
    CHECK(c.g_.exp_bonus == 1);
    CHECK(c.g_.cash.special.active[0] == 1);
    CHECK(c.g_.player.info.second_currency == w.profile().cash.balance);
    CHECK(w.state_json()["cash"]["exp_bonus"] == true);
  }
}

TEST_CASE("world.lucky_box_no_room", "[world]") {
  // A prize that cannot fit: LuckyBoxUsedStartReply 4 -> "Insufficient space in inventory." (0x81)
  // and the bag-4 use lock is freed.
  std::time_t clock = kT0;
  const fs::path dir = temp_profile("lucky_full");
  WorldConfig cfg = config_for(dir, &clock);
  cfg.rules.bag1 = 0;  // no clothes bag at all
  cfg.rules.cash.lucky_box = {fw::LuckyReward{0x010164, 1, 1, 0, false}};  // a hat -> bag 1
  WorldService w(std::move(cfg));
  std::string err;
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  login_to_map(c);
  create(c, 1, "Full");
  select(c, "Full");
  const auto g = w.cash().grant_item(0x110019, 1);  // the ping Lucky Box (use kind 0x11)
  REQUIRE(g.has_value());
  const std::size_t mark = c.received_.size();
  REQUIRE(fc::net::send_lucky_box_start(c.net_, c.g_, c, 5, 0x110019, g->first.slot) == fc::net::SendResult::kSent);
  CHECK(c.g_.cash.bag_use_pending == 1);
  c.frame(1);
  CHECK(since(c.received_, mark) == std::vector<std::string>{"LuckyBoxUsedStartReply"});
  CHECK(has_chat(c, 0x81));
  CHECK(c.g_.cash.bag_use_pending == 0);
  CHECK_FALSE(c.g_.cash.lucky_panel_shown);
  CHECK(w.state_json()["cash"]["lucky_open"] == false);
  // Sitting: the client does not even send it (GAMEIN 0x42).
  REQUIRE(fc::net::send_take_chair(c.net_, 0) == fc::net::SendResult::kSent);
  c.frame(1);
  REQUIRE(c.g_.fishing.seated);
  CHECK(fc::net::send_lucky_box_start(c.net_, c.g_, c, 5, 0x110019, g->first.slot) == fc::net::SendResult::kDropped);
  CHECK(has_chat(c, 0x42));
}

TEST_CASE("world.rental_equipment_expired_at_entry", "[world]") {
  // FIX8 (the user's session 2026-12-06): an equipped rental hook expired while the game was off.
  // The character list still carried it, so the client kept it in equipment slot 12; the world
  // removed it at entry and refused every seat with status 4, and the client's "Hook is not
  // ready" check (TakeChairReply 4 looks at slots 10..12) found nothing missing: no message at all.
  std::time_t clock = kT0;
  const fs::path dir = temp_profile("rental_entry");
  std::string err;
  {
    WorldService w(config_for(dir, &clock));
    REQUIRE(w.load(err));
    HeadlessClient c(w, &real_data());
    login_to_map(c);
    create(c, 1, "Renter");  // the starter kit wears the bronze hook 0x0C0001 in slot 12
    select(c, "Renter");
  }
  // The save: slot 12 becomes a rental hook that ran out 10 minutes after kT0.
  {
    std::ifstream in(dir / "profile.json");
    nlohmann::json j = nlohmann::json::parse(in);
    bool found = false;
    for (auto& it : j["characters"][0]["inventory"]) {
      if (it["container"] == fw::kEquipment && it["slot"] == fw::kEquipHook) {
        it["key"] = 0x0C0006;
        it["param_c"] = static_cast<std::uint32_t>(kT0 + 600);
        found = true;
      }
    }
    REQUIRE(found);
    std::ofstream out(dir / "profile.json", std::ios::trunc);
    out << j.dump(2);
  }
  clock = kT0 + 86400;  // a day later
  WorldService w(config_for(dir, &clock));
  REQUIRE(w.load(err));
  HeadlessClient c(w, &real_data());
  login_to_map(c);
  select(c, "Renter");
  c.frame(2);
  // The world took the hook off (UsedItemNotify container 5) and listed it as expired.
  CHECK(char_of(w, 1).inventory.equipment(fw::kEquipHook).has_value() == false);
  CHECK(c.g_.player.equipment[static_cast<std::size_t>(fw::kEquipHook)].item_key == 0);
  CHECK(std::count(c.received_.begin(), c.received_.end(), "ExpiredItemNotify") == 1);
  // A seat is refused with status 4, and now the client says which part is missing.
  const std::size_t lines = c.chat_lines_.size();
  REQUIRE(fc::net::send_take_chair(c.net_, 0) == fc::net::SendResult::kSent);
  c.frame(2);
  CHECK(c.g_.fishing.take_chair_status == 4);
  REQUIRE(c.chat_lines_.size() == lines + 1);
  CHECK(c.chat_lines_.back() == std::string(real_data().gamein.text(0x18)));  // "Hook is not ready"
}
