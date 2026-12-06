// The fish part of the aquarium scene load (FLAquariumProc::LoadAquarium) and
// the tank set-up, headless (phase L1a). The render side (lights, objects, water, particles,
// lamps) waits for the aquarium render phase; the AQU file itself belongs to phase A6.
//
// For every filled slot of the aquarium-fish bag (player info) the original calls
// FLAquaFishMng::AddFish with
//   fish id, length, scale = length * 0.01, behaviour type (FISH letter),
//   height zone (FISH letter), & (three speeds and one more dword),
//   model "F000100_A.i3d" (FISH "F000100_H.i3d" with the letter after '_' set to 'A'),
//   dead = freshness <= 0 (which also sets the UI flag).
// In exhibit mode (UI) a fish longer than the tank item's stat of the item
// is left out.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "fl_objects/aqua/aqua_fish_mng.h"
#include "fl_objects/aqua/aqua_tank.h"

namespace fc::assets {
class Vfs;
}
namespace fc::data {
struct FishTable;
}
namespace fc::net {
struct PlayerInfo;
struct AquaGlobals;
}  // namespace fc::net

namespace fc {

struct AquariumFish {
  int slot = 0;                 // bag slot
  std::string model_file;       // "F000100_A.i3d" under Models\Fishes\AquaFishes
  aqua::AquaFish::Spec spec;    // box not set (aqua_model_box)
};

// "F000100_H.i3d" -> "F000100_A.i3d" (strchr('_'), next char = 'A').
std::string aqua_model_file(const std::string& mesh);

// fish loop. `max_length` is the exhibit filter (nullopt outside exhibit mode).
// Sets *any_dead when a dead fish was listed (UI).
std::vector<AquariumFish> aquarium_fish_list(const net::PlayerInfo& player, const net::AquaGlobals& aqua,
                                             const data::FishTable& fish, std::optional<float> max_length,
                                             bool* any_dead);

// The local mesh box of an aquarium fish model ("%s\AquaFishes\%s", the
// engine's bound box over the mesh vertices, A-L1-06).
bool aqua_model_box(const assets::Vfs& vfs, const std::string& model_file, aqua::Vec3& lo, aqua::Vec3& hi,
                    std::string& error);

// An AQU scene of Aquarium.IGD ("AQ_A01_01.AQU") read into the tank (order).
bool load_aquarium_tank(const assets::Vfs& vfs, const std::string& aqu_name, aqua::AquaTank& tank,
                        aqua::AquTankFields* fields, std::string& error);

}  // namespace fc
