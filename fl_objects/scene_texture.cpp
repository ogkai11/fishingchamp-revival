#include "fl_objects/scene_texture.h"

#include <algorithm>
#include <format>
#include <vector>

#include "engine/assets/image.h"

namespace fc::objects {
namespace {

int next_pow2(int v) {
  int p = 1;
  while (p < v) p <<= 1;
  return p;
}

// Bilinear resample (only used when a file is not a power of two; none of the R3 files is).
std::vector<std::uint8_t> resample(const std::vector<std::uint8_t>& src, int w, int h, int nw, int nh) {
  std::vector<std::uint8_t> out(static_cast<std::size_t>(nw) * nh * 4);
  for (int y = 0; y < nh; ++y) {
    for (int x = 0; x < nw; ++x) {
      const float fx = std::max(0.0f, (x + 0.5f) * w / nw - 0.5f);
      const float fy = std::max(0.0f, (y + 0.5f) * h / nh - 0.5f);
      const int x0 = std::min(static_cast<int>(fx), w - 1), y0 = std::min(static_cast<int>(fy), h - 1);
      const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
      const float ax = fx - x0, ay = fy - y0;
      for (int c = 0; c < 4; ++c) {
        auto p = [&](int px, int py) { return static_cast<float>(src[(static_cast<std::size_t>(py) * w + px) * 4 + c]); };
        const float v = (p(x0, y0) * (1 - ax) + p(x1, y0) * ax) * (1 - ay) + (p(x0, y1) * (1 - ax) + p(x1, y1) * ax) * ay;
        out[(static_cast<std::size_t>(y) * nw + x) * 4 + c] = static_cast<std::uint8_t>(std::clamp(v + 0.5f, 0.0f, 255.0f));
      }
    }
  }
  return out;
}

}  // namespace

bool create_texture_from_file(ID3D11Device* device, std::span<const std::uint8_t> file,
                              std::string_view name, TexLoad mode, render::Texture& out,
                              std::string& error) {
  assets::Image img;
  std::string e;
  if (!assets::decode_image(file, img, e, name)) {
    error = std::format("{}: {}", name, e);
    return false;
  }
  int w = img.width, h = img.height;
  std::vector<std::uint8_t> pixels = std::move(img.bgra);
  const int nw = next_pow2(w), nh = next_pow2(h);
  if (nw != w || nh != h) {
    pixels = resample(pixels, w, h, nw, nh);
    w = nw;
    h = nh;
  }
  render::TextureDesc desc;
  desc.width = w;
  desc.height = h;
  desc.format = render::TextureFormat::A8R8G8B8;
  desc.mip_levels = mode == TexLoad::FullChain ? 0 : 1;
  if (!out.create(device, desc, pixels.data(), 0, e)) {
    error = std::format("{}: {}", name, e);
    return false;
  }
  return true;
}

bool load_archive_texture(ID3D11Device* device, const assets::Vfs& vfs, assets::ArchiveId archive,
                          std::string_view name, TexLoad mode, render::Texture& out,
                          std::string& error) {
  std::vector<std::uint8_t> bytes;
  std::string e;
  if (!vfs.read(archive, name, bytes, e)) {
    error = std::format("{}/{}: {}", assets::archive_name(archive), name, e);
    return false;
  }
  return create_texture_from_file(device, bytes, name, mode, out, error);
}

}  // namespace fc::objects
