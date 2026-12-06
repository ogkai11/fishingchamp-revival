#include "tables.h"

#include <format>
#include <iostream>
#include <nlohmann/json.hpp>

#include "engine/assets/igd.h"
#include "engine/assets/vfs.h"
#include "engine/core/text.h"
#include "fl_data/cash_shop.h"
#include "fl_data/fighting_data.h"
#include "fl_data/item_manager.h"
#include "fl_data/quest_data.h"
#include "fl_data/shop.h"
#include "fl_data/sound_log.h"
#include "fl_data/str_data.h"
#include "fl_data/txt_data.h"

namespace fc::dump {

namespace {

using json = nlohmann::json;
using fc::data::LoadLog;

std::string u8(const std::string& cp949) { return fc::text::cp949_to_utf8(cp949); }

json strings(const std::vector<std::string>& v) {
  json a = json::array();
  for (const auto& s : v) a.push_back(u8(s));
  return a;
}

std::string strip_fob(std::string name) {
  name = fc::assets::igd_upper(name);
  if (name.ends_with(".FOB") || name.ends_with(".TXT")) name.resize(name.size() - 4);
  return name;
}

json key_json(const std::array<std::uint8_t, 3>& k) { return json::array({k[0], k[1], k[2]}); }

int finish(bool ok, json out, const LoadLog& log) {
  out["log"] = log.lines;
  out["errors"] = log.errors;
  std::cout << out.dump() << "\n";
  if (!ok) {
    for (const auto& e : log.errors) std::cerr << "fc_dump: " << e << "\n";
  }
  return ok ? 0 : 1;
}

json character_json(const fc::data::CharacterTable& t) {
  json chars = json::array(), parts = json::array();
  for (const auto& c : t.characters) {
    chars.push_back({{"id", c.id}, {"code", u8(c.code)}, {"body", u8(c.body)}, {"icon", u8(c.icon)},
                     {"head", u8(c.head)}, {"top", u8(c.top)}, {"bottom", u8(c.bottom)},
                     {"gloves", u8(c.gloves)}, {"shoes", u8(c.shoes)}, {"desc", u8(c.desc)}});
  }
  for (const auto& p : t.parts) {
    parts.push_back({{"id", p.id}, {"name", u8(p.name)}, {"value", p.value()},
                     {"value_bits", p.value_bits}, {"image", u8(p.image)}});
  }
  return {{"table", "CHARACTER"}, {"declared_count", t.declared_count},
          {"declared_part_count", t.declared_part_count}, {"characters", chars}, {"parts", parts}};
}

json fish_json(const fc::data::FishTable& t) {
  json rows = json::array();
  for (const auto& f : t.records) {
    json r = {{"id", f.id}, {"enabled", f.enabled}, {"f5103", f.f5103}, {"name", u8(f.name)},
              {"f510c", f.f510c}, {"f510d", f.f510d}, {"f5111", f.f5111}, {"f5112", f.f5112},
              {"s5115", u8(f.s5115)}, {"s5116", u8(f.s5116)}, {"model_code", u8(f.model_code)},
              {"image", u8(f.image)}, {"mesh", u8(f.mesh)}, {"texture", u8(f.texture)},
              {"s511e", u8(f.s511e)}};
    const std::pair<const char*, std::uint32_t> dws[] = {
        {"5105", f.f5105}, {"5106", f.f5106}, {"5107", f.f5107}, {"5108", f.f5108},
        {"5109", f.f5109}, {"510a", f.f510a}, {"510b", f.f510b}, {"5110", f.f5110},
        {"5113", f.f5113}, {"5114", f.f5114}, {"5117", f.f5117}, {"5118", f.f5118},
        {"5119", f.f5119}};
    for (const auto& [n, bits] : dws) {
      r[std::string("fl") + n] = fc::data::bits_to_float(bits);
      r[std::string("f") + n + "_bits"] = bits;
    }
    rows.push_back(r);
  }
  return {{"table", "FISH"}, {"declared_count", t.declared_count},
          {"enabled_count", t.enabled_count}, {"records", rows}};
}

json item_json(const fc::data::ItemTable& t) {
  json rows = json::array();
  for (const auto& it : t.records) {
    rows.push_back({{"index", it.index}, {"key", key_json(it.key)}, {"code", it.code},
                    {"name", u8(it.name)}, {"kind", it.kind}, {"v4c", it.v4c}, {"v50", it.v50},
                    {"v54", it.v54}, {"v58", it.v58}, {"v5c", it.v5c}, {"w60", it.w60},
                    {"w62", it.w62}, {"v64", it.v64}, {"b68", it.b68}, {"v6c", it.v6c},
                    {"v70", it.v70}, {"v74", it.v74}, {"v78", it.v78}, {"model", u8(it.model)},
                    {"s9c", u8(it.s9c)}, {"texture", u8(it.texture)}, {"icon", u8(it.icon)},
                    {"desc", u8(it.desc)}});
  }
  return {{"table", "ITEM"}, {"magic", t.magic}, {"declared_count", t.declared_count},
          {"records", rows}};
}

json effect_json(const fc::data::EffectTable& t) {
  json rows = json::array();
  for (const auto& e : t.records) {
    rows.push_back({{"a", e.a}, {"group", e.group}, {"name", u8(e.name)}, {"file", u8(e.file)},
                    {"w", json::array({e.w44, e.w46, e.w48})}, {"disk_w4a", e.disk_w4a}});
  }
  return {{"table", "EFFECT"}, {"magic", t.magic}, {"declared_count", t.declared_count},
          {"records", rows}};
}

json cork_json(const fc::data::CorkTable& t) {
  return {{"table", "CORK"}, {"magic", t.magic}, {"records", t.records}, {"pairs", t.pairs},
          {"singles", t.singles}};
}

json shop_record_json(const fc::data::ShopRecord& r) {
  return {{"category", r.category}, {"map_index", r.map_index}, {"slot", r.slot},
          {"key", key_json(r.key)}, {"name", u8(r.name)}, {"d4c", r.d4c},
          {"item_key", r.item_key}, {"b54", r.b54}};
}

int zone_of(const std::string& prefix) {
  if (prefix == "EORI") return 0;
  if (prefix == "SOMI") return 1;
  if (prefix == "KINYO") return 2;
  if (prefix == "SENA") return 3;
  if (prefix == "AQUA") return 7;
  return -1;
}

bool mount(const std::filesystem::path& game, fc::assets::Vfs& vfs) {
  std::string error;
  if (!vfs.mount(game, error)) {
    std::cerr << "fc_dump: mount " << fc::text::wide_to_utf8(game.wstring()) << ": " << error << "\n";
    return false;
  }
  return true;
}

}  // namespace

int fob_cmd(const std::filesystem::path& game, const std::string& raw_name, int map_index) {
  const std::string name = strip_fob(raw_name);
  fc::assets::Vfs vfs;
  if (!mount(game, vfs)) return 1;
  LoadLog log;
  fc::assets::IgdStream s;
  auto open = [&](const std::string& file) {
    return fc::data::open_ngr(vfs, file.c_str(), s, log, "fc_dump");
  };
  if (name == "CHARACTER") {
    fc::data::CharacterTable t;
    const bool ok = open("CHARACTER.FOB") && fc::data::load_character_fob(std::move(s), t, log);
    return finish(ok, character_json(t), log);
  }
  if (name == "FISH") {
    fc::data::FishTable t;
    const bool ok = open("FISH.FOB") && fc::data::load_fish_fob(std::move(s), t, log);
    return finish(ok, fish_json(t), log);
  }
  if (name == "ITEM") {
    fc::data::ItemTable t;
    const bool ok = open("ITEM.FOB") && fc::data::load_item_fob(std::move(s), t, log);
    return finish(ok, item_json(t), log);
  }
  if (name == "EFFECT") {
    fc::data::EffectTable t;
    const bool ok = open("EFFECT.FOB") && fc::data::load_effect_fob(std::move(s), t, log);
    return finish(ok, effect_json(t), log);
  }
  if (name == "CORK") {
    fc::data::CorkTable t;
    const bool ok = open("CORK.FOB") && fc::data::load_cork_fob(std::move(s), t, log);
    return finish(ok, cork_json(t), log);
  }
  if (name.ends_with("CASHSHOP")) {
    const int zone = zone_of(name.substr(0, name.size() - 8));
    if (zone < 0 || zone > 3) return 2;
    fc::data::CashShop c;
    const bool ok = fc::data::load_cash_shop(vfs, zone, c, log);
    json rows = json::array();
    for (const auto& r : c.records) {
      rows.push_back({{"tab", r.tab}, {"row", r.row}, {"column", r.column},
                      {"slot_index", r.slot_index()}, {"key", key_json(r.key)}, {"v10", r.v10},
                      {"v14", r.v14}, {"v18", r.v18}, {"v1c", r.v1c}, {"v20", r.v20},
                      {"b24", r.b24}, {"text25", u8(r.text25)}, {"disk_name28", u8(r.disk_name28)}});
    }
    return finish(ok, {{"table", name}, {"zone", zone}, {"magic", c.magic}, {"count", c.count},
                       {"out_of_grid", c.out_of_grid}, {"records", rows}}, log);
  }
  if (name.ends_with("SHOP")) {
    const int zone = zone_of(name.substr(0, name.size() - 4));
    if (zone < 0) return 2;
    fc::data::ShopFile f;
    fc::data::ShopLists l;
    const bool ok = fc::data::load_shop(vfs, zone, map_index, f, l, log);
    json rows = json::array();
    for (const auto& r : f.records) rows.push_back(shop_record_json(r));
    json lists = json::array();
    for (const auto& list : l.lists) {
      json a = json::array();
      for (const auto& e : list) a.push_back(e ? shop_record_json(*e) : json(nullptr));
      lists.push_back(a);
    }
    return finish(ok, {{"table", name}, {"zone", zone}, {"magic", f.magic}, {"count", f.count},
                       {"counts", f.counts}, {"records", rows}, {"map_index", map_index},
                       {"lists", lists}, {"placed", l.placed}, {"dropped", l.dropped}}, log);
  }
  std::cerr << "fc_dump: unknown FOB table '" << raw_name << "'\n";
  return 2;
}

int txt_cmd(const std::filesystem::path& game, const std::string& raw_name) {
  const std::string name = strip_fob(raw_name);
  fc::assets::Vfs vfs;
  if (!mount(game, vfs)) return 1;
  LoadLog log;
  if (name == "GAMEINMESSAGE" || name == "GUIDEMESSAGE") {
    fc::data::MessageTable t;
    const bool ok = name == "GAMEINMESSAGE" ? fc::data::load_gamein_message(vfs, t, log)
                                            : fc::data::load_guide_message(vfs, t, log);
    json a = json::array();
    for (std::size_t i = 0; i < t.size(); ++i) a.push_back(u8(std::string(t.text(i))));
    return finish(ok, {{"table", name}, {"count", t.size()}, {"messages", a}}, log);
  }
  if (name == "FISHMENU") {
    fc::data::FishMenu m;
    const bool ok = fc::data::load_fish_menu(vfs, m, log);
    json rows = json::array();
    for (const auto& r : m.rows) {
      rows.push_back({{"fish_id", r.fish_id}, {"name", u8(r.name)},
                      {"classification", u8(r.classification)}, {"max_size", u8(r.max_size)},
                      {"habitat", u8(r.habitat)}, {"prey", u8(r.prey)}});
    }
    return finish(ok, {{"table", name}, {"header", u8(m.header)}, {"rows", rows}}, log);
  }
  if (name == "TXTDATA" || name == "STRINGDATA") {
    fc::data::TxtData t;
    fc::data::StringData s;
    const bool ok = fc::data::load_txt_data(vfs, t, s, log);
    json lists = json::object();
    for (int i = 0; i < fc::data::kTxtListCount; ++i) {
      lists[fc::data::kTxtListName[i]] = strings(t.lists[i]);
    }
    return finish(ok, {{"table", name}, {"lists", lists}, {"stringdata", strings(s.entries)}}, log);
  }
  if (name == "FILTERINGMESSAGE") {
    fc::data::FilteringMessage f;
    const bool ok = fc::data::load_filtering_message(vfs, f, log);
    return finish(ok, {{"table", name}, {"entries", strings(f.entries)}}, log);
  }
  if (name == "QUESTDATA" || name == "REWARDATA" || name == "SPEECHDATA") {
    fc::data::QuestData q;
    const bool ok = fc::data::load_quest_data(vfs, q, log);
    json quests = json::array(), rewards = json::array(), speech = json::array();
    for (const auto& r : q.quests) {
      quests.push_back({{"number", r.number}, {"name", u8(r.name)}, {"req_level", r.req_level},
                        {"req_grade", r.req_grade}, {"map", r.map}, {"time_limit", r.time_limit},
                        {"reward", r.reward}, {"request_fish", r.request_fish},
                        {"request_size", r.request_size}, {"quantity", r.quantity},
                        {"request_item1", r.request_item1}, {"request_item2", r.request_item2}});
    }
    for (const auto& r : q.rewards) {
      rewards.push_back({{"number", r.number}, {"image", u8(r.image)}, {"text", u8(r.text)}});
    }
    for (const auto& r : q.speech) {
      speech.push_back({{"quest", r.quest}, {"number", r.number}, {"type", r.type},
                        {"speech", u8(r.speech)}});
    }
    return finish(ok, {{"table", name}, {"quests", quests}, {"rewards", rewards},
                       {"speech", speech}}, log);
  }
  if (name == "FIGHTINGDATA") {
    fc::data::FightingData f;
    const bool ok = fc::data::load_fighting_data(vfs, f, log);
    json values = json::object();
    const auto v = f.values();
    for (std::size_t i = 0; i < v.size(); ++i) values[fc::data::kFightingColumns[i]] = v[i];
    return finish(ok, {{"table", name}, {"header", u8(f.header)}, {"values", values}}, log);
  }
  if (name == "SOUNDLOG") {
    fc::data::SoundLog s;
    const bool ok = fc::data::load_sound_log(vfs, s, log);
    json rows = json::array();
    for (const auto& e : s.entries) {
      rows.push_back({{"label", e.label}, {"id", e.id}, {"w04", e.w04}, {"w06", e.w06},
                      {"w08", e.w08}, {"w0a", e.w0a}, {"v0c", e.v0c}, {"v20", e.v20},
                      {"v2c", e.v2c}, {"v30", e.v30}, {"raw", e.raw},
                      {"wav", fc::data::npc_effect_wav(e.id)}});
    }
    return finish(ok, {{"table", name}, {"declared_count", s.declared_count}, {"entries", rows}},
                  log);
  }
  const std::pair<const char*, int> maps[] = {
      {"PARADISE", 0}, {"SOUTHFISH", 2}, {"FOREST", 6}, {"BLUEDRAGON", 3}};
  for (const auto& [n, map] : maps) {
    if (name != n) continue;
    fc::data::MapSoundList l;
    const bool ok = fc::data::load_map_sound_list(vfs, map, l, log);
    return finish(ok, {{"table", name}, {"ids", l.ids}, {"wav", l.wav}}, log);
  }
  std::cerr << "fc_dump: unknown TXT table '" << raw_name << "'\n";
  return 2;
}

}  // namespace fc::dump
