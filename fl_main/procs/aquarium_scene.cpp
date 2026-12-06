#include "fl_main/procs/aquarium_scene.h"

#include <algorithm>
#include <format>

#include "engine/assets/i3d.h"
#include "engine/assets/vfs.h"
#include "fl_data/item_manager.h"
#include "fl_network/handlers/aqua_state.h"
#include "fl_network/handlers/game_globals.h"

namespace fc {

std::string aqua_model_file(const std::string& mesh) {
  std::string s = mesh;
  const std::size_t u = s.find('_');
  if (u != std::string::npos && u + 1 < s.size()) s[u + 1] = 'A';
  return s;
}

// from ` ` (filled slots within the bag size) to the
// AddFish call.
std::vector<AquariumFish> aquarium_fish_list(const net::PlayerInfo& player, const net::AquaGlobals& aqua,
                                             const data::FishTable& fish, std::optional<float> max_length,
                                             bool* any_dead) {
  std::vector<AquariumFish> out;
  if (any_dead) *any_dead = false;
  // count the slots with a fish id among the first `capacity` slots.
  const int capacity = std::min<int>(player.aqua_fish_capacity, net::PlayerInfo::kBagItems);
  int count = 0;
  for (int i = 0; i < capacity; ++i) {
    if (player.aqua_fish[static_cast<std::size_t>(i)].fish_id != -1) ++count;
  }
  int slot = 0;
  for (int done = 0; done < count; ++done, ++slot) {
    while (slot < net::PlayerInfo::kBagItems && player.aqua_fish[static_cast<std::size_t>(slot)].fish_id == -1) ++slot;
    if (slot >= net::PlayerInfo::kBagItems) break;
    const net::FishEntry& bag = player.aqua_fish[static_cast<std::size_t>(slot)];
    if (max_length && bag.length_cm > *max_length) continue;  // exhibit filter (UI)
    const data::FishRecord* rec = fish.find(static_cast<std::uint16_t>(bag.fish_id));
    if (!rec) continue;  // the original indexes the table without a check
    AquariumFish f;
    f.slot = slot;
    f.model_file = aqua_model_file(rec->mesh);
    f.spec.fish_id = bag.fish_id;
    f.spec.length_cm = bag.length_cm;
    f.spec.type = aqua::aqua_type_from_code(rec->s5115);
    f.spec.zone = aqua::aqua_zone_from_code(rec->s5116);
    // three floats, the 4th dword is a stack leftover in the original (A-L1-05).
    f.spec.speeds = {rec->fl5117(), rec->fl5118(), rec->fl5119(), 0.0f};
    f.spec.dead = aqua.fish_stats[static_cast<std::size_t>(slot)].freshness <= 0.0f;
    if (f.spec.dead && any_dead) *any_dead = true;
    out.push_back(std::move(f));
  }
  return out;
}

bool aqua_model_box(const assets::Vfs& vfs, const std::string& model_file, aqua::Vec3& lo, aqua::Vec3& hi,
                    std::string& error) {
  std::vector<std::uint8_t> bytes;
  if (!vfs.read_loose("Models/Fishes/AquaFishes/" + model_file, bytes, error)) {
    error = std::format("{} - Create Fish FAILED! ({})", model_file, error);
    return false;
  }
  assets::i3d::Model model;
  assets::i3d::ParseOptions opt;
  opt.keep_texture_bytes = false;
  opt.decode_textures = false;
  if (!assets::i3d::parse_i3d(bytes, model, error, opt)) return false;
  bool any = false;
  for (const auto& mesh : model.meshes) {
    for (const auto& g : mesh.groups) {
      for (std::size_t i = 0; i + 2 < g.positions.size(); i += 3) {
        const aqua::Vec3 p{g.positions[i], g.positions[i + 1], g.positions[i + 2]};
        if (!any) {
          lo = hi = p;
          any = true;
          continue;
        }
        lo.x = std::min(lo.x, p.x), lo.y = std::min(lo.y, p.y), lo.z = std::min(lo.z, p.z);
        hi.x = std::max(hi.x, p.x), hi.y = std::max(hi.y, p.y), hi.z = std::max(hi.z, p.z);
      }
    }
  }
  if (!any) error = model_file + ": no vertices";
  return any;
}

bool load_aquarium_tank(const assets::Vfs& vfs, const std::string& aqu_name, aqua::AquaTank& tank,
                        aqua::AquTankFields* fields, std::string& error) {
  std::vector<std::uint8_t> bytes;
  if (!vfs.read(assets::ArchiveId::Aquarium, aqu_name, bytes, error)) return false;
  aqua::AquTankFields f;
  if (!aqua::read_aqu_tank(bytes, f, &error)) return false;
  if (!tank.init(f, &error)) return false;
  if (fields) *fields = std::move(f);
  return true;
}

}  // namespace fc
