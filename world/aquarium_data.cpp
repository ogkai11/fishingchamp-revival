#include "world/aquarium_data.h"

#include <stdexcept>

#include "engine/core/text.h"
#include "world/catch_map.h"

namespace fc::world {

using nlohmann::json;

json AquaFish::to_json() const {
  return json{{"uid", uid},           {"fish_id", fish_id},     {"length_cm", length_cm},
              {"caught_time", caught_time}, {"map", caught_map}, {"freshness", freshness},
              {"food", food},         {"exhibited", exhibited}};
}

AquaFish AquaFish::from_json(const json& j) {
  AquaFish f;
  f.uid = j.value("uid", 0u);
  f.fish_id = j.at("fish_id").get<std::uint32_t>();
  f.length_cm = j.value("length_cm", 0.0f);
  f.caught_time = j.value("caught_time", 0u);
  f.caught_map = catch_map_from_json(j);  // L11 (A-L11-01)
  f.freshness = j.value("freshness", 0.0);
  f.food = j.value("food", 0.0);
  f.exhibited = j.value("exhibited", 0u);
  return f;
}

int Tank::fish_count() const {
  int n = 0;
  for (const auto& f : fish) n += f ? 1 : 0;
  return n;
}

int Tank::living_count() const {
  int n = 0;
  for (const auto& f : fish) n += (f && f->alive()) ? 1 : 0;
  return n;
}

json Tank::to_json() const {
  json fj = json::array();
  for (std::size_t s = 0; s < fish.size(); ++s) {
    if (!fish[s]) continue;
    json e = fish[s]->to_json();
    e["slot"] = s;
    fj.push_back(std::move(e));
  }
  return json{{"key", key},
              {"tank_item", tank_item},
              {"name", text::cp949_to_utf8(name)},  // the file is UTF-8; the game keeps cp949
              {"water", water},
              {"created", created},
              {"updated", updated},
              {"recommends", recommends},
              {"week_recommends", week_recommends},
              {"week", week},
              {"fish", fj}};
}

Tank Tank::from_json(const json& j) {
  Tank t;
  t.key = j.at("key").get<std::uint32_t>();
  t.tank_item = j.at("tank_item").get<std::uint32_t>();
  t.name = text::utf8_to_cp949(j.value("name", std::string()));
  t.water = j.value("water", 0.0);
  t.created = j.value("created", 0u);
  t.updated = j.value("updated", 0u);
  t.recommends = j.value("recommends", 0u);
  t.week_recommends = j.value("week_recommends", 0u);
  t.week = j.value("week", std::int64_t{-1});
  for (const json& fj : j.value("fish", json::array())) {
    const int s = fj.at("slot").get<int>();
    if (s < 0 || s >= kAquaFishRecords) throw std::runtime_error("aquarium fish slot out of range");
    if (t.fish[static_cast<std::size_t>(s)]) throw std::runtime_error("two aquarium fish in one slot");
    t.fish[static_cast<std::size_t>(s)] = AquaFish::from_json(fj);
  }
  return t;
}

Tank* AquariumData::find(std::uint32_t key) {
  for (Tank& t : tanks) {
    if (t.key == key) return &t;
  }
  return nullptr;
}

const Tank* AquariumData::find(std::uint32_t key) const {
  return const_cast<AquariumData*>(this)->find(key);
}

json AquariumData::to_json() const {
  json tj = json::array();
  for (const Tank& t : tanks) tj.push_back(t.to_json());
  json rj = json::array();
  for (const auto& r : recommended) rj.push_back(json{{"key", r.key}, {"day", r.day}});
  return json{{"tanks", tj}, {"next_number", next_number}, {"favourites", favourites}, {"recommended", rj}};
}

bool AquariumData::from_json(const json& j, AquariumData& out, std::string& error) {
  try {
    AquariumData a;
    for (const json& tj : j.value("tanks", json::array())) {
      Tank t = Tank::from_json(tj);
      if (a.find(t.key)) throw std::runtime_error("two aquariums with key " + std::to_string(t.key));
      a.tanks.push_back(std::move(t));
    }
    a.next_number = j.value("next_number", 1u);
    a.favourites = j.value("favourites", std::vector<std::uint32_t>{});
    for (const json& rj : j.value("recommended", json::array())) {
      a.recommended.push_back(AquaRecommendGiven{rj.at("key").get<std::uint32_t>(), rj.at("day").get<std::int64_t>()});
    }
    out = std::move(a);
    return true;
  } catch (const std::exception& e) {
    error = std::string("aquarium: ") + e.what();
    return false;
  }
}

}  // namespace fc::world
