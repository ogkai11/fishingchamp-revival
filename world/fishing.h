// The server half of the fishing loop (phase W4): seats, ready, cast, bite scheduler, strike,
// fight result, rewards and the catalog, for the one local player.
//
//   TakeChairReq -> TakeChairReply {1 | 0 | 4} (client)
//   FishingReadyReq-> FishingReadyNotify {object id} | ErrorNotify{0} (client)
//   ThrowCorkReq -> ThrowCorkReply {1 | 0}, bite scheduled (client)
//   FightingMotionTrade 8..11 (the cast clip) -> the cork's flight time (FIX7)
//   (tick)         -> BiteFishNotify {object id, 0, fish id, length cm} when the cork has landed
//                     (cast clip flight) and the wait after the landing is over
//   StrikeFishTrade flag 1 -> StrikeFishReply (fight parameters) (client)
//   StrikeFishTrade flag 0 -> nothing (the client went back to S2 itself, case 0x12)
//   FightingFinishReq 1 -> FightingFinishReply {1, keep-net record}, UpdateGoldNotify,
//                          UpdateExpNotify, LevelUpNotify per level crossed
//   FightingFinishReq 0 -> FightingFinishReply {2}                  (lost panel 0x2082150)
//   RiseChairReq -> RiseChairNotify {object id, 0} (client)
//   CatalogUpdateReq -> CatalogUpdateReply {1 | 0} (client)
//
// Rules: docs/server_rules.md §7; numbers: data/world_rules.json "fishing"/"progression".
#pragma once

#include <array>
#include <cstdint>
#include <ctime>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "fl_network/generated/messages.h"
#include "world/fishing_rules.h"
#include "world/profile.h"
#include "world/progression.h"

namespace fc::assets {
class Vfs;
}

namespace fc::world {

struct WorldRules;

// A fishing seat of a map: a chair object (flag 0x1), numbered in object order A4b,
// Position = chair matrix translation.
struct SeatInfo {
  int seat = 0;
  float x = 0, y = 0, z = 0;
};
// The chairs of map `index` (0..10); nullopt when the map data is not available (then any seat
// below FishingRules::fallback_seat_count is accepted, without a cast-distance check).
using SeatSource = std::function<std::optional<std::vector<SeatInfo>>(int map_index)>;
// Seats from the real maps: Models\Map\<file > parsed by engine/assets/flm (A4b
// chairs). nullopt for a map that cannot be read. The VFS must outlive the source.
SeatSource flm_seat_source(const assets::Vfs& vfs);

// FIX7: seconds from ThrowCorkReply until the client sets "cork landed" (FishingCore):
// the cast clip (motion 8 PC001, 9 PC002, 10 PC003, 11 PC004 boss) plays from its first frame at 30
// frames per second and the cork lands at the frame of table [body][style]
// `body` = CHARACTER id 1..4 (C01..C04_0001.i3d, CharacterRecord::slot); motion 0 =
// not known yet (the longest of PC001 / PC002 for that body, so a bite never comes early).
double cast_flight_s(int body, int motion);

// FIX7 (A-FIX7-01): the wait between the cork landing and the bite. `u` in [0, 1] is the cast's
// draw (BiteDecision::delay_s inside bite_delay_s); a bait that attracts the bitten species
// (bait_rules, multiplier > 1) shortens the wait, and so does a species that makes up much of
// the pool (`share` = its effective weight / the pool's). Always inside bite_delay_s.
double bite_wait_s(const FishingRules& r, double u, bool bait_matched, double share);

// What the character has equipped for fishing (equip slot 8 rod with durability, 10 bait with a
// count, 11 float, 12 hook; docs/server_rules.md §5.1). The world service uses InventoryGear over
// W3's inventory; StarterGear (full kit, endless bait) serves the rule tests (A-W4-10).
struct GearState {
  bool rod = false, bait = false, float_ = false, hook = false;
  int rod_durability = 0;
  int bait_count = 0;          // < 0 = unlimited
  std::int32_t bait_code = 0;  // ITEM code of the equipped bait (0 = none / no bait rules)
  bool complete() const { return rod && bait && float_ && hook; }
};
class FishingGear {
 public:
  virtual ~FishingGear() = default;
  virtual GearState gear(const CharacterRecord& c) const = 0;
  virtual void consume_bait(CharacterRecord& c) = 0;  // one bait per accepted cast (A-W4-10)
  virtual void on_catch(CharacterRecord& c) { (void)c; }  // durability loss etc. (W3/G6w)
};
// Every character fishes with a full kit and endless bait of `bait_code` (A-W4-10).
class StarterGear final : public FishingGear {
 public:
  explicit StarterGear(std::int32_t bait_code = 0) : bait_code_(bait_code) {}
  GearState gear(const CharacterRecord&) const override {
    return GearState{true, true, true, true, 1, -1, bait_code_};
  }
  void consume_bait(CharacterRecord&) override { ++consumed_; }
  int consumed() const { return consumed_; }

 private:
  std::int32_t bait_code_;
  int consumed_ = 0;
};

// The character's equipped items (W3 Inventory, container 5). consume_bait takes one from
// equip slot 10 and tells the client with UsedItemNotify {0, 5, 10, uid, key, count} (handler
// status != 0 clears the record when the last one is used).
class InventoryGear final : public FishingGear {
 public:
  explicit InventoryGear(std::function<void(const net::Message&)> send) : send_(std::move(send)) {}
  GearState gear(const CharacterRecord& c) const override;
  void consume_bait(CharacterRecord& c) override;

 private:
  std::function<void(const net::Message&)> send_;
};

// How the fishing service reaches the rest of the world service.
struct FishingHost {
  std::function<CharacterRecord*()> character;            // the selected character (null = none)
  std::function<void(const net::Message&)> send;          // on the game connection
  std::function<void()> save;                             // profile.json
  std::function<std::time_t()> now;                       // server clock (rules time mode)
  // W3 (world_items.cpp): 0 or the GAMEIN id of the reason a cast is refused (kit, rod
  // durability, keep-net full); a fish into the keep-net (slot or -1 when full); rod wear.
  std::function<int()> check_cast;
  std::function<int(std::uint32_t fish_id, float length_cm, std::uint32_t time, std::int32_t caught_map)> add_fish;
  std::function<void(int amount)> wear_rod;
  // G4b (A-G4B-01): the worn rod's durability now (-1 = no rod); decides status 0 / 2 of a lost fight.
  std::function<int()> rod_durability;
};

class FishingService {
 public:
  enum class Phase { kIdle, kWaiting, kBite, kFight };

  FishingService(const WorldRules& rules, SpeciesTable species, SeatSource seats, std::uint64_t seed,
                 FishingHost host);

  // The gear the rules see (WorldService installs InventoryGear; nullptr = StarterGear again).
  void set_gear(FishingGear* gear) { gear_ = gear ? gear : &starter_; }
  const StarterGear& starter_gear() const { return starter_; }

  bool available() const { return !species_.empty() && rules_fishing().enabled; }
  const SpeciesTable& species() const { return species_; }
  const FishingRules& rules_fishing() const;
  const ProgressionRules& rules_progression() const;

  void enter_zone(int map, std::int32_t object_id);
  void leave_zone();
  void tick(float dt);

  // Requests (the world service checks the connection first).
  void on_take_chair(const net::msg::TakeChairReq& m);
  void on_rise_chair();
  void on_fishing_ready();
  void on_throw_cork(const net::msg::ThrowCorkReq& m);
  // FightingMotionTrade from the player's client: 8..11 (the cast clip, sent right after
  // ThrowCorkReply) fix the cork's flight time of the running cast (FIX7).
  void on_motion(int motion);
  void on_strike(const net::msg::StrikeFishTrade& m);
  void on_fighting_finish(const net::msg::FightingFinishReq& m);
  void on_catalog_update(const net::msg::CatalogUpdateReq& m);

  // World-entry push: the registered catalog (the keep-net goes out with W3's FishListNotify).
  net::msg::CatalogListNotify catalog_list(const CharacterRecord& c) const;

  // Hour of the server clock as h + m/60 (+ s/3600), or the override (tests).
  float hour_now() const;
  void set_hour_override(std::optional<float> hour) { hour_override_ = hour; }
  // The exp-bonus flag the client also keeps (ItemUse case 5). Set by item use (G6w).
  void set_exp_bonus(bool on) { exp_bonus_ = on; }

  Phase phase() const { return s_.phase; }
  int seat() const { return s_.seat; }
  const std::optional<BiteDecision>& pending_bite() const { return s_.bite; }
  // FIX7: the running cast's timing: the cork's flight (ThrowCorkReply -> landing), the wait after
  // the landing, and the time since ThrowCorkReply. The bite goes out at flight + wait.
  double pending_flight_s() const { return s_.flight_s; }
  double pending_wait_s() const { return s_.wait_s; }
  double since_cast_s() const { return s_.since_cast_s; }
  // /fishing for `expect world` and tests.
  nlohmann::json state_json() const;
  // Seats of a map as the service sees them (loaded once per map).
  const std::optional<std::vector<SeatInfo>>& seats_of(int map);
  // L6: the seat registry is shared with the NPC fishers (world/bots.*): who holds a seat
  // (0 = free), and claim/release for another object id than the player's.
  std::int32_t seat_holder(int map, int seat) const;
  bool claim_seat(int map, int seat, std::int32_t object_id);  // false when someone else holds it
  void release_seat(int map, int seat, std::int32_t object_id);
  std::int32_t object_id() const { return s_.object_id; }
  int map() const { return s_.map; }

 private:
  struct Session {
    int map = -1;
    std::int32_t object_id = 0;
    int seat = -1;
    bool ready = false;
    Phase phase = Phase::kIdle;
    double timer = 0;               // seconds until the bite (kWaiting) / the bite expires (kBite)
    double flight_s = 0;            // FIX7: ThrowCorkReply -> the cork lands (cast clip)
    double wait_s = 0;              // FIX7: the cork lands -> BiteFishNotify (A-FIX7-01)
    double since_cast_s = 0;        // FIX7: world tick time since ThrowCorkReply
    int body = 0;                   // FIX7: CHARACTER id of the caster (cast clip flight)
    bool cast_motion_seen = false;  // FIX7: FightingMotionTrade 8..11 received for this cast
    float cast_x = 0, cast_z = 0;
    std::optional<BiteDecision> bite;
    FightParams fight;
    int level_at_bite = 1;
    double fight_s = 0;             // FIX4: StrikeFishReply -> FightingFinishReq, world tick time (log)
  };

  void send(const net::Message& m) const;
  void regen_hp(float dt);
  void reset_cast();
  void free_seat();
  int keep_net_capacity() const;

  const WorldRules& rules_;
  SpeciesTable species_;
  SeatSource seat_source_;
  std::map<int, std::optional<std::vector<SeatInfo>>> seat_cache_;
  std::array<std::map<int, std::int32_t>, kFishingMaps> occupied_{};  // seat -> object id
  WorldRng rng_;
  FishingHost host_;
  StarterGear starter_;
  FishingGear* gear_ = &starter_;
  Session s_;
  std::optional<float> hour_override_;
  bool exp_bonus_ = false;
  double hp_regen_t_ = 0;  // FIX5: avatar
};

}  // namespace fc::world
