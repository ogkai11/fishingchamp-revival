#include "fl_sfx/snow.h"

#include <cctype>

#include "engine/assets/vfs.h"
#include "engine/core/log.h"
#include "fl_objects/scene_texture.h"

namespace fc::sfx {

bool Snow::start(ID3D11Device* device, const assets::Vfs& vfs) {
  if (!loaded_) {
    std::vector<std::uint8_t> bytes;
    std::string err;
    assets::PtcDef def;
    if (!vfs.read(assets::ArchiveId::Effect, "SNOW.PTC", bytes, err) || !assets::parse_ptc(bytes, def, err)) {
      log::line("SNOW.PTC Load FAILED! " + err);
      return false;
    }
    ps_.load(def);
    std::string tex = def.texture;
    for (char& c : tex) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));  // _strupr
    tex_ok_ = device && objects::load_archive_texture(device, vfs, assets::ArchiveId::Effect, tex,
                                                      objects::TexLoad::OneLevel, tex_, err);
    if (device && !tex_ok_) log::line(tex + " - Load Texture FAILED! " + err);
    loaded_ = true;
  }
  ps_.create();
  ps_.set_count(ps_.count());
  on_ = true;
  return true;
}

void Snow::update(float dt, float avatar_x, float avatar_z) {
  if (!on_) return;
  ps_.set_position({avatar_x, kHeight, avatar_z});
  ps_.update(dt, rnd_);
}

void Snow::draw(render::FfpDevice& dev) {
  if (!on_) return;
  if (!draw_points(dev, ps_, tex_ok_ ? &tex_ : nullptr, PointStyle::kSnow, scratch_)) {
    log::line("Snow Particle Number Zero");  // line 0x20
  }
}

}  // namespace fc::sfx
