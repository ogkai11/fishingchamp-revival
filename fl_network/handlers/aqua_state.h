// The client state the aquarium handlers write (FL_NETWORK TCPacketHandlers).
//
// GameGlobals-style: loose globals and the fields of the aquarium UI object of the original,
// gathered in one struct with the original address/offset of every member. The aquarium-fish
// bag itself (container 10, player info) is GameGlobals::player.aqua_fish; the seven
// per-fish aquarium values that follow it in the player info live here so
// game_globals.h stays untouched (phase L1a).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace fc::net {

// One 0x28-byte entry of the aquarium vectors (push_back, element dtor).
// returns: the key the Aqua*Req senders put on the wire.
struct AquaEntry {
  std::uint32_t key = 0;   // my list: AquaListNotify id; rankings/favourites: record +4
  std::int32_t v04 = 0;    // my list: tank item key (0xE0009 sorts first); rankings: score
  std::string name;        // aquarium name
  std::string name2;       // my list: ""; rankings/favourites: owner name
  std::uint32_t v20 = 0;   // my list: recommend count; rankings: wire field 3 or 4
  std::uint32_t v24 = 0;   // my list: water value, f32 bits; rankings: 0
};

// The per-fish aquarium values (player info, one 50-entry array each; writes all
// seven, only `food`). Meanings [I]: see docs/aquarium_rules.md.
struct AquaFishStats {
  float freshness = 0.0f;  // (record f18; <= 0 -> the fish floats dead)
  float f1c = 0.0f;        // (record f1c)
  std::uint32_t u20 = 0;   // (record u20)
  float food = 0.0f;       // (record f24; AquaFeedReply entries)
  std::uint32_t u28 = 0;   // (record u28, a byte on the wire)
  std::uint32_t u29 = 0;   // (record u29, a byte on the wire)
  std::uint32_t u2c = 0;   // (record u2c)
};

// UI refreshes the handlers trigger (FL_2DUI calls; recorded until the aquarium UI phase).
enum class AquaUiCall : std::uint8_t {
  kRecommendDone,     // on panel
  kFavouriteAdded,    // on panel
  kFavouritesRefresh, // on panel (batch delete finished)
  kUpgradeDone,       // on panel
  kStatusRefresh,     // (AquaStatusReply)
  kFeedRefresh,       // (AquaFeedReply)
  kWaterRefresh,      // (AquaReplaceWaterReply)
  kShowPage,
  kViewEnter,         // (AquaViewReply: show the visited aquarium)
};
struct AquaUiEvent {
  AquaUiCall call;
  int arg = 0;
};

// The aquarium UI object FLAquaControl, only the fields the handlers
// and the request senders use.
struct AquaUiState {
  bool waiting = false;                // a request is out (set by the senders' callers)
  std::uint16_t pending = 0;           // 100 = single favourite add; n = n deletes
  std::int32_t list_index = 0;         // selected entry of my_aquariums
  std::array<std::int16_t, 3> feed{};  // amounts of the 3 feed items
  std::uint8_t exhibit = 0;            // exhibit mode (fish shown up to the tank's size)
  std::uint32_t status_time = 0;       // timeGetTime of the last AquaStatusReq (10 min)
  std::uint32_t f4 = 0, f8 = 0;        // cleared by AquaStatusReply
  std::uint8_t any_dead = 0;           // set by the scene load when a fish is dead
  std::int16_t page = 0;               // open page (2 = water, 6 = feed)
  std::int32_t tank_item = 0;          // (AquaViewReply when pending == 100)
  std::uint32_t viewed_key = 0;        // (AquaViewReply when pending == 100)
  std::uint32_t recommend = 0;         // (Select/View reply recommend count)
  std::vector<AquaEntry> rankings;     // week top 5, total top 5, latest 12
};

struct AquaGlobals {
  std::vector<AquaEntry> my_aquariums;
  std::vector<AquaEntry> favourites;
  std::array<AquaFishStats, 50> fish_stats{};  // player info (50 slots)
  AquaUiState ui;
  std::vector<AquaUiEvent> events;       // not original: what the UI was asked to refresh
  // Counters for tests (not original).
  int status_records = 0;
};

}  // namespace fc::net
