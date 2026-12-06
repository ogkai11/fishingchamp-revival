#include "world/fishing_progress.h"

#include "world/catch_map.h"


namespace fc::world {

using nlohmann::json;

namespace {

json fish_json(const BestFish& f) {
  return json{{"fish_id", f.fish_id}, {"length_cm", f.length_cm}, {"caught_time", f.caught_time}};
}

BestFish fish_from(const json& j) {
  BestFish f;
  f.fish_id = j.at("fish_id").get<std::uint32_t>();
  f.length_cm = j.value("length_cm", 0.0f);
  f.caught_time = j.value("caught_time", 0u);
  return f;
}

}  // namespace

json FishingProgress::to_json() const {
  json cat = json::array();
  for (const auto& [id, e] : catalog) {
    cat.push_back(json{{"fish_id", e.fish_id}, {"length_cm", e.length_cm}, {"time", e.time}, {"map", e.caught_map}});
  }
  json sp = json::object();
  for (const auto& [id, s] : species) {
    sp[std::to_string(id)] = json{{"first_caught", s.first_caught},
                                  {"count", s.count},
                                  {"best_length_cm", s.best_length_cm},
                                  {"best_time", s.best_time}};
  }
  json j{{"catalog", cat},          {"species", sp},
         {"catches", catches},       {"fights_lost", fights_lost},
         {"strikes_missed", strikes_missed}};
  j["best_fish"] = best_fish ? fish_json(*best_fish) : json(nullptr);
  return j;
}

bool FishingProgress::from_json(const json& j, FishingProgress& out, std::string& error) {
  try {
    FishingProgress p;
    if (j.contains("catalog")) {
      for (const json& e : j.at("catalog")) {
        CatalogEntry c;
        c.fish_id = e.at("fish_id").get<std::uint32_t>();
        c.length_cm = e.value("length_cm", 0.0f);
        c.time = e.value("time", 0u);
        c.caught_map = catch_map_from_json(e);  // L11 (A-L11-01)
        p.catalog[c.fish_id] = c;
      }
    }
    if (j.contains("species")) {
      for (const auto& [k, v] : j.at("species").items()) {
        SpeciesRecord s;
        s.first_caught = v.value("first_caught", 0u);
        s.count = v.value("count", 0u);
        s.best_length_cm = v.value("best_length_cm", 0.0f);
        s.best_time = v.value("best_time", 0u);
        p.species[static_cast<std::uint32_t>(std::stoul(k))] = s;
      }
    }
    if (j.contains("best_fish") && !j.at("best_fish").is_null()) p.best_fish = fish_from(j.at("best_fish"));
    p.catches = j.value("catches", 0u);
    p.fights_lost = j.value("fights_lost", 0u);
    p.strikes_missed = j.value("strikes_missed", 0u);
    out = std::move(p);
    return true;
  } catch (const std::exception& e) {
    error = std::string("fishing: ") + e.what();
    return false;
  }
}

}  // namespace fc::world
