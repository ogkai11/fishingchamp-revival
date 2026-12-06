#include "fl_objects/aqua/aqua_render.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "engine/assets/i3d.h"
#include "engine/assets/itf.h"
#include "engine/assets/ptc.h"
#include "engine/assets/vfs.h"
#include "engine/render/d3d9_enums.h"
#include "engine/render/ffp_device.h"
#include "fl_objects/scene_texture.h"

namespace fc::aqua {

using namespace render::d3d9;

namespace {

// "Artifact\AQ_A01_OBJ_BaseObj_003_Lv01.i3d" -> "AQ_A01_OBJ_BaseObj_003_Lv01.i3d": the archive
// keeps base names only (the "%s%s" dir + name resolves inside Aquarium.IGD).
std::string base_name(const std::string& path) {
  const std::size_t s = path.find_last_of("\\/");
  return s == std::string::npos ? path : path.substr(s + 1);
}

std::uint32_t argb_from_rgb(const assets::AquVec3& c) {
  auto ch = [](float v) { return static_cast<std::uint32_t>(std::clamp(static_cast<int>(v * 255.0f), 0, 255)); };
  return 0xFF000000u | ch(c.x) << 16 | ch(c.y) << 8 | ch(c.z);
}

render::Matrix to_render(const std::array<float, 16>& m) {
  render::Matrix r;
  for (int i = 0; i < 16; ++i) r.m[i / 4][i % 4] = m[static_cast<std::size_t>(i)];
  return r;
}

render::Matrix to_render(const Mat4& m) { return to_render(m.m); }

}  // namespace

bool AquaRoom::load(ID3D11Device* device, const assets::Vfs& vfs, const assets::AquFile& file, std::string& error) {
  file_ = file;
  warnings_.clear();
  objects_.clear();
  resources_.clear();
  wall_textures_.clear();
  water_frames_.clear();
  emitters_.clear();
  if (file.size_x == 0.0f || file.size_y == 0.0f || file.size_z == 0.0f) {
    error = "Uninitialized Aquarium Size!";
    return false;
  }
  std::string e;
  // --- walls and water (n = 4; the shipped rooms with 6 walls use their own builder,
  //     drawn here from the same corner rule: A-L1C-08)
  const float hx = file.size_x * 0.5f, hz = file.size_y * 0.5f, h = file.size_z, w = file.water_height;
  const float cx[4] = {-hx, hx, hx, -hx};
  const float cz[4] = {hz, hz, -hz, -hz};
  // wall i runs from corner (i + 3) % 4 to corner i + ... in the builder's order: left (x = -hx),
  // front (z = -hz), right (x = +hx), back (z = +hz)
  const float wall[4][4] = {{-hx, hz, -hx, -hz}, {-hx, -hz, hx, -hz}, {hx, -hz, hx, hz}, {hx, hz, -hx, hz}};
  for (const auto& q : wall) {
    walls_.push_back({q[0], 0, q[1], 0, 1});
    walls_.push_back({q[0], h, q[1], 0, 0});
    walls_.push_back({q[2], 0, q[3], 1, 1});
    walls_.push_back({q[2], h, q[3], 1, 0});
  }
  for (int i = 0; i < 4; ++i) water_.push_back({cx[i], w, cz[i], 0, 0});
  water_[1].u = hx * 0.5f;
  water_[2].u = hx * 0.5f;
  water_[2].v = hz * 0.5f;
  water_[3].v = hz * 0.5f;
  for (const std::string& t : file.wall_textures) {
    auto tex = std::make_unique<render::Texture>();
    if (!objects::load_archive_texture(device, vfs, assets::ArchiveId::Aquarium, t, objects::TexLoad::FullChain, *tex, e)) {
      warnings_.push_back(std::format("missing wall texture {} ({})", t, e));
      tex.reset();
    }
    wall_textures_.push_back(std::move(tex));
  }
  // --- water ITF (LeWaterBase frames)
  {
    std::vector<std::uint8_t> bytes;
    assets::ItfFile itf;
    if (vfs.read(assets::ArchiveId::Aquarium, file.water_texture, bytes, e) &&
        assets::parse_itf(bytes, assets::ItfKind::Water, itf, e)) {
      for (const assets::ItfTexture& tx : itf.base) {
        auto tex = std::make_unique<render::Texture>();
        if (objects::create_texture_from_file(device, tx.data, tx.name, objects::TexLoad::OneLevel, *tex, e)) {
          water_frames_.push_back(std::move(tex));
        }
      }
    }
    if (water_frames_.empty()) warnings_.push_back("missing water frames " + file.water_texture + " (" + e + ")");
  }
  // --- the reflect ITF (slot form): the caustics stage of the objects and fish
  {
    std::vector<std::uint8_t> bytes;
    assets::ItfFile itf;
    if (vfs.read(assets::ArchiveId::Aquarium, file.reflect_texture, bytes, e) &&
        assets::parse_itf(bytes, assets::ItfKind::Water, itf, e)) {
      for (const assets::ItfTexture& tx : itf.base) {
        auto tex = std::make_unique<render::Texture>();
        if (objects::create_texture_from_file(device, tx.data, tx.name, objects::TexLoad::OneLevel, *tex, e)) {
          reflect_frames_.push_back(std::move(tex));
        }
      }
    }
    if (reflect_frames_.empty()) warnings_.push_back("missing reflect frames " + file.reflect_texture + " (" + e + ")");
  }
  // --- objects
  for (const assets::AquObject& o : file.objects) {
    const std::string name = base_name(o.model);
    textures_.set_color_key_mode((o.flags & 4) != 0);
    std::shared_ptr<const render::ModelResource> res;
    if (auto it = resources_.find(name); it != resources_.end()) {
      res = it->second;
    } else {
      std::vector<std::uint8_t> bytes;
      auto model = std::make_shared<assets::i3d::Model>();
      auto r = std::make_shared<render::ModelResource>();
      if (!vfs.read(assets::ArchiveId::Aquarium, name, bytes, e) || !assets::i3d::parse_i3d(bytes, *model, e) ||
          !r->create(device, textures_, model, name, e)) {
        warnings_.push_back(std::format("object {}: {}", name, e));
        resources_[name] = nullptr;
        continue;
      }
      res = r;
      resources_[name] = r;
    }
    if (!res) continue;
    auto inst = std::make_unique<render::ModelInstance>();
    if (!inst->create(device, res, e)) {
      warnings_.push_back(std::format("object {}: {}", name, e));
      continue;
    }
    inst->set_world(to_render(o.transform));
    objects_.push_back(std::move(inst));
  }
  textures_.set_color_key_mode(false);
  // --- particles (Load, SetCount, SetPosition, SetColorTimes(water - y), kill height)
  for (const assets::AquParticle& p : file.particles) {
    std::vector<std::uint8_t> bytes;
    assets::PtcDef def;
    if (!vfs.read(assets::ArchiveId::Aquarium, p.ptc, bytes, e) || !assets::parse_ptc(bytes, def, e)) {
      warnings_.push_back(std::format("particle {}: {}", p.ptc, e));
      continue;
    }
    auto em = std::make_unique<Emitter>();
    em->sys.load(def);
    em->sys.create();
    em->sys.set_position({p.position.x, p.position.y, p.position.z});
    em->sys.set_color_times(file.water_height - p.position.y);
    em->sys.set_kill_height(file.water_height);
    em->texture = std::make_unique<render::Texture>();
    if (!objects::load_archive_texture(device, vfs, assets::ArchiveId::Aquarium, def.texture,
                                       objects::TexLoad::FullChain, *em->texture, e) &&
        !objects::load_archive_texture(device, vfs, assets::ArchiveId::Effect, def.texture,
                                       objects::TexLoad::FullChain, *em->texture, e)) {
      warnings_.push_back(std::format("particle texture {}: {}", def.texture, e));
      em->texture.reset();
    }
    emitters_.push_back(std::move(em));
  }
  loaded_ = true;
  return true;
}

void AquaRoom::set_fish_models(ID3D11Device* device, const assets::Vfs& vfs, const std::vector<std::string>& files) {
  fish_models_.clear();
  std::string e;
  for (const std::string& f : files) {
    std::shared_ptr<const render::ModelResource> res;
    const std::string key = "FISH/" + f;
    if (auto it = resources_.find(key); it != resources_.end()) {
      res = it->second;
    } else {
      std::vector<std::uint8_t> bytes;
      auto model = std::make_shared<assets::i3d::Model>();
      auto r = std::make_shared<render::ModelResource>();
      // "%s\AquaFishes\%s" under Models\Fishes
      if (vfs.read_loose("Models/Fishes/AquaFishes/" + f, bytes, e) && assets::i3d::parse_i3d(bytes, *model, e) &&
          r->create(device, textures_, model, f, e)) {
        res = r;
      } else {
        warnings_.push_back(std::format("{} - Create Fish FAILED! ({})", f, e));
      }
      resources_[key] = res;
    }
    std::unique_ptr<render::ModelInstance> inst;
    if (res) {
      inst = std::make_unique<render::ModelInstance>();
      if (!inst->create(device, res, e)) inst.reset();
      else inst->set_animation_index(0, true);
    }
    fish_models_.push_back(std::move(inst));
  }
}

void AquaRoom::update(float dt, std::uint64_t now_ms, MsvcRand& rng) {
  // LeWaterBase frame step (with the AQU's delay: water_param ms)
  const std::uint32_t delay = file_.water_param != 0 ? file_.water_param : 50u;
  if (!water_frames_.empty() && now_ms - water_last_ms_ > delay) {
    water_frame_ = (water_frame_ + 1) % static_cast<int>(water_frames_.size());
    water_last_ms_ = now_ms;
  }
  const std::uint32_t rdelay = file_.reflect_param != 0 ? file_.reflect_param : 50u;
  if (!reflect_frames_.empty() && now_ms - reflect_last_ms_ > rdelay) {
    reflect_frame_ = (reflect_frame_ + 1) % static_cast<int>(reflect_frames_.size());
    reflect_last_ms_ = now_ms;
  }
  for (auto& m : fish_models_) {
    if (m) m->advance(dt * 30.0f);  // the model animation advances dt * 30
  }
  for (auto& em : emitters_) em->sys.update(dt, rng);
}

render::Matrix AquaRoom::view_matrix(int camera) const {
  if (file_.views.empty()) return render::Matrix::identity();
  const assets::AquView& v = file_.views[static_cast<std::size_t>(std::clamp(camera, 0, view_count() - 1))];
  const float eye[3] = {v.c.x, v.c.y, v.c.z};
  const float at[3] = {v.c.x + v.b.x, v.c.y + v.b.y, v.c.z + v.b.z};
  const float up[3] = {v.a.x, v.a.y, v.a.z};
  return render::look_at_lh(eye, at, up);
}

void AquaRoom::draw_walls(render::FfpDevice& dev, const render::Matrix& view, bool front) const {
  // camera position in world space (the inverse view's translation)
  render::Matrix inv;
  render::invert(view, inv);
  const float ex = inv.m[3][0], ez = inv.m[3][2];
  dev.set_render_state(rs::CULLMODE, cull::NONE);
  dev.set_render_state(rs::ALPHABLENDENABLE, 1);
  dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
  dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  dev.set_fvf(fvf::XYZ | fvf::TEX1);
  // the walls in reverse order (loop from n - 1 down)
  for (int i = static_cast<int>(walls_.size() / 4) - 1; i >= 0; --i) {
    const WallVertex* q = &walls_[static_cast<std::size_t>(i) * 4];
    // outward normal of the wall (the tank is centred on the origin)
    const float mx = (q[0].x + q[2].x) * 0.5f, mz = (q[0].z + q[2].z) * 0.5f;
    const bool faces_camera = (ex - mx) * mx + (ez - mz) * mz > 0.0f;
    if (faces_camera != front) continue;
    const std::size_t t = std::min<std::size_t>(static_cast<std::size_t>(i), wall_textures_.size() - 1);
    dev.set_texture(0, wall_textures_.empty() || !wall_textures_[t] ? nullptr : wall_textures_[t].get());
    dev.draw_primitive_up(pt::TRIANGLESTRIP, 2, q, sizeof(WallVertex));
  }
}

void AquaRoom::draw_water(render::FfpDevice& dev) const {
  dev.set_render_state(rs::LIGHTING, 0);  // 0x89 = 0
  dev.set_texture(0, water_frames_.empty() ? nullptr : water_frames_[static_cast<std::size_t>(water_frame_)].get());
  dev.set_sampler_state(0, samp::ADDRESSU, taddr::WRAP);
  dev.set_sampler_state(0, samp::ADDRESSV, taddr::WRAP);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  dev.set_fvf(fvf::XYZ | fvf::TEX1);
  dev.draw_primitive_up(pt::TRIANGLEFAN, static_cast<std::uint32_t>(water_.size() - 2), water_.data(), sizeof(WallVertex));
  dev.set_render_state(rs::LIGHTING, 1);
}

void AquaRoom::draw_particles(render::FfpDevice& dev, const render::Matrix& view) const {
  if (emitters_.empty()) return;
  struct V {
    float x, y, z;
    std::uint32_t c;
    float u, v;
  };
  // camera right / up from the view matrix (rows of its rotation part)
  const float rx = view.m[0][0], ry = view.m[1][0], rz = view.m[2][0];
  const float ux = view.m[0][1], uy = view.m[1][1], uz = view.m[2][1];
  dev.set_render_state(rs::LIGHTING, 0);
  dev.set_render_state(rs::ZWRITEENABLE, 0);
  dev.set_render_state(rs::ALPHABLENDENABLE, 1);
  dev.set_render_state(rs::SRCBLEND, blend::SRCALPHA);
  dev.set_render_state(rs::DESTBLEND, blend::ONE);
  dev.set_texture_stage_state(0, tss::COLOROP, top::MODULATE);
  dev.set_texture_stage_state(0, tss::COLORARG1, ta::TEXTURE);
  dev.set_texture_stage_state(0, tss::COLORARG2, ta::DIFFUSE);
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::MODULATE);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  dev.set_texture_stage_state(0, tss::ALPHAARG2, ta::DIFFUSE);
  dev.set_fvf(fvf::XYZ | fvf::DIFFUSE | fvf::TEX1);
  dev.set_transform(ts::WORLD, render::Matrix::identity());
  std::vector<V> verts;
  for (const auto& em : emitters_) {
    const float s = std::max(em->sys.def().point_size, 0.01f) * 0.5f;
    verts.clear();
    for (const sfx::Particle& p : em->sys.particles()) {
      if (!p.alive) continue;
      const float x = p.position.x, y = p.position.y, z = p.position.z;
      const V a{x - (rx - ux) * s, y - (ry - uy) * s, z - (rz - uz) * s, p.color, 0, 0};
      const V b{x + (rx + ux) * s, y + (ry + uy) * s, z + (rz + uz) * s, p.color, 1, 0};
      const V c{x + (rx - ux) * s, y + (ry - uy) * s, z + (rz - uz) * s, p.color, 1, 1};
      const V d{x - (rx + ux) * s, y - (ry + uy) * s, z - (rz + uz) * s, p.color, 0, 1};
      verts.insert(verts.end(), {a, b, c, a, c, d});
    }
    if (verts.empty()) continue;
    dev.set_texture(0, em->texture ? em->texture.get() : nullptr);
    dev.draw_primitive_up(pt::TRIANGLELIST, static_cast<std::uint32_t>(verts.size() / 3), verts.data(), sizeof(V));
  }
  dev.set_render_state(rs::ZWRITEENABLE, 1);
  dev.set_render_state(rs::DESTBLEND, blend::INVSRCALPHA);
  dev.set_render_state(rs::LIGHTING, 1);
}

// (modes 5 / 6 and the shop preview, mode 2)
void AquaRoom::draw(render::FfpDevice& dev, int camera, const AquaFishMng& fish, const render::Viewport* viewport) const {
  objects_drawn_ = fish_drawn_ = 0;
  if (!loaded_) return;
  const render::Viewport saved = dev.get_viewport();
  if (viewport) dev.set_viewport(*viewport);
  const render::Viewport& vp = dev.get_viewport();
  const float aspect = vp.height > 0 ? static_cast<float>(vp.width) / static_cast<float>(vp.height) : 4.0f / 3.0f;
  const render::Matrix view = view_matrix(camera);
  dev.set_transform(ts::VIEW, view);
  dev.set_transform(ts::PROJECTION, render::perspective_fov_lh(0.7853982f, aspect, 0.01f, 100.0f));
  dev.set_transform(ts::WORLD, render::Matrix::identity());
  dev.set_render_state(rs::ZENABLE, 1);
  dev.set_render_state(rs::ZWRITEENABLE, 1);
  // the device defaults of the D3D application: linear filtering
  for (std::uint32_t s = 0; s < 2; ++s) {
    dev.set_sampler_state(s, samp::MAGFILTER, texf::LINEAR);
    dev.set_sampler_state(s, samp::MINFILTER, texf::LINEAR);
  }
  dev.set_sampler_state(0, samp::MIPFILTER, texf::LINEAR);
  render::SceneLighting light;
  light.material.diffuse = {1, 1, 1, 1};
  light.material.ambient = {1, 1, 1, 1};
  light.ambient = argb_from_rgb(file_.ambient);
  render::Light l;
  l.type = light::DIRECTIONAL;
  l.diffuse = {1, 1, 1, 0};
  l.direction[0] = file_.light_dir.x;
  l.direction[1] = file_.light_dir.y;
  l.direction[2] = file_.light_dir.z;
  light.lights.push_back(l);
  render::apply_scene_lighting(dev, light);
  dev.set_texture_stage_state(0, tss::COLOROP, top::MODULATE);
  dev.set_texture_stage_state(0, tss::COLORARG1, ta::TEXTURE);
  dev.set_texture_stage_state(0, tss::COLORARG2, ta::DIFFUSE);

  // the walls behind everything
  dev.set_transform(ts::WORLD, render::Matrix::identity());
  draw_walls(dev, view, false);
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  dev.set_render_state(rs::CULLMODE, cull::CCW);
  // the caustics stage (when the reflect texture exists)
  const bool caustics = !reflect_frames_.empty();
  if (caustics) {
    render::Matrix inv_view;
    render::invert(view, inv_view);
    // world -> the light view (x' = x, y' = z, from above) -> ortho -1..1 -> uv
    render::Matrix caustic = render::Matrix::identity();
    caustic.m[0][0] = 0.5f;   // u = x * 0.5 + 0.5
    caustic.m[1][0] = 0.0f;
    caustic.m[2][0] = 0.0f;
    caustic.m[3][0] = 0.5f;
    caustic.m[0][1] = 0.0f;   // v = -z * 0.5 + 0.5
    caustic.m[1][1] = 0.0f;
    caustic.m[2][1] = -0.5f;
    caustic.m[3][1] = 0.5f;
    dev.set_texture(1, reflect_frames_[static_cast<std::size_t>(reflect_frame_)].get());
    dev.set_transform(ts::TEXTURE1, inv_view * caustic);
    dev.set_texture_stage_state(1, tss::TEXCOORDINDEX, tci::CAMERASPACEPOSITION);
    dev.set_texture_stage_state(1, tss::TEXTURETRANSFORMFLAGS, ttff::COUNT2);
    dev.set_texture_stage_state(1, tss::COLOROP, top::ADD);
    dev.set_texture_stage_state(1, tss::COLORARG1, ta::TEXTURE);
    dev.set_texture_stage_state(1, tss::COLORARG2, ta::CURRENT);
    dev.set_sampler_state(1, samp::ADDRESSU, taddr::WRAP);
    dev.set_sampler_state(1, samp::ADDRESSV, taddr::WRAP);
  }
  // the room's objects (render-queue kind 0)
  dev.set_texture_stage_state(0, tss::ALPHAOP, top::SELECTARG1);
  dev.set_texture_stage_state(0, tss::ALPHAARG1, ta::TEXTURE);
  for (const auto& o : objects_) {
    o->draw(dev);
    ++objects_drawn_;
  }
  // the fish (render-queue kind 3): world = scale(length * 0.01) * pose
  for (std::size_t i = 0; i < fish.size() && i < fish_models_.size(); ++i) {
    const auto& m = fish_models_[i];
    if (!m) continue;
    const AquaFish& f = fish.fish(i);
    const_cast<render::ModelInstance&>(*m).set_world(to_render(mul(f.scale_matrix, f.model.transform)));
    m->draw(dev);
    ++fish_drawn_;
  }
  if (caustics) {  // stage 1 off again (after the render queue)
    dev.set_texture(1, nullptr);
    dev.set_texture_stage_state(1, tss::COLOROP, top::DISABLE);
    dev.set_texture_stage_state(1, tss::TEXCOORDINDEX, 1);
    dev.set_texture_stage_state(1, tss::TEXTURETRANSFORMFLAGS, ttff::DISABLE);
  }
  draw_particles(dev, view);
  // the walls in front, then the water surface: world space again after the models
  dev.set_transform(ts::WORLD, render::Matrix::identity());
  draw_walls(dev, view, true);
  draw_water(dev);
  dev.set_render_state(rs::ALPHABLENDENABLE, 0);
  dev.set_render_state(rs::CULLMODE, cull::CCW);
  if (viewport) dev.set_viewport(saved);
}

}  // namespace fc::aqua
