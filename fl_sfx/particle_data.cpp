#include "fl_sfx/particle_data.h"

#include <cctype>
#include <format>

#include "engine/assets/vfs.h"
#include "engine/core/log.h"
#include "fl_objects/scene_texture.h"

namespace fc::sfx {
namespace {

constexpr const char* kDataCpp = "D:\\LeDevelop\\ProjectF\\Game\\fishingland\\FL_DATA\\FLParticleData.cpp";

std::string upper(std::string s) {  // _strupr
  for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  return s;
}

// fight index -> texture slot
int fight_slot(int i) {
  switch (i) {
    case 10: return 1;
    case 11: return 2;
    case 12: return 3;
    case 13: return 4;
    default: return 0;
  }
}

}  // namespace

bool ParticleData::load(ID3D11Device* device, const assets::Vfs& vfs) {
  warnings_.clear();
  bool ok = true;
  auto read_def = [&](const std::string& name, assets::PtcDef& out, int line) {
    std::vector<std::uint8_t> bytes;
    std::string err;
    if (!vfs.read(assets::ArchiveId::Effect, name, bytes, err) || !assets::parse_ptc(bytes, out, err)) {
      log::linef("{}({}): ERROR: {} {}", kDataCpp, line, name, err);
      warnings_.push_back("missing particle file " + name);
      out = assets::PtcDef{};
      ok = false;
      return false;
    }
    return true;
  };
  auto load_tex = [&](const std::string& name, render::Texture& tex, bool& flag, int line) {
    std::string err;
    flag = objects::load_archive_texture(device, vfs, assets::ArchiveId::Effect, upper(name),
                                         objects::TexLoad::OneLevel, tex, err);
    if (!flag) {
      log::linef("{}({}): ERROR: {} Load Texture FAILED! {}", kDataCpp, line, name, err);
      warnings_.push_back("missing texture " + name);
      ok = false;
    }
  };
  for (int i = 0; i < assets::kFightPtcCount; ++i) {
    const std::string name = std::format("FIGHTPTC{:03d}.PTC", i);
    if (!read_def(name, fight_[static_cast<std::size_t>(i)], 0x8C)) continue;
    if (assets::fight_ptc_reads_texture(i) && device) {
      const int slot = fight_slot(i);
      load_tex(fight_[static_cast<std::size_t>(i)].texture, fight_tex_[static_cast<std::size_t>(slot)],
               fight_tex_ok_[static_cast<std::size_t>(slot)], 0xE8);
    }
  }
  for (int i = 0; i < assets::kCookerPtcCount; ++i) {
    const std::string name = std::format("COOKER{:03d}.PTC", i);
    if (!read_def(name, cooker_[static_cast<std::size_t>(i)], 0x139)) continue;
    if (device) {
      load_tex(cooker_[static_cast<std::size_t>(i)].texture, cooker_tex_[static_cast<std::size_t>(i)],
               cooker_tex_ok_[static_cast<std::size_t>(i)], 0x195);
    }
  }
  loaded_ = true;
  return ok;
}

const render::Texture* ParticleData::fight_texture(int i) const {
  const int s = fight_slot(i);
  return fight_tex_ok_[static_cast<std::size_t>(s)] ? &fight_tex_[static_cast<std::size_t>(s)] : nullptr;
}

const render::Texture* ParticleData::fight_texture_named(const std::string& name) const {
  const std::string want = upper(name);
  for (int i : {0, 10, 11, 12, 13}) {
    if (upper(fight_[static_cast<std::size_t>(i)].texture) == want) return fight_texture(i);
  }
  return fight_texture(0);
}

const render::Texture* ParticleData::cooker_texture(int i) const {
  if (i < 0 || i >= assets::kCookerPtcCount || !cooker_tex_ok_[static_cast<std::size_t>(i)]) return nullptr;
  return &cooker_tex_[static_cast<std::size_t>(i)];
}

}  // namespace fc::sfx
